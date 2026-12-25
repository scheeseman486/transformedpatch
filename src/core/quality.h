#pragma once
// The launcher's Quality page: the game's detail options (settings.xml) and the patch's, where a
// pair of them makes one row (docs/PLAN.md §6, Quality).

#include "core/game_settings.h"
#include "core/patch_settings.h"

namespace tl {

// Models: Low, Medium, High (the game's levels), Full (3): High, with the patch's full-detail models.
int modelChoice(const GameSettings& s, const PatchSettings& p);
void chooseModels(int choice, GameSettings& s, PatchSettings& p);
// Shadows: Low, Medium, High, Smooth (3): High, with the patch's smooth edges.
int shadowChoice(const GameSettings& s, const PatchSettings& p);
void chooseShadows(int choice, GameSettings& s, PatchSettings& p);
// Ambient occlusion: Off, On, Smooth (2): on, without grain.
int occlusionChoice(const GameSettings& s, const PatchSettings& p);
void chooseOcclusion(int choice, GameSettings& s, PatchSettings& p);

// The patch never draws the game's motion blur with HDR, FSR or DLSS (docs/RENDERING.md §4).
bool motionBlurDrawn(const PatchSettings& p);

// Low, Normal or High if the rows above, Textures, Water, Motion blur (where it's drawn) and Screen
// splash all match that preset, else Custom.
Preset qualityPreset(const GameSettings& s, const PatchSettings& p);
void applyQualityPreset(Preset preset, GameSettings& s, PatchSettings& p);
// Everything on the page as recommended: High, and the patch's own defaults.
void restoreQuality(GameSettings& s, PatchSettings& p);

} // namespace tl
