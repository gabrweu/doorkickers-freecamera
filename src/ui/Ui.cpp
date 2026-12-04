// The in-mission settings window, drawn with the game's ImGui.
#define WIN32_LEAN_AND_MEAN
#include <windows.h>

#include <algorithm>
#include <cstdio>
#include <string>

#include "BuildTime.h"
#include "Freecam.h"
#include "game/Game.h"
#include "settings/Settings.h"

namespace {

namespace imgui = game::imgui;

int* g_rebindSlot = nullptr;
bool g_keysHeldAtRebindStart[256] = {};

constexpr DWORD kResetConfirmMs = 3000; // the second click's window
DWORD g_resetArmedAt = 0;

constexpr int kVkUnassigned = 0x07;
constexpr int kVkReserved = 0xFF;

std::string KeyName(int vk)
{
    switch (vk) { // mouse buttons have no scan code, so GetKeyNameText can't name them
    case VK_MBUTTON: return "Middle mouse";
    case VK_XBUTTON1: return "Mouse 4 (back)";
    case VK_XBUTTON2: return "Mouse 5 (forward)";
    }

    UINT scan = MapVirtualKeyW(vk, MAPVK_VK_TO_VSC);
    LONG lParam = static_cast<LONG>(scan) << 16;
    switch (vk) { // extended keys need bit 24 for the right name
    // clang-format off
    case VK_INSERT: case VK_DELETE: case VK_HOME: case VK_END: case VK_PRIOR: case VK_NEXT:
    case VK_LEFT: case VK_RIGHT: case VK_UP: case VK_DOWN: case VK_DIVIDE: case VK_NUMLOCK:
    case VK_RMENU: case VK_RCONTROL:
        lParam |= 1 << 24;
        break;
    // clang-format on
    }

    char name[64] = {};
    if (scan && GetKeyNameTextA(lParam, name, sizeof(name)) > 0) {
        return name;
    }
    char hex[16];
    sprintf_s(hex, "0x%02X", vk);
    return hex;
}

bool Button(const char* label)
{
    if (imgui::Button) {
        return imgui::Button(label, ImVec2{0, 0});
    }
    return imgui::ButtonEx(label, ImVec2{0, 0}, 0);
}

// Ctrl+click can type a value out of range.
bool Slider(const char* label, float* v, Range range, const char* format, int flags = 0)
{
    bool changed = imgui::SliderScalar(label, static_cast<int>(imgui::ImGuiDataType_Float.Get()), v, &range.min,
                                       &range.max, format, flags);
    *v = std::clamp(*v, range.min, range.max);
    return changed;
}

void Separator()
{
    if (imgui::Separator) {
        imgui::Separator();
        return;
    }
    imgui::SeparatorEx(static_cast<int>(imgui::ImGuiSeparatorFlags_Horizontal.Get()));
}

constexpr ImVec4 kAccent{0.976f, 0.482f, 0.012f, 1.0f}; // the HUD button's "on" orange
constexpr float kIndent = 10.0f;
constexpr int kStyleVars = 7; // PushStyle's count

int StyleVar(const dk2ml::Enum& var)
{
    return static_cast<int>(var.Get());
}

// Around Begin..End (Begin reads WindowPadding), so other windows keep their style.
void PushStyle()
{
    imgui::PushStyleVarVec2(StyleVar(imgui::ImGuiStyleVar_WindowPadding), {14.0f, 12.0f});
    imgui::PushStyleVarVec2(StyleVar(imgui::ImGuiStyleVar_FramePadding), {8.0f, 4.0f});
    imgui::PushStyleVarVec2(StyleVar(imgui::ImGuiStyleVar_ItemSpacing), {8.0f, 5.0f});
    imgui::PushStyleVarVec2(StyleVar(imgui::ImGuiStyleVar_ItemInnerSpacing), {6.0f, 4.0f});
    imgui::PushStyleVarFloat(StyleVar(imgui::ImGuiStyleVar_WindowRounding), 6.0f);
    imgui::PushStyleVarFloat(StyleVar(imgui::ImGuiStyleVar_FrameRounding), 4.0f);
    imgui::PushStyleVarFloat(StyleVar(imgui::ImGuiStyleVar_GrabRounding), 4.0f);
}

void PopStyle()
{
    imgui::PopStyleVar(kStyleVars);
}

void BeginSection(const char* title)
{
    imgui::Spacing();
    Separator();
    imgui::Spacing();
    imgui::TextColored(kAccent, "%s", title);
    imgui::Indent(kIndent);
}

void EndSection()
{
    imgui::Unindent(kIndent);
}

// No EndTabItem needed: NoPushId.
bool BeginTab(const char* label)
{
    return imgui::BeginTabItem(label, nullptr, static_cast<int>(imgui::ImGuiTabItemFlags_NoPushId.Get()));
}

// bindings hold the generic modifier, not the left/right one
int GenericModifier(int vk)
{
    switch (vk) {
    case VK_LSHIFT:
    case VK_RSHIFT: return VK_SHIFT;
    case VK_LCONTROL:
    case VK_RCONTROL: return VK_CONTROL;
    case VK_LMENU:
    case VK_RMENU: return VK_MENU;
    default: return vk;
    }
}

// Keys held when rebinding started count once released. The scan starts at VK_MBUTTON: left and right are the
// game's order buttons.
void UpdateRebind()
{
    if (!game::api->IsGameFocused()) {
        return;
    }

    for (int vk = VK_MBUTTON; vk < kVkReserved; ++vk) {
        if (vk == kVkUnassigned) {
            continue;
        }

        bool down = (GetAsyncKeyState(vk) & 0x8000) != 0;
        if (!down) {
            g_keysHeldAtRebindStart[vk] = false;
            continue;
        }
        bool genericModifier = vk == VK_SHIFT || vk == VK_CONTROL || vk == VK_MENU;
        if (g_keysHeldAtRebindStart[vk] || genericModifier) {
            continue;
        }

        if (vk != VK_ESCAPE) {
            *g_rebindSlot = GenericModifier(vk);
        }
        g_rebindSlot = nullptr;
        return;
    }
}

void KeyRow(const char* label, int* slot)
{
    if (g_rebindSlot == slot) {
        imgui::Text("%s: press a key or mouse button (Esc cancels)...", label);
        return;
    }

    imgui::AlignTextToFramePadding();
    imgui::Text("%s: %s", label, KeyName(*slot).c_str());
    imgui::SameLine(0.0f, -1.0f);
    char button[96];
    sprintf_s(button, "Change##%s", label);
    if (Button(button) && !g_rebindSlot) {
        g_rebindSlot = slot;
        for (int vk = 0; vk < 256; ++vk) {
            g_keysHeldAtRebindStart[vk] = (GetAsyncKeyState(vk) & 0x8000) != 0;
        }
    }
}

void DrawStatus()
{
    BeginSection("Status");
    imgui::Text("Rotation %.0f deg, tilt %.0f deg", Camera_Yaw(), Camera_Tilt());

    float orbitDistance = 0;
    if (game::Deploying()) {
        imgui::TextDisabled("troop placement: stock camera until the mission starts");
    } else if (!Camera_Engaged()) {
        imgui::TextDisabled("dormant: stock camera until you use a freecam control");
    } else if (Camera_Orbit(&orbitDistance)) {
        imgui::TextDisabled("orbit: distance %.1f", orbitDistance);
    } else {
        imgui::TextDisabled("orbit: idle");
    }

    if (Button("Toggle locked / unlocked view")) {
        Camera_ToggleView();
    }
    EndSection();
}

bool DrawMouseTab()
{
    Settings& s = g_settings;
    bool changed = false;

    BeginSection("Drags");
    changed |= Slider("Mouse sensitivity", &s.mouseSensitivity, kMouseSensitivityRange, "%.2fx");
    changed |= imgui::Checkbox("Reverse orbit drag (rotate/tilt)", &s.reverseOrbitDrag);
    changed |= imgui::Checkbox("Reverse look-in-place drag", &s.reverseLookDrag);
    changed |= imgui::Checkbox("Lock rotation (drags only tilt)", &s.lockDragRotation);
    changed |= imgui::Checkbox("Lock tilt (drags only rotate)", &s.lockDragTilt);
    imgui::TextDisabled("both locks are also on the HUD camera wheel");
    EndSection();

    BeginSection("Cursor");
    changed |= imgui::Checkbox("Hide the cursor while dragging", &s.hideCursorWhileDragging);
    imgui::TextDisabled("otherwise a move cursor");
    changed |= imgui::Checkbox("After a drag, put the cursor at the screen center", &s.cursorToCenterAfterDrag);
    imgui::TextDisabled("otherwise back where the drag started");
    EndSection();
    return changed;
}

bool DrawCameraTab()
{
    Settings& s = g_settings;
    bool changed = false;

    BeginSection("Rotation and tilt");
    changed |= Slider("Rotate hotkey step", &s.rotateStep, kRotateStepRange, "%.0f deg");
    imgui::TextDisabled("0 = turn while the hotkey is held");
    if (s.rotateStep <= 0) {
        changed |= Slider("Hotkey rotate speed", &s.keyRotateSpeed, kKeyRotateSpeedRange, "%.0f deg/s");
    }
    changed |= Slider("Max tilt", &s.maxTilt, kMaxTiltRange, "%.0f deg");
    changed |= Slider("Smoothing", &s.smoothing, kSmoothingRange, "%.2f s");
    EndSection();

    BeginSection("Zoom");
    // logarithmic, so the close end isn't squeezed
    changed |= Slider("Closest zoom", &s.zoomInFactor, kZoomInFactorRange, "%.3fx stock",
                      static_cast<int>(imgui::ImGuiSliderFlags_Logarithmic.Get()));
    changed |= Slider("Farthest zoom", &s.zoomOutFactor, kZoomOutFactorRange, "%.1fx stock");
    changed |= Slider("Field of view", &s.fov, kFovRange, "%.0f deg");
    imgui::TextDisabled("vertical; 20 = stock");
    EndSection();

    BeginSection("Map edges");
    changed |= imgui::Checkbox("Allow the camera to go outside the map", &s.allowOutsideMap);
    if (!s.allowOutsideMap) {
        changed |= Slider("Room beyond the map edges", &s.edgeRoom, kEdgeRoomRange, "%.0f");
    }
    EndSection();

    BeginSection("Display");
    changed |= imgui::Checkbox("Map icons face the camera", &s.uprightIcons);
    imgui::TextDisabled("otherwise flat on the ground");
    changed |= imgui::Checkbox("Camera button in the bottom bar", &s.hudButton);
    imgui::TextDisabled("opens the camera wheel; the hotkeys work either way");
    EndSection();
    return changed;
}

bool DrawLockedViewTab()
{
    Settings& s = g_settings;
    bool changed = false;

    BeginSection("Switching");
    changed |= imgui::Checkbox("Start missions in the locked view", &s.startLocked);
    imgui::TextDisabled("after troop placement");
    changed |= imgui::Checkbox("Center on the screen center", &s.lockedScreenCenter);
    imgui::TextDisabled("otherwise on the trooper nearest the cursor");
    changed |= imgui::Checkbox("Put the cursor at the screen center on switching", &s.cursorToCenterOnLock);
    EndSection();

    BeginSection("View");
    changed |= Slider("Angle", &s.lockedTilt, kLockedTiltRange, "%.0f deg");
    changed |= Slider("Heading", &s.lockedHeading, kLockedHeadingRange, "%.0f deg");
    imgui::TextDisabled("0 = north-up");
    changed |= Slider("Zoom", &s.lockedZoom, kLockedZoomRange, "%.2f");
    imgui::TextDisabled("0 = stock closest, 1 = stock farthest");
    imgui::TextDisabled("The HUD camera wheel and the north-up hotkey change these while the locked view shows.");
    EndSection();
    return changed;
}

void DrawKeysTab()
{
    Settings& s = g_settings;

    BeginSection("Hold with the mouse");
    KeyRow("Rotate/tilt", &s.rotateModifier);
    KeyRow("Look around in place", &s.lookModifier);
    EndSection();

    BeginSection("Camera hotkeys");
    KeyRow("Rotate left", &s.rotateLeftKey);
    KeyRow("Rotate right", &s.rotateRightKey);
    KeyRow("Toggle locked / unlocked view", &s.toggleViewKey);
    KeyRow("Reset to north-up", &s.resetHeadingKey);
    EndSection();

    BeginSection("Display");
    KeyRow("Hide / show the UI", &s.hideUiKey);
    imgui::TextDisabled("HUD, paths and map icons; the menus still show");
    EndSection();
}

bool DrawResetButton()
{
    bool resetArmed = g_resetArmedAt != 0 && GetTickCount() - g_resetArmedAt < kResetConfirmMs;
    if (!Button(resetArmed ? "Click again to reset all settings##reset" : "Reset all settings##reset")) {
        return false;
    }

    if (!resetArmed) {
        g_resetArmedAt = GetTickCount();
        return false;
    }
    g_settings = Settings{};
    g_rebindSlot = nullptr;
    g_resetArmedAt = 0;
    return true;
}

// Returns true if a setting changed.
bool DrawSettings()
{
    bool changed = false;
    if (g_rebindSlot) {
        int before = *g_rebindSlot;
        UpdateRebind();
        // finished with a key or Esc; saving an unchanged value is harmless
        changed |= g_rebindSlot == nullptr && before != 0;
    }

    imgui::TextDisabled("era's Free Camera version %s, built %s", PLUGIN_VERSION, PLUGIN_BUILD_TIME);
    DrawStatus();

    imgui::Spacing();
    if (imgui::BeginTabBar(nullptr, 0, static_cast<int>(imgui::ImGuiTabBarFlags_IsFocused.Get()))) {
        if (BeginTab("Mouse")) {
            changed |= DrawMouseTab();
        }
        if (BeginTab("Camera")) {
            changed |= DrawCameraTab();
        }
        if (BeginTab("Locked view")) {
            changed |= DrawLockedViewTab();
        }
        if (BeginTab("Hotkeys")) {
            DrawKeysTab();
        }
        imgui::EndTabBar();
    }

    imgui::Spacing();
    Separator();
    imgui::Spacing();
    changed |= DrawResetButton();
    return changed;
}

// Sliders report changes every frame while dragged, so saving waits for a pause.
constexpr DWORD kSaveDelayMs = 500;
bool g_dirty = false;
DWORD g_lastChange = 0;

} // namespace

bool Ui_IsRebinding()
{
    return g_rebindSlot != nullptr;
}

void Ui_SettingsChanged()
{
    g_dirty = true;
    g_lastChange = GetTickCount();
}

void Ui_Draw()
{
    if (g_dirty && GetTickCount() - g_lastChange >= kSaveDelayMs) {
        g_dirty = false;
        Settings_Save();
    }

    if (!g_windowOpen) {
        g_rebindSlot = nullptr;
        return;
    }

    // Outside a mission the keys that close it aren't read, and its capture would report a menu open.
    bool open = game::MissionRunning();
    bool changed = false;
    if (open) {
        int flags =
            static_cast<int>(imgui::ImGuiWindowFlags_NoCollapse.Get() | imgui::ImGuiWindowFlags_AlwaysAutoResize.Get());
        PushStyle();
        if (imgui::Begin("era's Free Camera##dk2ml_freecam", &open, flags)) {
            changed = DrawSettings();
            imgui::SameLine(0.0f, -1.0f); // after Reset
            if (Button("Close")) {
                open = false;
            }
        }
        imgui::End();
        PopStyle();
    }

    if (changed) {
        Ui_SettingsChanged();
    }
    if (!open) {
        g_windowOpen = false;
        g_rebindSlot = nullptr;
        g_dirty = false;
        Settings_Save();
    }
}
