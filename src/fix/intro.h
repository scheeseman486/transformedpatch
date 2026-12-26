#pragma once
// The start of the game: the logos, the licence screen while the menus load, the opening movie, then the title screen. The game
// takes no button during the logos, holds the licence screen for 5 s however fast it loads, and takes one in the movie only after 5 s.
#include <windows.h>

namespace intro {

enum class Skip {
    Off,   // as the game has it
    Allow, // the game's own buttons for skipping the movie (Accept, Start or a click) work at once, on all of it
    Auto,  // none of it, nor the title screen: straight to the main menu, for Player 1
};

struct Hooks {
    bool (*poke)(DWORD at, const void* now, const void* expect, size_t n, const char* what);
    bool (*hookCall)(DWORD at, DWORD from, const void* to, const char* what);
    bool (*redirect)(DWORD at, WORD opcode, DWORD from, const void* to, const char* what);
};
// Once the game's code is in place. `trace`: log each step with its time, also when nothing is skipped.
bool install(Skip skip, const Hooks& hooks, void (*log)(const char*, ...), bool trace);

} // namespace intro
