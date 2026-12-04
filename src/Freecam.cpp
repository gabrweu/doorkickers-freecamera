// Plugin entry: settings, bindings, events and the camera hooks.
// Every hook is a safe hook. The game is built with LTCG, so its callers keep values in registers a plain detour would
// clobber.
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>

#include <algorithm>
#include <cmath>
#include <cstring>
#include <string>

#include "BuildTime.h"
#include "Freecam.h"
#include "game/Game.h"
#include "settings/Settings.h"

// read by the loader without running the DLL
DK2ML_PLUGIN_MANIFEST(1, "Free Camera", PLUGIN_VERSION, "era", "https://github.com/gabrweu/doorkickers-freecamera",
                      114);

bool g_windowOpen = false;

namespace {

// 1.13: CollideWithBounds is inlined into UpdateCamera (game/Game.h), so the widened bounds go in at UpdateCamera's
// start and come out at its Camera::UpdateViewMatrix call, or at its end.
bool g_collideInlined = false;
void* g_boundsUntilViewMatrix = nullptr; // the camera, while UpdateCamera's inlined collision sees the widened bounds

void RestoreInlinedCollisionBounds()
{
    if (g_boundsUntilViewMatrix) {
        Camera_RestoreCollisionBounds(g_boundsUntilViewMatrix);
        g_boundsUntilViewMatrix = nullptr;
    }
}

// GameClient::UpdateCamera(this, int dt), every frame while a map is loaded.
int UpdateCameraPre(DK2ML_Regs* r, void*)
{
    void* client = dk2ml::Arg<void*>(r, 0);
    r->scratch[0] = reinterpret_cast<uint64_t>(client);
    Camera_BeforeUpdate(client, dk2ml::Arg<int>(r, 1));
    if (g_collideInlined && Camera_SwapInCollisionBounds(game::Camera(client))) {
        g_boundsUntilViewMatrix = game::Camera(client);
    }
    return DK2ML_CALL_ORIGINAL;
}

void UpdateCameraPost(DK2ML_Regs* r, void*)
{
    RestoreInlinedCollisionBounds();
    Camera_AfterUpdate(Kept<void>(r->scratch[0]));
}

// Camera::UpdateViewMatrix(this): in 1.13 UpdateCamera calls it right after the inlined collision.
int UpdateViewMatrixPre(DK2ML_Regs* r, void*)
{
    if (dk2ml::Arg<void*>(r, 0) == g_boundsUntilViewMatrix) {
        RestoreInlinedCollisionBounds();
    }
    return DK2ML_CALL_ORIGINAL;
}

// GameInput::UpdateCameraControls(this, int dt): keyboard panning (already along the view) and the stock tilt keys.
// A held drag modifier is hidden from it (Keyboard::m_keys), so WASD keeps panning during a drag.
constexpr int kKeyCount = 256; // Keyboard::m_keys

int UpdateCameraControlsPre(DK2ML_Regs* r, void*)
{
    void* client = game::GameClient();
    r->scratch[0] = reinterpret_cast<uint64_t>(client);
    r->scratch[1] = 0; // the hidden key + 1
    if (!client) {
        return DK2ML_CALL_ORIGINAL;
    }

    Camera_PrepareStockTilt(client);
    int key = Camera_DragModifierGameKey(client);
    bool* keys = game::Keyboard_m_keys.Address();
    if (key >= 0 && key < kKeyCount && keys[key]) {
        keys[key] = false;
        r->scratch[1] = static_cast<uint64_t>(key) + 1;
    }
    return DK2ML_CALL_ORIGINAL;
}

void UpdateCameraControlsPost(DK2ML_Regs* r, void*)
{
    if (r->scratch[1]) {
        game::Keyboard_m_keys.Address()[r->scratch[1] - 1] = true;
    }

    void* client = Kept<void>(r->scratch[0]);
    if (client) {
        Camera_AbsorbStockTilt(client);
    }
}

// GameInput::UpdateMouseScrollPan(this, int dt): edge-scroll in world X/Z, and the middle-button drag in map
// coordinates. Only the edge-scroll needs turning.
int UpdateMouseScrollPanPre(DK2ML_Regs* r, void*)
{
    void* client = game::GameClient();
    uint32_t buttons = *game::PointerState_m_buttonsDown | *game::PointerState_m_buttonsJustDown;
    bool dragging = (buttons & game::kMiddleButtonBit) != 0;
    r->scratch[0] = reinterpret_cast<uint64_t>(dragging ? nullptr : client);
    if (client && !dragging) {
        Vector3 before = game::Camera_m_impulse(game::Camera(client));
        static_assert(sizeof(Vector3) <= 2 * sizeof(uint64_t), "impulse must fit scratch[1..2]");
        memcpy(&r->scratch[1], &before, sizeof(before));
    }
    return DK2ML_CALL_ORIGINAL;
}

void UpdateMouseScrollPanPost(DK2ML_Regs* r, void*)
{
    void* client = Kept<void>(r->scratch[0]);
    if (!client) {
        return;
    }

    Vector3 before;
    memcpy(&before, &r->scratch[1], sizeof(before));
    Camera_EdgeScrollToScreen(client, before);
}

bool g_capturing = false; // we hold CaptureInput
bool g_windowUsesInput = false;

// Every frame, inside the game's ImGui frame.
void OnFrame(const DK2ML_Event*, void*)
{
    if (game::Editing()) {
        g_windowOpen = false;
    }
    HideUi_Update();
    HudButton_Update();

    // The window keeps only its own clicks and keys off the game, so the map and HUD work while it's open. The reset
    // dialog is modal: it holds the game while it shows.
    g_windowUsesInput = g_windowOpen && (Ui_IsRebinding() || game::imgui::WantsInput());
    bool capture = g_windowUsesInput || HudButton_DialogOpen();
    if (capture != g_capturing) {
        g_capturing = dk2ml::CaptureInput(game::api, capture) ? capture : g_capturing;
    }
    Ui_Draw();
}

void OnGuiLoaded(const DK2ML_Event*, void*)
{
    HudButton_OnGuiLoaded();
}

// every map load, restarts included
void OnMapLoaded(const DK2ML_Event*, void*)
{
    Camera_OnMapLoaded();
    Icons_OnMissionStart();
}

// GameClient::ReplaySkipTo(this, int time). A time not after m_gameTime restarts the replay, which is a map load, so
// the view is kept for after it. LTCG dropped `this`: it reads g_pGameClient, and its caller sets only the time.
int ReplaySkipToPre(DK2ML_Regs* r, void*)
{
    void* client = game::GameClient();
    int time = dk2ml::Arg<int>(r, 1);
    if (client && time <= game::GameCommon_m_gameTime(client)) {
        Camera_OnReplayRewind(client);
    }
    return DK2ML_CALL_ORIGINAL;
}

// How much farther the ray through a screen corner reaches than the view axis, for a vertical fov in degrees.
float CornerReach(float fov, float aspect)
{
    float t = std::tan(fov * 0.5f * kDegToRad);
    return std::sqrt(1.0f + t * t * (1.0f + aspect * aspect));
}

// Camera::SetProjectionPerspective(this, width, height, fov, zNear, zFar); zNear and zFar are on the stack.
// The game's zNear is at least 3, which cuts the floor below the stock minimum height, so only there it moves closer
// (SSAO depends on it at stock zoom). Its zFar is too short for a zoomed-out or tilted view, and is meant for the
// stock fov's corners.
int SetProjectionPerspectivePre(DK2ML_Regs* r, void*)
{
    constexpr float kMinNear = 0.1f;
    void* camera = dk2ml::Arg<void*>(r, 0);
    void* client = game::GameClient();
    if (!client || camera != game::Camera(client) || game::FreelookEnabled(client)) {
        return DK2ML_CALL_ORIGINAL;
    }

    float width = dk2ml::Arg<float>(r, 1);
    float height = dk2ml::Arg<float>(r, 2);
    float fov = dk2ml::Arg<float>(r, 3);
    float zNear = dk2ml::Arg<float>(r, 4);
    float zFar = dk2ml::Arg<float>(r, 5);
    if (width > 0 && height > 0) {
        float aspect = width / height;
        zFar *= std::max(1.0f, CornerReach(fov, aspect) / CornerReach(kStockFov, aspect));
    }

    float cameraHeight = game::Camera_m_pos(camera).y;
    if (Camera_InExtraCloseZoom(cameraHeight)) {
        zNear = std::clamp((cameraHeight - Camera_GroundY()) * 0.5f, kMinNear, zNear);
    }
    zFar = std::max(zFar, Camera_NeededFarPlane(cameraHeight));

    dk2ml::SetArg(r, 4, zNear);
    dk2ml::SetArg(r, 5, zFar);
    return DK2ML_CALL_ORIGINAL;
}

// Camera::CollideWithBounds: only this call sees the widened bounds; the rest of the game reads m_bounds as the map.
int CollideWithBoundsPre(DK2ML_Regs* r, void*)
{
    void* camera = dk2ml::Arg<void*>(r, 0);
    r->scratch[0] = reinterpret_cast<uint64_t>(camera);
    r->scratch[1] = Camera_SwapInCollisionBounds(camera);
    return DK2ML_CALL_ORIGINAL;
}

void CollideWithBoundsPost(DK2ML_Regs* r, void*)
{
    if (r->scratch[1]) {
        Camera_RestoreCollisionBounds(Kept<void>(r->scratch[0]));
    }
}

// A game function that may queue a camera move inline (game/Game.h): the queued point is taken back out after it and
// queued again through MoveToPoint_Add, which centers it, skips it while following and clamps it as the other camera
// moves.
struct MoveQueue {
    int num;
    int index;
    Vector3 targets[game::kCameraMoveTargets];
};

struct InlineMove {
    void* camera;
    MoveQueue before;
    bool boundsSwapped; // for the inline clamp
    bool keepHeight; // the camera's height, not the one asked for
    bool routed; // it went through MoveToPoint_Add after all (1.12)
};

InlineMove* g_activeMove = nullptr;

// Camera::MoveToPoint_Add(this, const Vector3& pos): portrait clicks, selection cycling, focus points, the mission's
// end. It clamps pos to m_bounds, so it gets the widened bounds too. While following, the follow moves the camera
// instead.
int MoveToPointPre(DK2ML_Regs* r, void*)
{
    static Vector3 level; // the original reads it after the callback returns

    void* camera = dk2ml::Arg<void*>(r, 0);
    if (g_activeMove) {
        g_activeMove->routed = true;
    }
    if (Camera_Following()) {
        return DK2ML_SKIP_ORIGINAL;
    }

    const Vector3* pos = dk2ml::Arg<const Vector3*>(r, 1);
    if (g_activeMove && g_activeMove->keepHeight) {
        level = {pos->x, game::Camera_m_pos(camera).y, pos->z};
        pos = &level;
    }
    dk2ml::SetArg(r, 1, Camera_CenterMoveTarget(camera, pos));

    r->scratch[0] = reinterpret_cast<uint64_t>(camera);
    r->scratch[1] = Camera_SwapInCollisionBounds(camera);
    return DK2ML_CALL_ORIGINAL;
}

void MoveToPointPost(DK2ML_Regs* r, void*)
{
    if (r->scratch[1]) {
        Camera_RestoreCollisionBounds(Kept<void>(r->scratch[0]));
    }
}

MoveQueue ReadMoves(void* camera)
{
    MoveQueue q;
    q.num = game::Camera_m_moveTargetsNum(camera);
    q.index = game::Camera_m_moveTargetsIndex(camera);
    memcpy(q.targets, &game::Camera_m_moveTargets(camera), sizeof(q.targets));
    return q;
}

void BeginInlineMove(InlineMove* move, bool swapBounds, bool keepHeight)
{
    void* client = game::GameClient();
    *move = {};
    move->camera = client ? game::Camera(client) : nullptr;
    move->keepHeight = keepHeight;
    g_activeMove = move;
    if (move->camera) {
        move->before = ReadMoves(move->camera);
        move->boundsSwapped = swapBounds && Camera_SwapInCollisionBounds(move->camera);
    }
}

void EndInlineMove(InlineMove* move)
{
    void* camera = move->camera;
    if (!camera) {
        g_activeMove = nullptr;
        return;
    }
    if (move->boundsSwapped) {
        Camera_RestoreCollisionBounds(camera);
    }

    MoveQueue after = ReadMoves(camera);
    const MoveQueue& before = move->before;
    bool changed = after.num != before.num || after.index != before.index ||
                   memcmp(after.targets, before.targets, sizeof(after.targets)) != 0;
    bool queuedInline = !move->routed && changed && after.num >= 1 && after.num <= game::kCameraMoveTargets;
    if (queuedInline) {
        Vector3 pos = after.targets[after.num - 1];
        game::Camera_m_moveTargetsNum(camera) = after.num - 1; // the game's clear stays, as in 1.12
        game::Camera_MoveToPoint_Add(camera, &pos); // still active, for keepHeight
    }
    g_activeMove = nullptr;
}

// GameGUI::Profiles_Clicked(this, GUI::Item*, int): a trooper portrait, inline since 1.13.
InlineMove g_portraitMove = {};

int ProfilesClickedPre(DK2ML_Regs*, void*)
{
    BeginInlineMove(&g_portraitMove, true, false);
    return DK2ML_CALL_ORIGINAL;
}

void ProfilesClickedPost(DK2ML_Regs*, void*)
{
    EndInlineMove(&g_portraitMove);
}

// GameClient::OnMapEnd(this, const BitPacker&): the end point gets centered at the player's zoom, so it doesn't land
// off-screen or fight ClampToMap, and the locked view's zoom stays. Its bounds stay stock: the rest of OnMapEnd (stats,
// debrief) may read them as the map rectangle. Dormant, the move is stock.
InlineMove g_mapEndMove = {};

int OnMapEndPre(DK2ML_Regs*, void*)
{
    if (Camera_Engaged()) {
        BeginInlineMove(&g_mapEndMove, false, true);
    }
    return DK2ML_CALL_ORIGINAL;
}

void OnMapEndPost(DK2ML_Regs*, void*)
{
    if (g_activeMove == &g_mapEndMove) {
        EndInlineMove(&g_mapEndMove);
    }
}

bool g_inKeyboardEvents = false;

// GameInput::CheckKeyboardEvents(this): the hotkeys, Esc among them.
int CheckKeyboardEventsPre(DK2ML_Regs*, void*)
{
    g_inKeyboardEvents = true;
    return DK2ML_CALL_ORIGINAL;
}

void CheckKeyboardEventsPost(DK2ML_Regs*, void*)
{
    g_inKeyboardEvents = false;
}

// GameGUI::OpenIngameMenu(this). From the keys (Esc) while following, it only stops following; the HUD's menu button
// still opens the menu.
int OpenIngameMenuPre(DK2ML_Regs*, void*)
{
    if (g_inKeyboardEvents && Camera_Following()) {
        Camera_StopFollowing();
        return DK2ML_SKIP_ORIGINAL;
    }
    return DK2ML_CALL_ORIGINAL;
}

} // namespace

bool Freecam_GameMenuOpen()
{
    return dk2ml::GameMenuOpen(game::api);
}

bool Freecam_WindowUsesInput()
{
    return g_windowUsesInput;
}

DK2ML_EXPORT int DK2ML_PluginInit(const DK2ML_API* api, const DK2ML_PluginInfo* info)
{
    game::api = api;

    // Workshop updates replace the mod folder, so settings live in the config dir, starting from the shipped defaults.
    std::wstring configDir = api->GetConfigDir();
    std::wstring shipped = std::wstring(info->pluginDir) + L"freecam.ini";
    std::wstring settings = configDir.empty() ? shipped : configDir + L"freecam.ini";
    bool firstRun = settings != shipped && GetFileAttributesW(settings.c_str()) == INVALID_FILE_ATTRIBUTES;
    if (firstRun) {
        CopyFileW(shipped.c_str(), settings.c_str(), TRUE);
    }
    Settings_Load(settings);

    // logs every missing name
    if (!dk2ml::ResolveAll(api)) {
        return 2;
    }
    if (!game::imgui::WidgetsResolved()) {
        api->Log("neither ImGui::Button nor ImGui::ButtonEx (or Separator/SeparatorEx) in this game build");
        return 2;
    }
    g_collideInlined = !game::Camera_CollideWithBounds;

    using namespace game;
    bool subscribed = dk2ml::On(api, DK2ML_EVENT_FRAME, OnFrame) &&
                      dk2ml::On(api, DK2ML_EVENT_MAP_LOADED, OnMapLoaded) &&
                      dk2ml::On(api, DK2ML_EVENT_GUI_LOADED, OnGuiLoaded);
    bool hooked =
        subscribed && dk2ml::Hook(api, GameClient_UpdateCamera, UpdateCameraPre, UpdateCameraPost) &&
        dk2ml::Hook(api, GameInput_UpdateCameraControls, UpdateCameraControlsPre, UpdateCameraControlsPost) &&
        dk2ml::Hook(api, GameInput_UpdateMouseScrollPan, UpdateMouseScrollPanPre, UpdateMouseScrollPanPost) &&
        dk2ml::Hook(api, Camera_SetProjectionPerspective, SetProjectionPerspectivePre) &&
        (g_collideInlined ? dk2ml::Hook(api, Camera_UpdateViewMatrix, UpdateViewMatrixPre)
                          : dk2ml::Hook(api, Camera_CollideWithBounds, CollideWithBoundsPre, CollideWithBoundsPost)) &&
        dk2ml::Hook(api, Camera_MoveToPoint_Add, MoveToPointPre, MoveToPointPost) &&
        dk2ml::Hook(api, GameClient_ReplaySkipTo, ReplaySkipToPre) &&
        dk2ml::Hook(api, GameInput_CheckKeyboardEvents, CheckKeyboardEventsPre, CheckKeyboardEventsPost) &&
        dk2ml::Hook(api, GameGUI_OpenIngameMenu, OpenIngameMenuPre) && Shadows_Hook(api) && Icons_Hook(api);
    if (!hooked) {
        return 3;
    }
    bool queueNames =
        Camera_m_moveTargets.Resolved() && Camera_m_moveTargetsNum.Resolved() && Camera_m_moveTargetsIndex.Resolved();
    if (!queueNames || !GameGUI_Profiles_Clicked ||
        !dk2ml::Hook(api, GameGUI_Profiles_Clicked, ProfilesClickedPre, ProfilesClickedPost)) {
        api->Log("portrait clicks keep the stock camera move (names missing in this game build)");
    }
    if (!queueNames || !GameClient_OnMapEnd || !dk2ml::Hook(api, GameClient_OnMapEnd, OnMapEndPre, OnMapEndPost)) {
        api->Log("the mission end keeps the stock camera move (names missing in this game build)");
    }
    Options_Register(api);
    MenuButton_Register(api);

    api->Log("ready (%s, built %s): hold vk=0x%02X + mouse to rotate/tilt, vk=0x%02X/0x%02X turn, vk=0x%02X toggles "
             "locked/unlocked view",
             PLUGIN_VERSION, PLUGIN_BUILD_TIME, g_settings.rotateModifier, g_settings.rotateLeftKey,
             g_settings.rotateRightKey, g_settings.toggleViewKey);
    return 0;
}
