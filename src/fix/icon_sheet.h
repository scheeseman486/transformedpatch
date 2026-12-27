#pragma once
// The game's sheets of button icons, and repainting one for another controller. Plain memory work, no Direct3D.
#include <stdint.h>
#include <vector>

namespace icons {

enum class Set { Game, PlayStation4, PlayStation5, Nintendo, NintendoSteam, // the last two as in tl::PadFamily
                 SteamRace, SteamMenu };                                     // Steam's own pictures, for either set of controls

// What an icon stands for: a part of an Xbox pad. The first four in its order. LAll is the left stick with every arrow,
// LPlain the stick alone, LPress a click of it.
enum Role { kA, kB, kX, kY, kL, kR, kZL, kZR, kPlus, kMinus, kLAll, kLUp, kLDown, kLLeft, kLRight, kRAll, kLPlain, kRPlain, kLPress, kRoles };

bool isSheetSize(int w, int h);
// The sheet these DXT3 blocks are, or -1. Matched by the icons' own blocks, so changes elsewhere don't matter.
int recognise(const uint8_t* blocks, int pitch, int w, int h);
// Keeps the game's leftover Wii U icons, if these blocks hold any. The Nintendo sets are drawn from them.
void learn(const uint8_t* blocks, int pitch, int w, int h);
int learned(); // how many so far
// Steam's picture for an icon, in one of the Steam sets: BGRA, w by h. Null takes it away.
void give(Set set, Role role, int w, int h, const uint8_t* bgra);
// The set for whatever Steam has no picture for.
void otherwise(Set set, Set instead);
// Redraws the sheet's Xbox icons in place. Everything else keeps its exact blocks. False if some Nintendo
// icons weren't known yet, and so were left.
bool repaint(int sheet, Set set, uint8_t* blocks, int pitch);

} // namespace icons
