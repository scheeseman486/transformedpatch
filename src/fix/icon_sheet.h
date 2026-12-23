#pragma once
// The game's sheets of button icons, and repainting one for another controller. Plain memory work, no Direct3D.
#include <stdint.h>
#include <vector>

namespace icons {

enum class Set { Game, PlayStation4, PlayStation5, Nintendo, NintendoSteam }; // the last two as in tl::PadFamily

bool isSheetSize(int w, int h);
// The sheet these DXT3 blocks are, or -1. Matched by the icons' own blocks, so changes elsewhere don't matter.
int recognise(const uint8_t* blocks, int pitch, int w, int h);
// Keeps the game's leftover Wii U icons, if these blocks hold any. The Nintendo sets are drawn from them.
void learn(const uint8_t* blocks, int pitch, int w, int h);
int learned(); // how many so far
// Redraws the sheet's Xbox icons in place. Everything else keeps its exact blocks. False if some Nintendo
// icons weren't known yet, and so were left.
bool repaint(int sheet, Set set, uint8_t* blocks, int pitch);

} // namespace icons
