#include "core/quality.h"

#include <algorithm>

namespace tl {

namespace {

int level(int v) { return std::clamp(v, 0, 2); }

} // namespace

// The game's own distances are 1; anything else, set by hand too, is the patch's.
int modelChoice(const GameSettings& s, const PatchSettings& p) {
    return level(s.modelLevel) == 2 && p.detailDistance != 1 ? 3 : level(s.modelLevel);
}

void chooseModels(int choice, GameSettings& s, PatchSettings& p) {
    s.modelLevel = level(choice);
    if (choice < 3)
        p.detailDistance = 1;
    else if (p.detailDistance == 1)
        p.detailDistance = 0;
}

int shadowChoice(const GameSettings& s, const PatchSettings& p) {
    return level(s.shadowLevel) == 2 && p.smoothShadows ? 3 : level(s.shadowLevel);
}

void chooseShadows(int choice, GameSettings& s, PatchSettings& p) {
    s.shadowLevel = level(choice);
    p.smoothShadows = choice == 3;
}

int occlusionChoice(const GameSettings& s, const PatchSettings& p) {
    return !s.ambientOcclusion ? 0 : p.smoothOcclusion ? 2 : 1;
}

void chooseOcclusion(int choice, GameSettings& s, PatchSettings& p) {
    s.ambientOcclusion = choice > 0;
    p.smoothOcclusion = choice == 2;
}

bool motionBlurDrawn(const PatchSettings& p) { return !p.hdr && !p.upscaler; }

namespace {

struct Choices {
    int textures, models, shadows, water, occlusion;
    bool blur, splash;
    friend bool operator==(const Choices&, const Choices&) = default;
};

constexpr Choices kPresets[] = {
    {0, 0, 0, 0, 0, false, false},
    {1, 1, 1, 1, 1, true, true},
    {2, 3, 3, 2, 2, true, true},
};

} // namespace

Preset qualityPreset(const GameSettings& s, const PatchSettings& p) {
    for (int i = 0; i < 3; ++i) {
        const Choices now{level(s.textureLevel), modelChoice(s, p),      shadowChoice(s, p),
                          level(s.waterLevel),   occlusionChoice(s, p),
                          motionBlurDrawn(p) ? s.motionBlur : kPresets[i].blur, s.screenSplash};
        if (now == kPresets[i])
            return static_cast<Preset>(i);
    }
    return Preset::Custom;
}

void applyQualityPreset(Preset preset, GameSettings& s, PatchSettings& p) {
    s.preset = preset;
    if (preset == Preset::Custom)
        return;
    const Choices& c = kPresets[static_cast<int>(preset)];
    s.textureLevel = c.textures;
    s.waterLevel = c.water;
    chooseModels(c.models, s, p);
    chooseShadows(c.shadows, s, p);
    chooseOcclusion(c.occlusion, s, p);
    s.motionBlur = c.blur;
    s.screenSplash = c.splash;
}

void restoreQuality(GameSettings& s, PatchSettings& p) {
    applyQualityPreset(Preset::High, s, p);
    const PatchSettings d;
    p.anisotropic = d.anisotropic;
    p.shadowMapSize = d.shadowMapSize;
    p.shadowDistance = d.shadowDistance;
    p.detailDistance = d.detailDistance;
    p.wheelBlur = d.wheelBlur;
}

} // namespace tl
