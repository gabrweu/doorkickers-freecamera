// The hide-UI hotkey: turns off the renderer's GUI and plans flags while a mission or replay runs. Menus, troop
// placement and loading always show.
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>

#include "Freecam.h"
#include "game/Game.h"
#include "settings/Settings.h"

namespace {

bool g_hidden = false;  // the player's toggle
bool g_applied = false; // the flags are ours
bool g_savedGui = true;
bool g_savedPlans = true; // the replay's "hide UI" turns it off too
bool g_keyWasDown = false;
bool g_loggedMissing = false;

bool KeyDown(int vk)
{
    return (GetAsyncKeyState(vk) & 0x8000) != 0;
}

bool IsChordModifier(int vk)
{
    switch (vk) {
    case VK_CONTROL:
    case VK_LCONTROL:
    case VK_RCONTROL:
    case VK_MENU:
    case VK_LMENU:
    case VK_RMENU: return true;
    default: return false;
    }
}

bool Listening()
{
    return game::api->IsGameFocused() && !Ui_IsRebinding() && !Freecam_WindowUsesInput() && !Freecam_GameMenuOpen() &&
           !HudButton_DialogOpen();
}

// Ctrl or Alt held makes it another key combination, unless the key is Ctrl or Alt itself.
bool ReadPress()
{
    int vk = g_settings.hideUiKey;
    bool down = KeyDown(vk);
    bool pressed = down && !g_keyWasDown;
    g_keyWasDown = down;

    bool chord = !IsChordModifier(vk) && (KeyDown(VK_CONTROL) || KeyDown(VK_MENU));
    return pressed && !chord && Listening();
}

void Apply(bool* gui, bool* plans, bool hide)
{
    if (hide) {
        g_savedGui = *gui;
        g_savedPlans = *plans;
        *gui = false;
        *plans = false;
    } else {
        *gui = g_savedGui;
        *plans = g_savedPlans;
    }
    g_applied = hide;
}

} // namespace

void HideUi_Update()
{
    bool named = game::g_pRenderer && game::GameRenderer_m_renderOptions.Resolved() &&
                 game::sRenderOptions_gui.Resolved() && game::sRenderOptions_plans.Resolved();
    if (!named) {
        if (!g_loggedMissing) {
            game::api->Log("the hide-UI key is off (renderer names missing in this game build)");
            g_loggedMissing = true;
        }
        return;
    }

    bool* gui = game::RenderOption(game::sRenderOptions_gui);
    bool* plans = game::RenderOption(game::sRenderOptions_plans);
    if (!gui || !plans) {
        return;
    }

    if (ReadPress()) {
        g_hidden = !g_hidden;
    }

    bool inMission = game::MissionRunning() && !game::Deploying() && !game::Editing();
    bool wantHidden = g_hidden && inMission && !Freecam_GameMenuOpen();
    if (wantHidden != g_applied) {
        Apply(gui, plans, wantHidden);
    }
}

bool HideUi_Hidden()
{
    return g_applied;
}
