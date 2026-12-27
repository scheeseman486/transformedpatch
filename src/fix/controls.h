#pragma once
// The game's controls through Steam Input (docs/INPUT.md): what the player has on each action reaches the game as the Xbox
// pad it reads anyway, so everything after that stays the game's own. And the motion sensors: flicks for stunts, and the tilt
// steering that the game has for tablets.
#include "platform/steam_input.h"

#include <windows.h>

namespace controls {

struct Hooks {
    bool (*poke)(DWORD at, const void* now, const void* expect, size_t n, const char* what);
    bool (*hookCall)(DWORD at, DWORD from, const void* to, const char* what);
};
enum class Gyro { Off, Stunts, Steering }; // as in the settings
// Once the game's code is in place. `folder`: where Steam's files go.
bool install(const Hooks& hooks, Gyro gyro, const wchar_t* folder, void (*log)(const char*, ...), bool trace);
// Once a frame, after pads::update.
void update();

// The controller in an XInput slot if it's on a layout of ours, or null.
const tl::steam::Controller* controllerIn(int slot);
const tl::steam::Client& steam();
// The controls that count now.
tl::steam::Set set();

} // namespace controls
