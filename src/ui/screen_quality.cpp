// Quality (docs/PLAN.md §6, mockup R3): the game's detail options and the patch's, where a pair of
// them makes one row (core/quality.h).

#include "core/quality.h"
#include "ui/screens.h"
#include "ui/widgets.h"

#include <algorithm>

namespace tl::ui {

void drawQuality(Ctx& c) {
    AppState& st = c.st;
    Profile& prof = *st.profile;
    GameSettings& s = prof.settings;
    PatchSettings& p = prof.patch;
    const GameSettings before = s;
    const PatchSettings patchBefore = p;
    const Viewport& v = c.v;

    if (pageHeader(c, "QUALITY", true) || c.ui.input().back)
        st.page = Page::Main;

    const float top = metric::TopPad + 72 + 44, colL = leftColumn(v);
    static const char* const kLevels[] = {"Low", "Medium", "High"};
    float x = v.left, y = top;
    sectionHead(c, x, y, "QUALITY");
    {
        static const Btn kNorth = Btn::North;
        const char* label = "Restore recommended";
        const float w = buttonWidth(c, label, 16, true, 14, 14);
        if (button(c, makeId("restore"), {x + colL - w, y - 13, w, 45}, label, ButtonStyle::Outline, 16, &kNorth) || c.ui.input().north)
            restoreQuality(s, p);
    }
    y += 24 + 6 + 10;
    {
        static const char* const kPresets[] = {"Low", "Normal", "High", "Custom"};
        const int cur = static_cast<int>(qualityPreset(s, p));
        const int now = optionRow(c, makeId("preset"), {x, y, colL, 60}, "Preset", kPresets, cur, 14);
        if (now != cur && now != static_cast<int>(Preset::Custom))
            applyQualityPreset(static_cast<Preset>(now), s, p);
        c.ui.setDefaultFocus(makeId("preset"));
    }
    y += 70;
    s.textureLevel = optionRow(c, makeId("Textures"), {x, y, colL, 60}, "Textures", kLevels, std::clamp(s.textureLevel, 0, 2), 14);
    y += 70;
    {
        static const char* const kModels[] = {"Low", "Medium", "High", "Full"};
        const int cur = modelChoice(s, p);
        const int now = optionRow(c, makeId("Models"), {x, y, colL, 60}, "Models", kModels, cur, 14);
        if (now != cur)
            chooseModels(now, s, p);
    }
    y += 70;
    s.waterLevel = optionRow(c, makeId("Water"), {x, y, colL, 60}, "Water", kLevels, std::clamp(s.waterLevel, 0, 2), 14);
    y += 70;
    {
        static const char* const kNames[] = {"Game", "2\xC3\x97", "4\xC3\x97", "8\xC3\x97", "16\xC3\x97"};
        static const int kValues[] = {0, 2, 4, 8, 16};
        valueRow(c, makeId("aniso"), {x, y, colL, 60}, "Anisotropic filtering", kNames, kValues, p.anisotropic);
    }
    y += 70 + 14;

    sectionHead(c, x, y, "EFFECTS");
    y += 24 + 6 + 10;
    if (motionBlurDrawn(p))
        s.motionBlur = switchRow(c, makeId("Motion blur"), {x, y, colL, 60}, "Motion blur", s.motionBlur);
    else
        lockedRow(c, {x, y, colL, 60}, "Motion blur",
                  p.hdr ? "Off with HDR" : p.upscaler == 1 ? "Off with FSR" : p.upscaler == 2 ? "Off with DLSS" : "Off");
    y += 70;
    s.screenSplash = switchRow(c, makeId("Screen splash"), {x, y, colL, 60}, "Screen splash", s.screenSplash);
    y += 70;
    // The patch's own, and nothing to do with the game's motion blur: it stays with HDR, FSR and DLSS.
    p.wheelBlur = switchRow(c, makeId("Wheel blur"), {x, y, colL, 60}, "Wheel blur", p.wheelBlur);

    x = v.left + colL + 40;
    y = top;
    const float w = v.right - x;
    sectionHead(c, x, y, "SHADOWS AND LIGHTING");
    y += 24 + 6 + 10;
    {
        static const char* const kShadows[] = {"Low", "Medium", "High", "Smooth"};
        const int cur = shadowChoice(s, p);
        const int now = optionRow(c, makeId("Shadows"), {x, y, w, 60}, "Shadows", kShadows, cur, 14);
        if (now != cur)
            chooseShadows(now, s, p);
    }
    y += 70;
    {
        static const char* const kNames[] = {"1024", "2048", "4096"};
        static const int kValues[] = {1024, 2048, 4096};
        valueRow(c, makeId("shadowsize"), {x, y, w, 60}, "Shadow resolution", kNames, kValues, p.shadowMapSize);
    }
    y += 70;
    {
        static const char* const kNames[] = {"Game", "400", "600", "1000", "2000"};
        static const int kValues[] = {0, 400, 600, 1000, 2000};
        valueRow(c, makeId("shadowdistance"), {x, y, w, 60}, "Shadow distance", kNames, kValues, p.shadowDistance);
    }
    y += 70;
    {
        static const char* const kOcclusion[] = {"Off", "On", "Smooth"};
        const int cur = occlusionChoice(s, p);
        const int now = optionRow(c, makeId("Ambient occlusion"), {x, y, w, 60}, "Ambient occlusion", kOcclusion, cur, 14);
        if (now != cur)
            chooseOcclusion(now, s, p);
    }

    if (!(p == patchBefore))
        prof.patchDirty = true;
    if (!(s == before) || !(p == patchBefore)) {
        s.preset = qualityPreset(s, p);
        prof.settingsDirty = true;
    }

    static const Hint kHints[] = {{Btn::Dpad, "Navigate"}, {Btn::South, "Change"}, {Btn::East, "Back"},
                                  {Btn::North, "Recommended"}, {Btn::LB, "Pages", true, Btn::RB}, {Btn::Menu, "Launch"}};
    hintBar(c, kHints);
}

} // namespace tl::ui
