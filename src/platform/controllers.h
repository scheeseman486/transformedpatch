#pragma once
// The game controllers as the game will see them (docs/PLAN.md §5, point 2): DirectInput
// enumeration and the game's own XInput test, in this process's environment.

#include "core/binder.h"
#include "core/pad_slots.h"
#include "core/players.h"

#include <string>
#include <vector>

namespace tl {

struct ControllerScan {
    std::vector<PadDevice> pads;  // DirectInput game controllers, in enumeration order
    XInputSlots slots;            // as this process sees them; the game may differ (platform/xinput_slots.h)
    bool directInputOk = false;
    // The XInput test could run, or wasn't needed (no pad has an IG_ path): then it's
    // assumed to work, which is the usual case on Windows and under Proton.
    bool wmiOk = true;
    bool wmiAsked = false;
    std::vector<SteamVirtualPad> steamSlots;  // from SteamVirtualGamepadInfo, if Steam set it
};

// Blocking: DirectInput and WMI take tens of milliseconds. Run it off the UI thread; it
// initialises COM on the calling thread for its own use.
ControllerScan scanControllers();

// gamecontrollerdb.txt beside the exe if there is one, then the built-in copy.
const std::string& controllerDatabase(const std::wstring& exeDir);

} // namespace tl
