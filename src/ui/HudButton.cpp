// The HUD buttons and their wheels (gui/freecam_hud.xml), moved into the bottom bars each frame: the camera wheel's
// button in both bars, the replay wheel's only in the replay bar. The GUI kit has no checked state, so each toggle is
// two Buttons and the matching one is shown. XML has no click-outside event, so the hover callbacks track our items and
// a press anywhere else closes the open wheel.
#include "Freecam.h"
#include "game/Game.h"
#include "settings/Settings.h"

namespace {

struct Wheel {
    const char* item;
    bool wired; // until the next GUI reload
    bool gaveUp;
};

Wheel g_cameraWheel = {"#dk2ml_freecam_wheel", false, false};
Wheel g_replayWheel = {"#dk2ml_freecam_replay_wheel", false, false};
Wheel* const kWheels[] = {&g_cameraWheel, &g_replayWheel};

struct HudButton {
    const char* containerItem; // both state Buttons
    const char* offButton;
    const char* onButton; // shown while isOn()
    const char* barItem;
    bool (*isOn)();
    Wheel* wheel;
    bool gaveUp;
};

HudButton g_buttons[] = {
    {"#dk2ml_freecam_lock", "#dk2ml_freecam_lock_off", "#dk2ml_freecam_lock_on", "HUD", Camera_LockedViewShown,
     &g_cameraWheel, false},
    {"#dk2ml_freecam_lock_replay", "#dk2ml_freecam_lock_replay_off", "#dk2ml_freecam_lock_replay_on", "HUD_Replay_Full",
     Camera_LockedViewShown, &g_cameraWheel, false},
    {"#dk2ml_freecam_replay", "#dk2ml_freecam_replay_off", "#dk2ml_freecam_replay_on", "HUD_Replay_Full",
     Camera_Following, &g_replayWheel, false},
};

enum class Slice {
    Lock,
    RotateLeft,
    TiltDown,
    Reset,
    NorthUp,
    TiltUp,
    RotateRight,
};

struct WheelSlice {
    const char* item;
    Slice slice;
};

// all on the camera wheel
const WheelSlice kSlices[] = {
    {"#dk2ml_freecam_wheel_lock", Slice::Lock},
    {"#dk2ml_freecam_wheel_rotate_left", Slice::RotateLeft},
    {"#dk2ml_freecam_wheel_tilt_down", Slice::TiltDown},
    {"#dk2ml_freecam_wheel_reset", Slice::Reset},
    {"#dk2ml_freecam_wheel_north", Slice::NorthUp},
    {"#dk2ml_freecam_wheel_tilt_up", Slice::TiltUp},
    {"#dk2ml_freecam_wheel_rotate_right", Slice::RotateRight},
};

bool DragRotationLocked()
{
    return g_settings.lockDragRotation;
}

void FlipDragRotationLock()
{
    g_settings.lockDragRotation = !g_settings.lockDragRotation;
    Ui_SettingsChanged();
}

bool DragTiltLocked()
{
    return g_settings.lockDragTilt;
}

void FlipDragTiltLock()
{
    g_settings.lockDragTilt = !g_settings.lockDragTilt;
    Ui_SettingsChanged();
}

struct WheelToggle {
    Wheel* wheel;
    const char* offItem;
    const char* onItem;
    bool (*isOn)();
    void (*flip)();
};

const WheelToggle kToggles[] = {
    {&g_cameraWheel, "#dk2ml_freecam_wheel_lockrot_off", "#dk2ml_freecam_wheel_lockrot_on", DragRotationLocked,
     FlipDragRotationLock},
    {&g_cameraWheel, "#dk2ml_freecam_wheel_locktilt_off", "#dk2ml_freecam_wheel_locktilt_on", DragTiltLocked,
     FlipDragTiltLock},
    {&g_replayWheel, "#dk2ml_freecam_wheel_follow_off", "#dk2ml_freecam_wheel_follow_on", Camera_Following,
     Camera_ToggleFollow},
};

constexpr const char* kDialogItem = "#dk2ml_freecam_reset_dialog";
constexpr const char* kDialogYes = "#dk2ml_freecam_reset_yes";

Wheel* g_openWheel = nullptr;
void* g_hovered = nullptr; // our item under the cursor
void* g_heldSlice = nullptr; // a held tilt slice

// Items found so far, by the address of their name constant, until the next GUI reload. A whole-GUI search walks
// every item, and these run every frame.
struct FoundItem {
    const char* name;
    void* item;
};

constexpr int kMaxFoundItems = 40;
FoundItem g_found[kMaxFoundItems];
int g_foundCount = 0;

// Our names are unique, so `under` only narrows the first search.
void* Item(const char* name, void* under = nullptr)
{
    for (int i = 0; i < g_foundCount; ++i) {
        if (g_found[i].name == name) {
            return g_found[i].item;
        }
    }

    void* item = dk2ml::gui::Find(game::api, name, under);
    if (item && g_foundCount < kMaxFoundItems) {
        g_found[g_foundCount++] = {name, item};
    }
    return item;
}

// --- the wheels ---

void ReleaseTilt()
{
    if (g_heldSlice) {
        g_heldSlice = nullptr;
        Camera_WheelHoldTilt(0);
    }
}

void CloseWheel()
{
    ReleaseTilt();
    g_hovered = nullptr; // a hidden slice gets no "hover end"
    Wheel* wheel = g_openWheel;
    g_openWheel = nullptr;
    void* item = wheel ? Item(wheel->item) : nullptr;
    if (item) {
        dk2ml::gui::Show(game::api, item, false);
    }
}

// A wheel moves into the clicked button's item. The other button's wheel replaces an open one.
void ToggleWheel(const HudButton& b)
{
    Wheel* wasOpen = g_openWheel;
    if (wasOpen) {
        CloseWheel();
    }
    if (wasOpen == b.wheel) {
        return;
    }

    const DK2ML_API* api = game::api;
    void* wheel = Item(b.wheel->item);
    void* container = Item(b.containerItem);
    if (!wheel || !container || !b.wheel->wired) {
        return;
    }
    if (dk2ml::gui::Parent(api, wheel) != container && !dk2ml::gui::AddChild(api, container, wheel)) {
        api->Log("failed to move %s to %s", b.wheel->item, b.barItem);
        return;
    }
    dk2ml::gui::Show(api, wheel);
    g_openWheel = b.wheel;
}

void Hovered(void* item, float, float, void*)
{
    g_hovered = item;
}

void HoverEnded(void* item, float, float, void*)
{
    if (g_hovered == item) {
        g_hovered = nullptr;
    }
    if (g_heldSlice == item) {
        ReleaseTilt(); // like letting go of the key
    }
}

// No and Esc only hide it (in the XML); Yes calls ResetConfirmed.
void OpenResetDialog()
{
    CloseWheel();
    void* dialog = Item(kDialogItem);
    if (dialog) {
        dk2ml::gui::Show(game::api, dialog);
    }
}

void ResetConfirmed(void*, float, float, void*)
{
    if (game::Editing()) {
        return;
    }

    Settings_ResetCameraView();
    Ui_SettingsChanged();
    Camera_GoToLockedView();
}

void SliceClicked(void*, float, float, void* user)
{
    if (game::Editing()) {
        return;
    }

    switch (static_cast<const WheelSlice*>(user)->slice) {
    case Slice::RotateLeft: Camera_WheelRotate(-1); break;
    case Slice::RotateRight: Camera_WheelRotate(1); break;
    case Slice::NorthUp: Camera_WheelResetHeading(); break;
    case Slice::Lock: Camera_ToggleView(); break;
    case Slice::Reset: OpenResetDialog(); break;
    case Slice::TiltUp:
    case Slice::TiltDown: break; // while held (TiltPressed)
    }
}

void TiltPressed(void* item, float, float, void* user)
{
    if (game::Editing()) {
        return;
    }

    bool up = static_cast<const WheelSlice*>(user)->slice == Slice::TiltUp;
    g_heldSlice = item;
    Camera_WheelHoldTilt(up ? 1 : -1);
}

void TiltReleased(void*, float, float, void*)
{
    ReleaseTilt();
}

bool WireSlice(void* wheel, const WheelSlice& s)
{
    const DK2ML_API* api = game::api;
    void* item = Item(s.item, wheel);
    void* user = const_cast<WheelSlice*>(&s);
    bool wired = item && dk2ml::gui::OnAction(api, item, game::EVENT_CLICK.Get(), SliceClicked, user) &&
                 dk2ml::gui::OnAction(api, item, game::EVENT_CURSOR_HOVER.Get(), Hovered) &&
                 dk2ml::gui::OnAction(api, item, game::EVENT_CURSOR_HOVER_END.Get(), HoverEnded);

    bool tilt = s.slice == Slice::TiltUp || s.slice == Slice::TiltDown;
    if (wired && tilt) {
        wired = dk2ml::gui::OnAction(api, item, game::EVENT_CURSOR_DOWN.Get(), TiltPressed, user) &&
                dk2ml::gui::OnAction(api, item, game::EVENT_CURSOR_UP.Get(), TiltReleased);
    }
    return wired;
}

void ShowIfChanged(void* item, bool show)
{
    if (item && dk2ml::gui::IsShown(game::api, item) != show) {
        dk2ml::gui::Show(game::api, item, show);
    }
}

// Returns the Button now shown.
void* SyncToggle(void* wheel, const WheelToggle& t)
{
    bool on = t.isOn();
    void* onItem = Item(t.onItem, wheel);
    void* offItem = Item(t.offItem, wheel);
    ShowIfChanged(onItem, on);
    ShowIfChanged(offItem, !on);
    return on ? onItem : offItem;
}

void ToggleClicked(void*, float, float, void* user)
{
    if (game::Editing()) {
        return;
    }

    const WheelToggle& t = *static_cast<const WheelToggle*>(user);
    t.flip();

    // The hidden Button gets no hover end, and the cursor is on its replacement.
    void* wheel = Item(t.wheel->item);
    if (wheel) {
        g_hovered = SyncToggle(wheel, t);
    }
}

bool WireToggleButton(void* wheel, const char* name, const WheelToggle& t)
{
    const DK2ML_API* api = game::api;
    void* item = Item(name, wheel);
    void* user = const_cast<WheelToggle*>(&t);
    return item && dk2ml::gui::OnAction(api, item, game::EVENT_CLICK.Get(), ToggleClicked, user) &&
           dk2ml::gui::OnAction(api, item, game::EVENT_CURSOR_HOVER.Get(), Hovered) &&
           dk2ml::gui::OnAction(api, item, game::EVENT_CURSOR_HOVER_END.Get(), HoverEnded);
}

bool WireResetDialog()
{
    void* dialog = Item(kDialogItem);
    void* yes = dialog ? Item(kDialogYes, dialog) : nullptr;
    return yes && dk2ml::gui::OnAction(game::api, yes, game::EVENT_CLICK.Get(), ResetConfirmed);
}

// Returns the name that failed, or null.
const char* WireWheelItems(Wheel& w, void* wheel)
{
    if (&w == &g_cameraWheel) {
        for (const WheelSlice& s : kSlices) {
            if (!WireSlice(wheel, s)) {
                return s.item;
            }
        }
        if (!WireResetDialog()) {
            return kDialogYes;
        }
    }

    for (const WheelToggle& t : kToggles) {
        bool ours = t.wheel == &w;
        if (ours && (!WireToggleButton(wheel, t.offItem, t) || !WireToggleButton(wheel, t.onItem, t))) {
            return t.offItem;
        }
    }
    return nullptr;
}

void WireWheel(Wheel& w)
{
    void* wheel = Item(w.item);
    if (!wheel) {
        return; // not loaded yet, or the mod is disabled
    }

    const char* failed = WireWheelItems(w, wheel);
    if (failed) {
        game::api->Log("failed to wire %s (%s)", w.item, failed);
        w.gaveUp = true;
        return;
    }
    w.wired = true;
}

// A press away from our items closes the open wheel, except the middle button, which pans.
void UpdateWheels()
{
    // a hidden Button gets no hover end
    if (g_hovered && !dk2ml::gui::IsShown(game::api, g_hovered)) {
        g_hovered = nullptr;
    }

    // a release off the slice sends no cursor up
    if (g_heldSlice && *game::PointerState_m_buttonsDown == 0) {
        ReleaseTilt();
    }

    // the settings window, the keys and Esc change them too
    for (const WheelToggle& t : kToggles) {
        void* wheel = t.wheel->wired ? Item(t.wheel->item) : nullptr;
        if (wheel) {
            SyncToggle(wheel, t);
        }
    }

    if ((game::Deploying() || game::Editing()) && HudButton_DialogOpen()) {
        dk2ml::gui::Show(game::api, Item(kDialogItem), false);
    }

    if (!g_openWheel) {
        return;
    }
    bool gameBusy = Freecam_GameMenuOpen() || game::Deploying() || game::Editing();
    uint32_t pressed = *game::PointerState_m_buttonsJustDown & ~game::kMiddleButtonBit;
    bool pressedElsewhere = pressed != 0 && !g_hovered;
    if (gameBusy || pressedElsewhere) {
        CloseWheel();
    }
}

// --- the buttons ---

void ButtonClicked(void*, float, float, void* user)
{
    if (!game::Editing()) {
        ToggleWheel(*static_cast<const HudButton*>(user));
    }
}

bool WireButton(HudButton& b, void* button)
{
    const DK2ML_API* api = game::api;
    return button && dk2ml::gui::OnAction(api, button, game::EVENT_CLICK.Get(), ButtonClicked, &b) &&
           dk2ml::gui::OnAction(api, button, game::EVENT_CURSOR_HOVER.Get(), Hovered) &&
           dk2ml::gui::OnAction(api, button, game::EVENT_CURSOR_HOVER_END.Get(), HoverEnded);
}

// Returns the container once it's in its bar.
void* Attach(HudButton& b)
{
    const DK2ML_API* api = game::api;
    void* container = Item(b.containerItem);
    if (!container) {
        return nullptr; // not loaded yet, or the mod is disabled
    }

    void* bar = Item(b.barItem);
    if (!bar) {
        // a HUD mod changed the bar
        api->Log("no %s in the GUI, %s not added there", b.barItem, b.containerItem);
        b.gaveUp = true;
        return nullptr;
    }
    if (dk2ml::gui::Parent(api, container) == bar) {
        return container;
    }

    void* off = Item(b.offButton, container);
    void* on = Item(b.onButton, container);
    bool attached = dk2ml::gui::AddChild(api, bar, container) && WireButton(b, off) && WireButton(b, on);
    if (!attached) {
        api->Log("failed to attach %s (%s)", b.containerItem, b.barItem);
        b.gaveUp = true;
        return nullptr;
    }

    dk2ml::gui::Show(api, container);
    api->Log("attached %s (%s)", b.containerItem, b.barItem);
    return container;
}

void Sync(const HudButton& b, void* container)
{
    bool on = b.isOn();
    ShowIfChanged(Item(b.onButton, container), on);
    ShowIfChanged(Item(b.offButton, container), !on);
}

} // namespace

void HudButton_OnGuiLoaded()
{
    for (HudButton& b : g_buttons) {
        b.gaveUp = false;
    }

    // new items, no callbacks yet
    g_foundCount = 0;
    ReleaseTilt();
    for (Wheel* w : kWheels) {
        w->wired = false;
        w->gaveUp = false;
    }
    g_openWheel = nullptr;
    g_hovered = nullptr;
}

bool HudButton_DialogOpen()
{
    void* dialog = Item(kDialogItem);
    return dialog && dk2ml::gui::IsShown(game::api, dialog);
}

bool HudButton_PointerOnOurs()
{
    return g_hovered != nullptr;
}

void HudButton_Update()
{
    bool shown = g_settings.hudButton;
    for (HudButton& b : g_buttons) {
        if (b.gaveUp) {
            continue;
        }

        void* container = Attach(b);
        ShowIfChanged(container, shown);
        if (container && shown) {
            Sync(b, container);
        }
    }

    // the wheels sit inside a container, so one would stay open unseen
    if (!shown && g_openWheel) {
        CloseWheel();
    }

    for (Wheel* w : kWheels) {
        if (!w->wired && !w->gaveUp) {
            WireWheel(*w);
        }
    }
    UpdateWheels();
}
