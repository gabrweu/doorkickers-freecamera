// Following a human (the replay wheel). The follow slice starts pick mode, and a click on a human follows them: the
// orbit pivot moves with them, so rotating and zooming orbit around them, and a pan becomes an offset that's kept. A
// new target is glided onto. The target is kept by its entity id, so the reload of a replay rewind finds it again.
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>

#include <algorithm>
#include <cmath>

#include "Freecam.h"
#include "camera/CameraInternal.h"
#include "game/Game.h"

using namespace cam;

namespace {

enum class Mode {
    Off,
    Picking,
    Following,
};

constexpr float kSnapDistance = 0.01f;
constexpr float kHumanHeight = 1.8f; // a click counts along the human from the feet up this far
constexpr float kPickRadius = 0.04f; // viewport heights
constexpr int kMaxHumans = 256;

Mode g_mode = Mode::Off;
bool g_pickArmed = false; // the button was up since pick mode started, so the slice's own click doesn't pick
bool g_primaryWasDown = false;
bool g_secondaryWasDown = false;

uint32_t g_targetId = 0;    // Entity_Common::m_id
bool g_hasTarget = false;   // this frame
Vector3 g_trooper = {};     // this frame's position
Vector3 g_lastTrooper = {}; // the position the pivot was last placed from
bool g_gliding = false;     // the offset eases to 0

bool KeyDown(int vk)
{
    return (GetAsyncKeyState(vk) & 0x8000) != 0;
}

bool PlayerPanning(void* camera)
{
    Vector3 impulse = game::Camera_m_impulse(camera);
    return impulse.x * impulse.x + impulse.z * impulse.z > kPlayerImpulseEpsilon * kPlayerImpulseEpsilon;
}

bool Finite(Vector3 v)
{
    return std::isfinite(v.x) && std::isfinite(v.y) && std::isfinite(v.z);
}

// row-major m (4x4) times the column vector v
void Transform(const float* m, const float v[4], float out[4])
{
    for (int row = 0; row < 4; ++row) {
        const float* r = m + 4 * row;
        out[row] = r[0] * v[0] + r[1] * v[1] + r[2] * v[2] + r[3] * v[3];
    }
}

// Viewport pixels with y up, as the game's ConvertMapToScreenCoords gave them; false behind the camera. Our own math:
// the game's projection helpers get inlined away from build to build. Both matrices are row-major, for column vectors.
bool Project(void* client, Vector3 p, float out[2])
{
    constexpr float kMinW = 1e-4f;

    void* camera = game::Camera(client);
    float world[4] = {p.x, p.y, p.z, 1};
    float view[4];
    float clip[4];
    Transform(&game::Camera_m_matView(camera), world, view);
    Transform(&game::Camera_m_matProjection(camera), view, clip);
    if (!(clip[3] > kMinW)) {
        return false;
    }

    const int* viewport = &game::GameClient_m_viewport(client);
    out[0] = (clip[0] / clip[3] + 1) * 0.5f * static_cast<float>(viewport[0] + viewport[2]);
    out[1] = (clip[1] / clip[3] + 1) * 0.5f * static_cast<float>(viewport[1] + viewport[3]);
    return std::isfinite(out[0]) && std::isfinite(out[1]);
}

// The cursor in Project's space: viewport pixels with y up, the viewport spanning (vp[0] + vp[2]) x (vp[1] + vp[3]).
// Not through ConvertScreenToMapCoords and back: in 1.13 that casts its ray from
// Camera::m_actualPos onto the plane y = 0, which lands hundreds of pixels off when that isn't the rendered eye or the
// plane is behind the camera (orbit, tilt, the locked view).
bool CursorOnScreen(void* client, float out[2])
{
    HWND window = GameWindow();
    POINT cursor;
    RECT rect;
    if (!window || !GetCursorPos(&cursor) || !ScreenToClient(window, &cursor) || !GetClientRect(window, &rect)) {
        return false;
    }
    float width = static_cast<float>(rect.right - rect.left);
    float height = static_cast<float>(rect.bottom - rect.top);
    if (width <= 0 || height <= 0) {
        return false;
    }

    const int* viewport = &game::GameClient_m_viewport(client);
    float viewportWidth = static_cast<float>(viewport[0] + viewport[2]);
    float viewportHeight = static_cast<float>(viewport[1] + viewport[3]);
    out[0] = static_cast<float>(cursor.x) * viewportWidth / width;
    out[1] = (height - static_cast<float>(cursor.y)) * viewportHeight / height;
    return true;
}

float DistanceToSegment(const float p[2], const float a[2], const float b[2])
{
    float abx = b[0] - a[0], aby = b[1] - a[1];
    float apx = p[0] - a[0], apy = p[1] - a[1];
    float lengthSq = abx * abx + aby * aby;
    float t = lengthSq > 0 ? std::clamp((apx * abx + apy * aby) / lengthSq, 0.0f, 1.0f) : 0.0f;
    float dx = apx - abx * t, dy = apy - aby * t;
    return std::sqrt(dx * dx + dy * dy);
}

// The visible human nearest the cursor on screen, or null. nearest: that distance in pixels for any visible human,
// within the pick radius or not; -1 if there was none (or no cursor).
void* HumanAtCursor(void* client, float* nearest)
{
    *nearest = -1.0f;
    const int* viewport = &game::GameClient_m_viewport(client);
    float cursor[2];
    if (viewport[3] <= 0 || !CursorOnScreen(client, cursor)) {
        return nullptr;
    }

    void* humans[kMaxHumans];
    int n = game::Humans(humans, kMaxHumans);
    void* best = nullptr;
    float bestMargin = 0; // how far inside its pick radius the best one is
    float minRadius = kPickRadius * viewport[3];
    for (int i = 0; i < n; ++i) {
        if (game::Entity_Client_m_bHiddenInFOW(humans[i])) {
            continue;
        }

        Vector3 feet = game::Entity_Common_m_origin(humans[i]);
        Vector3 head = Add(feet, {0, kHumanHeight, 0});
        float a[2];
        float b[2];
        if (!Project(client, feet, a) || !Project(client, head, b)) {
            continue;
        }

        // a trooper drawn large (zoomed in, or seen from the side) counts wherever they're clicked
        float dx = b[0] - a[0], dy = b[1] - a[1];
        float radius = std::max(minRadius, 0.5f * std::sqrt(dx * dx + dy * dy));
        float distance = DistanceToSegment(cursor, a, b);
        if (*nearest < 0 || distance < *nearest) {
            *nearest = distance;
        }
        if (distance < radius && radius - distance > bestMargin) {
            best = humans[i];
            bestMargin = radius - distance;
        }
    }
    return best;
}

void StartFollowing(void* human)
{
    g_mode = Mode::Following;
    g_targetId = game::Entity_Common_m_id(human);
    game::api->Log("follow: following entity %u", g_targetId);
}

// A click on a human follows them, a miss keeps waiting, the other button cancels.
void UpdatePicking(void* client)
{
    bool swapped = GetSystemMetrics(SM_SWAPBUTTON) != 0;
    bool primary = KeyDown(swapped ? VK_RBUTTON : VK_LBUTTON);
    bool secondary = KeyDown(swapped ? VK_LBUTTON : VK_RBUTTON);
    bool primaryPressed = primary && !g_primaryWasDown;
    bool secondaryPressed = secondary && !g_secondaryWasDown;
    g_primaryWasDown = primary;
    g_secondaryWasDown = secondary;
    if (!primary) {
        g_pickArmed = true;
    }

    bool listening = game::api->IsGameFocused() && !Ui_IsRebinding() && !Freecam_GameMenuOpen() &&
                     !HudButton_DialogOpen() && !Freecam_WindowUsesInput();
    if (!listening) {
        return;
    }

    if (secondaryPressed) {
        Camera_StopFollowing();
        return;
    }
    if (!primaryPressed || !g_pickArmed) {
        return;
    }
    if (HudButton_PointerOnOurs()) {
        game::api->Log("follow: click ignored, the cursor is on freecam's HUD");
        return;
    }
    float nearest = -1.0f;
    void* human = HumanAtCursor(client, &nearest);
    if (human) {
        StartFollowing(human);
    } else if (nearest < 0) {
        game::api->Log("follow: click missed, no visible human (or no cursor point)");
    } else {
        const int* viewport = &game::GameClient_m_viewport(client);
        game::api->Log("follow: click missed, the nearest visible human is %.0f px away (pick radius %.0f px)", nearest,
                       kPickRadius * viewport[3]);
    }
}

void StartPicking()
{
    g_mode = Mode::Picking;
    g_pickArmed = false;
    g_primaryWasDown = true; // only a press after this counts
    g_secondaryWasDown = true;
    g_hasTarget = false;
}

} // namespace

namespace cam {

bool UpdateFollowTarget(void* client)
{
    bool hadTarget = g_hasTarget;
    g_hasTarget = false;
    if (g_mode == Mode::Picking) {
        UpdatePicking(client);
    }
    if (g_mode != Mode::Following) {
        return false;
    }

    // gone while a rewind reloads; a dead one stays, so the camera rests on the body
    void* human = game::FindHuman(g_targetId);
    if (!human) {
        return false;
    }

    g_trooper = game::Entity_Common_m_origin(human);
    g_hasTarget = true;
    if (!hadTarget) {
        g_lastTrooper = g_trooper; // the offset starts from the current view and glides to 0
        g_gliding = true;
    }
    if (!Dragging()) {
        g_lookInPlace = false; // a finished look in place would keep the orbit off
    }
    return true;
}

bool FollowActive()
{
    return g_mode == Mode::Following && g_hasTarget;
}

// Pans, zooms toward the cursor and the clamps have already moved the pivot (TrackOrbit), so its offset from where the
// trooper was is what the player chose.
void FollowTrooper(void* camera, int dt)
{
    if (!FollowActive()) {
        return;
    }

    if (g_hasOrbit) {
        Vector3 offset = {g_pivot.x - g_lastTrooper.x, 0, g_pivot.z - g_lastTrooper.z};
        if (g_gliding && PlayerPanning(camera)) {
            g_gliding = false; // the pan sticks
        } else if (g_gliding) {
            float alpha = 1.0f - std::exp(-(dt / 1000.0f) / GlideTau());
            offset = Mul(offset, 1.0f - alpha);
            if (Length(offset) < kSnapDistance) {
                offset = {0, 0, 0};
                g_gliding = false;
            }
        }

        g_pivot = {g_trooper.x + offset.x, g_trooper.y, g_trooper.z + offset.z};
        g_lastGroundY = g_trooper.y;
        g_animatingPivot = false; // a locked view glide would pull it away
    }
    g_lastTrooper = g_trooper;
}

// A map load ends pick mode; following survives a rewind's reload, which finds the same id again.
void ResetFollowTarget()
{
    if (g_mode == Mode::Picking) {
        g_mode = Mode::Off;
    }
    g_hasTarget = false;
}

} // namespace cam

void Camera_ToggleFollow()
{
    if (g_mode == Mode::Off) {
        StartPicking();
    } else {
        Camera_StopFollowing();
    }
}

void Camera_FollowEntity(uint32_t id)
{
    g_mode = Mode::Following;
    g_targetId = id;
    g_hasTarget = false; // the next frame glides onto them from the current view
    game::api->Log("follow: following entity %u (trooper card)", id);
}

uint32_t Camera_FollowedId()
{
    return g_mode == Mode::Following ? g_targetId : 0;
}

void Camera_StopFollowing()
{
    g_mode = Mode::Off;
    g_hasTarget = false;
}

bool Camera_Following()
{
    return g_mode != Mode::Off;
}

bool Camera_PickingTrooper()
{
    return g_mode == Mode::Picking;
}
