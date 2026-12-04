// Every game symbol, field and enum Free Camera uses, resolved by name from the PDB (dk2ml::ResolveAll).
#pragma once

#include <cmath>
#include <cstdint>

#include "dk2ml.hpp"

struct ImVec2 {
    float x, y;
};

struct ImVec4 {
    float x, y, z, w;
};

struct Vector3 {
    float x, y, z;
};

// clang-format off
inline Vector3 Add(Vector3 a, Vector3 b) { return {a.x + b.x, a.y + b.y, a.z + b.z}; }
inline Vector3 Sub(Vector3 a, Vector3 b) { return {a.x - b.x, a.y - b.y, a.z - b.z}; }
inline Vector3 Mul(Vector3 a, float s) { return {a.x * s, a.y * s, a.z * s}; }
inline float Dot(Vector3 a, Vector3 b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
inline float Length(Vector3 a) { return std::sqrt(Dot(a, a)); }
// clang-format on

// Camera::m_bounds; y is the zoom height range
struct Bounds {
    Vector3 min, max;
};

namespace game {

extern const DK2ML_API* api;

// --- hooked functions; the signatures give the argument positions in DK2ML_Regs ---
extern dk2ml::Fn<void(void* gameClient, int dt)> GameClient_UpdateCamera;
extern dk2ml::Fn<void(void* gameInput, int dt)> GameInput_UpdateCameraControls;
extern dk2ml::Fn<void(void* gameInput, int dt)> GameInput_UpdateMouseScrollPan;
extern dk2ml::Fn<void(void* camera, float width, float height, float fov, float zNear, float zFar)>
    Camera_SetProjectionPerspective;
// void GameRenderer::GetShadowMapCameraParams(const Camera& view, Camera& shadowCamera, Matrix& shadowMatrix) const
extern dk2ml::Fn<void(const void* renderer, const void* camera, void* shadowCamera, void* matrix)>
    GameRenderer_GetShadowMapCameraParams;
// Vector3 Camera::CollideWithBounds(int, Vector3 desired, Vector3& velocity) const: hidden result pointer, and the
// by-value Vector3 is passed as a pointer
extern dk2ml::Fn<Vector3*(const void* camera, Vector3* result, int iterations, const Vector3* desired,
                          Vector3* velocity)>
    Camera_CollideWithBounds;
// void GameRenderer::BuildRenderLists(int, int, int, bool): culls against m_camera's frustum
extern dk2ml::Fn<void(void* renderer, int a, int b, int c, bool cull)> GameRenderer_BuildRenderLists;
// void GameRenderer::RenderPaths(): paths and every map icon
extern dk2ml::Fn<void(void* renderer)> GameRenderer_RenderPaths;
// void RenderObject2D::UpdateRenderData(): builds the quad from origin, forward and right
extern dk2ml::Fn<void(void* object)> RenderObject2D_UpdateRenderData;
// Vector2 GameClient::ConvertMapToScreenCoords(Vector3) const: hidden result pointer, Vector3 passed as a pointer
extern dk2ml::Fn<float*(const void* gameClient, float* result, const Vector3* point)>
    GameClient_ConvertMapToScreenCoords;
// Which of these LTCG inlines changes between builds: 1.12 has all three; 1.13 none; the 114 build of 2026-12-02 has
// CollideWithBounds (called from Camera::Update) and RenderPaths but not ConvertMapToScreenCoords. Where inlined:
// - CollideWithBounds is inlined into GameClient::UpdateCamera, its one caller, before UpdateCamera's
//   Camera::UpdateViewMatrix call; nothing in UpdateCamera reads m_bounds before it.
// - RenderPaths is inlined into GameRenderer::RenderSceneUI: every UpdateRenderData call there is the paths' own. The
//   only thing after it that calls UpdateRenderData is RenderSniperTarget. The paths no longer project anything, so
//   the status column's perspective correction (the ConvertMapToScreenCoords pair Icons.cpp evened out) is gone.
extern dk2ml::Fn<void(void* renderer)> GameRenderer_RenderSceneUI;
extern dk2ml::Fn<void(void* renderer)> GameRenderer_RenderSniperTarget;
// void Camera::MoveToPoint_Add(const Vector3& pos): queues a camera position, clamped to m_bounds
extern dk2ml::Fn<void(void* camera, const Vector3* pos)> Camera_MoveToPoint_Add;
// void GameGUI::Profiles_Clicked(GUI::Item*, int): a trooper portrait. 1.12 calls MoveToPoint_Add from it; 1.13 has
// it inline: clears the queued moves, then m_moveTargets[0] = (trooper x, camera height, trooper z) clamped to
// m_bounds, and m_moveTargetsNum.
extern dk2ml::Fn<void(void* gameGUI, void* item, int clicks)> GameGUI_Profiles_Clicked;
// void GameClient::OnMapEnd(const BitPacker&): the mission's end. If the end point is near or past a side of the view,
// it clears the queued moves and queues (x, max(m_minHeight, min(m_actualPos.y, 0.4 * (min.y + max.y))), z) clamped to
// m_bounds, inline (114).
extern dk2ml::Fn<void(void* gameClient, const void* bitPacker)> GameClient_OnMapEnd;
// void GameClient::ReplaySkipTo(int time)
extern dk2ml::Fn<void(void* gameClient, int time)> GameClient_ReplaySkipTo;
// void GameInput::CheckKeyboardEvents(): the hotkeys; Esc calls OpenIngameMenu
extern dk2ml::Fn<void(void* gameInput)> GameInput_CheckKeyboardEvents;
// void GameGUI::OpenIngameMenu(): also called by the HUD's menu button (GameGUI::OnEvent)
extern dk2ml::Fn<void(void* gameGUI)> GameGUI_OpenIngameMenu;

// --- called functions ---
// Vector3 GameClient::ConvertScreenToMapCoords(float x, float y) const: hidden result pointer
extern dk2ml::Fn<Vector3*(const void* gameClient, Vector3* result, float x, float y)>
    GameClient_ConvertScreenToMapCoords;
extern dk2ml::Fn<void(void* camera)> Camera_UpdateViewMatrix;
extern dk2ml::Fn<void(void* camera, float left, float right, float bottom, float top, float zNear, float zFar)>
    Camera_SetProjectionOrtho;
// const Texture* TextureManagerImpl::Get(uint32_t id) const, on *g_textureManager
extern dk2ml::Fn<const void*(const void* manager, uint32_t id)> TextureManagerImpl_Get;

// the functions that survived inlining; flags are enums because their values change between ImGui versions
namespace imgui {
extern dk2ml::Fn<bool(const char* name, bool* open, int flags)> Begin;
extern dk2ml::Fn<void()> End;
extern dk2ml::Fn<bool(const char* label, bool* v)> Checkbox;
extern dk2ml::Fn<bool(const char* label, int dataType, void* data, const void* min, const void* max, const char* format,
                      int flags)>
    SliderScalar;
extern dk2ml::Fn<bool(const char* label, const ImVec2& size)> Button;
extern dk2ml::Fn<bool(const char* label, const ImVec2& size, int flags)> ButtonEx;
extern dk2ml::Fn<void(const char* fmt, ...)> Text;
extern dk2ml::Fn<void(const char* fmt, ...)> TextDisabled;
extern dk2ml::Fn<void()> Separator;
extern dk2ml::Fn<void(int flags)> SeparatorEx;
extern dk2ml::Fn<void(float offsetFromStartX, float spacing)> SameLine;
extern dk2ml::Fn<void()> Spacing;
extern dk2ml::Fn<void(float width)> Indent; // 0: the style's IndentSpacing
extern dk2ml::Fn<void(float width)> Unindent;
extern dk2ml::Fn<void()> AlignTextToFramePadding;
extern dk2ml::Fn<void(const ImVec4& color, const char* fmt, ...)> TextColored;
// Only style vars can be popped (no PopStyleColor/PopItemWidth/EndDisabled).
extern dk2ml::Fn<void(int var, float value)> PushStyleVarFloat;
extern dk2ml::Fn<void(int var, const ImVec2& value)> PushStyleVarVec2;
extern dk2ml::Fn<void(int count)> PopStyleVar;
// Specialized for its one caller: the id is baked in (one tab bar per window) and BeginTabBarEx takes its flags from
// r8, so they go in the third argument (ImGuiTabBarFlags_IsFocused, as stock adds).
extern dk2ml::Fn<bool(const char* ignoredId, int ignoredFlags, int flags)> BeginTabBar;
extern dk2ml::Fn<void()> EndTabBar; // only after a BeginTabBar that returned true
// open is ignored. No EndTabItem in this build: always pass ImGuiTabItemFlags_NoPushId.
extern dk2ml::Fn<bool(const char* label, bool* open, int flags)> BeginTabItem;
extern dk2ml::Enum ImGuiDataType_Float;
extern dk2ml::Enum ImGuiWindowFlags_NoCollapse;
extern dk2ml::Enum ImGuiWindowFlags_AlwaysAutoResize;
extern dk2ml::Enum ImGuiSeparatorFlags_Horizontal;
extern dk2ml::Enum ImGuiSliderFlags_Logarithmic;
extern dk2ml::Enum ImGuiStyleVar_WindowPadding;
extern dk2ml::Enum ImGuiStyleVar_WindowRounding;
extern dk2ml::Enum ImGuiStyleVar_FramePadding;
extern dk2ml::Enum ImGuiStyleVar_FrameRounding;
extern dk2ml::Enum ImGuiStyleVar_ItemSpacing;
extern dk2ml::Enum ImGuiStyleVar_ItemInnerSpacing;
extern dk2ml::Enum ImGuiStyleVar_GrabRounding;
extern dk2ml::Enum ImGuiTabBarFlags_IsFocused;
extern dk2ml::Enum ImGuiTabItemFlags_NoPushId;
extern dk2ml::Global<void*> GImGui;              // ImGuiContext*
extern dk2ml::Field<uint8_t> ImGuiContext_IO;     // ImGuiIO, inside the context
extern dk2ml::Field<bool> ImGuiIO_WantCaptureMouse;
extern dk2ml::Field<bool> ImGuiIO_WantCaptureKeyboard;

// The mouse is over an ImGui window, an item is held, or text is typed. GetIO is inlined away; NewFrame sets the
// flags before the FRAME event, so they're this frame's.
inline bool WantsInput()
{
    void* context = *GImGui;
    if (!context) {
        return false;
    }
    int io = ImGuiContext_IO.Offset();
    return dk2ml::At<bool>(context, io + ImGuiIO_WantCaptureMouse.Offset()) ||
           dk2ml::At<bool>(context, io + ImGuiIO_WantCaptureKeyboard.Offset());
}

// Which of Button/ButtonEx and Separator/SeparatorEx exist depends on the game build (the others were inlined).
inline bool WidgetsResolved()
{
    return (Button || ButtonEx) && (Separator || (SeparatorEx && ImGuiSeparatorFlags_Horizontal.Resolved()));
}
} // namespace imgui

// --- globals ---
extern dk2ml::Global<void*> g_pGameClient;
extern dk2ml::Global<void*> g_pGameGUI;
extern dk2ml::Global<void*> g_pEditor;                        // null outside the editor
extern dk2ml::Global<void*> g_pRenderer;
extern dk2ml::Global<void*> Light_Client_g_pDirectionalLight; // the sun; may be null
extern dk2ml::Global<uint8_t> Human_Client_typeList;          // LinkedList<Human_Client>
extern dk2ml::Global<uint32_t> PointerState_m_buttonsDown;     // mouse button bits
extern dk2ml::Global<uint32_t> PointerState_m_buttonsJustDown;
extern dk2ml::Global<void*> g_textureManager;                  // a TextureManagerImpl
// status badge texture ids
extern dk2ml::Global<uint32_t> g_goSilentStatusTexture;
extern dk2ml::Global<uint32_t> g_alwaysWaitStatusTexture;
extern dk2ml::Global<uint32_t> g_speedSyncStatusTexture;
extern dk2ml::Global<uint32_t> g_inShadowStatusTexture;
extern dk2ml::Global<uint32_t> g_covertStatusTexture;
extern dk2ml::Global<uint32_t> g_suspiciousStatusTexture;
extern dk2ml::Global<uint32_t> g_dangerAreaPathTexture;
constexpr uint32_t kMiddleButtonBit = 1u << 3;                 // in the PointerState button masks
extern dk2ml::Global<bool> Keyboard_m_keys;                    // bool[256] by eKeyCodes: use its address

// --- fields ---
extern dk2ml::Field<uint8_t> GameClient_m_freelook; // sFreelook: the dev menu's FPS camera
extern dk2ml::Field<bool> GameClient_sFreelook_bEnabled; // within m_freelook
extern dk2ml::Field<int> GameClient_m_viewport;          // int[4] x y w h: use its address
extern dk2ml::Field<uint8_t> GameClient_m_camera;        // use Camera()
extern dk2ml::Field<uint8_t> GameClient_m_server;        // GameClient::Server
extern dk2ml::Field<int> GameClient_Server_clientIndex;  // the local player
extern dk2ml::Field<int> GameCommon_m_gameTime;          // ms; GameCommon is GameClient's base, at offset 0

extern dk2ml::Field<Vector3> Camera_m_impulse;
extern dk2ml::Field<Vector3> Camera_m_pos;
extern dk2ml::Field<Vector3> Camera_m_actualPos;
extern dk2ml::Field<Vector3> Camera_m_rotAngles;    // degrees (pitch, yaw, roll)
extern dk2ml::Field<bool> Camera_m_beautyMode;
extern dk2ml::Field<Vector3> Camera_m_beautyAngles; // stock tilt in x, -20..0
extern dk2ml::Field<Vector3> Camera_m_moveTargets;  // Vector3[kCameraMoveTargets]: use its address
extern dk2ml::Global<void*> g_pGUIManager;
extern dk2ml::Field<void*> GUIManager_m_pHoverItem; // GUI::Item* under the cursor, as the game tracks it
// The top-left trooper cards: GUI::Item* per card and, in parallel, the entity id each shows (0: unused). Profiles_Init
// makes the cards once per GUI load and later only refills the ids.
extern dk2ml::Field<uint8_t> GameGUI_m_profiles; // List<GUI::Item *>
extern dk2ml::Field<uint8_t> GameGUI_m_profileHumans; // List<unsigned int>
extern dk2ml::Field<void*> List_Items_m_list;
extern dk2ml::Field<int> List_Items_m_elements;
extern dk2ml::Field<void*> List_UInt_m_list;
extern dk2ml::Field<int> List_UInt_m_elements;
extern dk2ml::Field<int> Camera_m_moveTargetsNum;
extern dk2ml::Field<int> Camera_m_moveTargetsIndex;
constexpr int kCameraMoveTargets = 7;
extern dk2ml::Field<float> Camera_m_minHeight;
extern dk2ml::Field<float> Camera_m_fov; // degrees
extern dk2ml::Field<float> Camera_m_aspectRatio;
extern dk2ml::Field<Bounds> Camera_m_bounds;
extern dk2ml::Field<float> Camera_m_matView; // float[16], row-major [R | -R*pos]: use its address
extern dk2ml::Field<float> Camera_m_matProjection; // float[16], row-major, [14] = -1 (perspective): use its address
extern dk2ml::TypeSize sizeof_Camera; // no vtable, safe to copy

extern dk2ml::Field<uint8_t> GameRenderer_m_map; // GameRenderer::sMap
extern dk2ml::Field<int> GameRenderer_sMap_width; // the map spans -width/2..width/2 in X
extern dk2ml::Field<int> GameRenderer_sMap_height; // and -height/2..height/2 in Z
extern dk2ml::Field<float> GameRenderer_sMap_depthBounds; // float[2]: lowest and highest geometry
extern dk2ml::Field<uint8_t> GameRenderer_m_camera; // the frame's copy of the view camera
extern dk2ml::Field<int> GameRenderer_m_viewport; // int[4] x y w h
extern dk2ml::Field<uint32_t> GameRenderer_m_selectionTexture; // uint32_t[3]
extern dk2ml::Field<uint8_t> GameRenderer_m_renderOptions; // GameRenderer::sRenderOptions
extern dk2ml::Field<bool> sRenderOptions_gui; // false: RenderGUIItems draws nothing (ImGui is drawn after it)
extern dk2ml::Field<bool> sRenderOptions_plans; // false: no paths, waypoints or world text (the replay's "hide UI")

extern dk2ml::Field<uint32_t> RenderObject2D_texture;
extern dk2ml::Field<bool> RenderObject2D_bNeedsUpdate;
extern dk2ml::Field<Vector3> RenderObject2D_origin;
extern dk2ml::Field<Vector3> RenderObject2D_forward; // scaled by the X size
extern dk2ml::Field<Vector3> RenderObject2D_right; // scaled by the Y size
extern dk2ml::Field<float> RenderObject2D_size; // Vector2
extern dk2ml::Field<char> RenderObject2D_quad; // Render2D::Quad: 4 Render::Vertex3D around the edge
extern dk2ml::Field<Vector3> Vertex3D_pos;
extern dk2ml::TypeSize sizeof_Vertex3D;
extern dk2ml::Field<char> Texture_fileName; // char[512]

extern dk2ml::Field<uint8_t> GameGUI_m_deploySlots; // List<sDeploySlot*>
extern dk2ml::Field<int> List_DeploySlots_m_elements;

extern dk2ml::Field<Vector3> Entity_Common_m_forward; // a light's direction, pointing down
extern dk2ml::Field<void*> Entity_Common_m_pTemplate; // a Human_Template for humans
extern dk2ml::Field<float> Entity_Common_m_health;
extern dk2ml::Field<Vector3> Entity_Common_m_origin; // at the feet
extern dk2ml::Field<uint32_t> Entity_Common_m_id;
extern dk2ml::Field<bool> Entity_Client_m_bHiddenInFOW; // humans derive from Entity_Client

extern dk2ml::Field<void*> LinkedList_Human_head; // the sentinel
extern dk2ml::Field<void*> LinkedList_Human_next;
extern dk2ml::Field<void*> LinkedList_Human_owner;
extern dk2ml::Field<uint8_t> Human_Client_linkType; // its node in typeList
extern dk2ml::Field<uint32_t> Human_Client_m_ownerMask; // bit n: client n controls it
extern dk2ml::Field<int> Human_Template_type; // eHumanType
extern dk2ml::Field<bool> Human_Template_isVIP;

// --- enum values ---
extern dk2ml::Enum CGAMESTATE_RUNNING; // GameClient::eCGameState
extern dk2ml::Enum HUMAN_GOODGUY; // eHumanType
// GUI::Item::eItemEventType
extern dk2ml::Enum EVENT_CLICK;
extern dk2ml::Enum EVENT_CURSOR_HOVER;
extern dk2ml::Enum EVENT_CURSOR_HOVER_END;
extern dk2ml::Enum EVENT_CURSOR_DOWN;
extern dk2ml::Enum EVENT_CURSOR_UP;
extern dk2ml::Enum KEY_MENU; // eKeyCodes: Alt

inline void* GameClient()
{
    return *g_pGameClient;
}

inline void* Camera(void* gameClient)
{
    return static_cast<char*>(gameClient) + GameClient_m_camera.Offset();
}

inline bool FreelookEnabled(void* gameClient)
{
    return dk2ml::At<bool>(gameClient, GameClient_m_freelook.Offset() + GameClient_sFreelook_bEnabled.Offset());
}

// The local player's living troopers, not VIPs (GameClient::OnDeployFinished's filter). Returns how many it wrote.
int OwnTroopers(void* gameClient, Vector3* out, int max);

// Every human in Human_Client::typeList (troopers, enemies, civilians), dead ones included. Returns how many it wrote.
int Humans(void** out, int max);
void* FindHuman(uint32_t id); // by Entity_Common::m_id; null if gone

inline bool MissionRunning()
{
    return api->GetGameState() == CGAMESTATE_RUNNING.Get();
}

// GameClient::IsDeploying is inlined away. The deploy slots exist exactly while troops are placed.
inline bool Deploying()
{
    void* gui = *g_pGameGUI;
    return gui && dk2ml::At<int>(gui, GameGUI_m_deploySlots.Offset() + List_DeploySlots_m_elements.Offset()) > 0;
}

// a flag in g_pRenderer->m_renderOptions; null without a renderer or the names
inline bool* RenderOption(const dk2ml::Field<bool>& option)
{
    bool bound = g_pRenderer && GameRenderer_m_renderOptions.Resolved() && option.Resolved();
    void* renderer = bound ? *g_pRenderer : nullptr;
    if (!renderer) {
        return nullptr;
    }
    return &dk2ml::At<bool>(renderer, GameRenderer_m_renderOptions.Offset() + option.Offset());
}

// The editor's orthographic camera replaces m_camera every frame, and it picks clicks with its own math.
inline bool Editing()
{
    return *g_pEditor != nullptr;
}

} // namespace game
