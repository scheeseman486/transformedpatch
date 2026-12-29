#pragma once
// XInput's four slots as this process sees them. Built into the launcher and the fix.

#include "core/pad_slots.h"

namespace tl {

// XInputGetState, its struct left out: any 16 bytes. The fix passes the game's own; null takes it from xinput1_3.dll, which
// the game uses.
using XInputGetStateFn = unsigned long(__stdcall*)(unsigned long, void*);
// Asking an empty slot can take a millisecond, so not every frame. `note` gets a line if something is off, else nothing.
XInputSlots readXInputSlots(XInputGetStateFn getState = nullptr, std::string* note = nullptr);

// Whether Steam's overlay is in this process. It stands between a program and its controllers, and can number XInput's
// slots its own way; the launcher and the game may differ in that.
bool steamOverlayHere();

} // namespace tl
