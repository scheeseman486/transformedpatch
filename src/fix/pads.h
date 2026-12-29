#pragma once
// Which controller each player holds, as the launcher would name it (core/pad_identity.h).
#include "core/pad_identity.h"

namespace pads {

enum class Input { None, Keyboard, Pad };
struct Player {
    Input input = Input::None;
    tl::PadFamily family = tl::PadFamily::Xbox;  // for a pad
};

// Once a frame, on the game's own thread. Looks at the players' devices, and logs each change. Has the game read each
// player's XInput pad from the slot it's in.
void update(void (*log)(const char*, ...));
// Player 0-3, as of the last update. The game itself moves the first player between pad and keyboard
// with whichever was used last.
Player player(int i);
// The player the menus follow: whoever pressed start first, else player 1.
Player lead();

} // namespace pads
