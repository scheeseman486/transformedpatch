#pragma once
// A page of ours in the game's own menus: Display Options, in Options and in the pause menu. It is made of the game's rows, so
// it looks and works like Audio Options, and every change shows at once.
#include "hdr.h"

namespace display_page {

struct Settings {
    bool hdr = false, view = false; // view: brightness in colours
    hdr::Levels levels;
};

struct Host {
    bool (*offered)(); // whether HDR can be on here at all
    Settings (*now)();
    void (*apply)(const Settings&);                        // at once
    void (*keep)(const Settings&, const Settings& before); // for the next start
};

using Poke = bool (*)(DWORD at, const void* now, const void* expect, size_t n, const char* what);
// Once the game's code is in place. False if any of it isn't as expected; then the menus stay the game's.
bool install(const Host& host, Poke poke);

enum class Place { No, Above, Below };
Place choosingPeak(); // that row is selected: time for the test picture, on this side of the rows

} // namespace display_page
