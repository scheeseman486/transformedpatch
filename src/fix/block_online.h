#pragma once

// Online play is off while anything of Transformed Patch changes the game: playing others with
// changed code or timing risks a VAC ban. Used by the fix (TransformedFix.asi) and by the racers'
// grid plugin (gridext.asi), which loads even while the patch is switched off. Only the fix lifts
// it, and only for play among its own users, away from VAC (online_play.cpp).
//
// Creating and joining a lobby report "failed" (state 4) at once, which the game shows as a normal
// connection error. Both plugins may get here at about the same time, so each byte may already be
// the other's; anything else means an unknown game, and then nothing is changed.

#include <windows.h>
#include <string.h>

namespace online {

struct Site {
    DWORD at;
    unsigned n;
    BYTE was[16], now[16];
};

inline constexpr Site kSites[] = {
    {0x46fd30, 16,  // create a lobby
     {0x55, 0x8b, 0xec, 0x83, 0xe4, 0xf8, 0x51, 0x53, 0x56, 0x8b, 0x75, 0x08, 0x8b, 0x4e, 0x40, 0x0b},
     {0x8b, 0x4c, 0x24, 0x04, 0x89, 0x41, 0x04, 0xc7, 0x01, 4, 0, 0, 0, 0xc2, 0x04, 0x00}},
    {0x46fde0, 9,  // join one
     {0x55, 0x8b, 0xec, 0x83, 0x3f, 0x03, 0x53, 0x56, 0x75},
     {0xc7, 0x07, 4, 0, 0, 0, 0xc2, 0x08, 0x00}},
};

// Blocks online play. False, with nothing changed, if the code there isn't the game's or ours.
inline bool block() {
    for (const Site& s : kSites) {
        const BYTE* p = reinterpret_cast<const BYTE*>(s.at);
        for (unsigned i = 0; i < s.n; i++)
            if (p[i] != s.was[i] && p[i] != s.now[i])
                return false;
    }
    for (const Site& s : kSites) {
        void* p = reinterpret_cast<void*>(s.at);
        DWORD old;
        VirtualProtect(p, s.n, PAGE_EXECUTE_READWRITE, &old);
        memcpy(p, s.now, s.n);
        VirtualProtect(p, s.n, old, &old);
        FlushInstructionCache(GetCurrentProcess(), p, s.n);
    }
    return true;
}

}  // namespace online
