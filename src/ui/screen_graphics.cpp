// Graphics (docs/PLAN.md §6, mockup "Graphics"): settings.xml's display and quality, and the
// patch's FSR and DLSS in place of the game's anti-aliasing.

#include "ui/screens.h"
#include "ui/widgets.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <span>
#include <string_view>

namespace tl::ui {

namespace {

// Low, Normal or High if every detail matches that preset, else Custom.
Preset matchPreset(const GameSettings& s) {
    for (Preset p : {Preset::Low, Preset::Normal, Preset::High}) {
        GameSettings t = s;
        applyPreset(t, p);
        t.preset = s.preset;
        if (t == s)
            return p;
    }
    return Preset::Custom;
}

const Adapter* findAdapter(const AppState& st, const Guid& id) {
    for (const Adapter& a : st.adapters)
        if (a.id == id)
            return &a;
    return st.adapters.empty() ? nullptr : &st.adapters.front();
}

bool containsNoCase(std::string_view s, std::string_view part) {
    const auto low = [](char ch) { return ch >= 'A' && ch <= 'Z' ? static_cast<char>(ch + 32) : ch; };
    return std::search(s.begin(), s.end(), part.begin(), part.end(), [&](char x, char y) { return low(x) == low(y); }) != s.end();
}

// Anti-aliasing: the game's own FXAA, or with the patch FSR or DLSS in its place (docs/TEMPORAL.md).
// DLSS needs an Nvidia RTX card, and Nvidia's file, which the patch doesn't include: the player
// puts their own in the upscalers folder. Returns the y below the rows.
float antialiasingRows(Ctx& c, float x, float y, float w) {
    AppState& st = c.st;
    Profile& prof = *st.profile;
    GameSettings& s = prof.settings;
    PatchSettings& p = prof.patch;
    const UpscalerFiles& f = st.upscalers;
    const bool patch = prof.patchActive();
    // Any card the game could use. Until they're known, DLSS isn't held back.
    const bool rtx = !st.adaptersReady || st.adapters.empty() ||
                     std::any_of(st.adapters.begin(), st.adapters.end(), [](const Adapter& a) { return containsNoCase(a.name, "RTX"); });
    const bool fsr = f.helper && f.fsr, dlss = f.helper && f.dlss && rtx;

    static const char* const kNames[] = {"Off", "FXAA", "FSR", "DLSS"};
    const int cur = antialiasing(s.antialias, p, patch);
    const int sel = optionRow(c, makeId("Anti-aliasing"), {x, y, w, 60}, "Anti-aliasing",
                              std::span<const char* const>(kNames, patch ? 4 : 2), cur, 14, (fsr ? 0u : 4u) | (dlss ? 0u : 8u));
    if (sel != cur) chooseAntialiasing(sel, s.antialias, p, patch);
    y += 70;
    const auto note = [&](std::string_view text) {
        c.p.text(Font::Medium, 15, x + 4, y - 2, col::Muted, text, 0, 20);
        y += 28;
    };
    if (!patch) {
        note("FSR and DLSS need the patch");
        return y;
    }
    if (!f.helper) {
        note("FSR and DLSS need TransformedUpscaler.exe in upscalers\\");
        return y;
    }
    if (!rtx) {
        note("DLSS needs an Nvidia RTX card");
    } else if (!f.dlss) {
        if (actionRow(c, makeId("dlssfolder"), {x, y, w, 60}, "Nvidia DLSS", "Open folder"))
            st.requestOpenFolder = 3;
        y += 70;
        note("Not included with the patch. Put Nvidia's nvngx_dlss.dll in upscalers\\");
    }
    if (!f.fsr)
        note("FSR's files are missing from upscalers\\");
    if (p.upscaler == 2 && dlss) {
        // Measured at 1920 x 1080 on an RTX 3090: L +4.4 ms, K +1.1 (docs/TEMPORAL.md).
        static const char* const kPresets[] = {"L", "M", "K", "J", "Auto"};
        static const int kValues[] = {12, 13, 11, 10, 0};
        static const char* const kNotes[] = {"Recommended. Keeps fast roads sharp, costs the most", "Close to L, a little lighter",
                                             "Light, but blurs road rushing at the camera",
                                             "Older and light. Blurs road rushing at the camera",
                                             "Nvidia's choice, K for now: blurs road rushing at the camera"};
        const int at = static_cast<int>(std::find(kValues, kValues + 5, p.dlssPreset) - kValues);
        const int was = at < 5 ? at : 0;
        const int now = optionRow(c, makeId("dlsspreset"), {x, y, w, 60}, "DLSS preset", kPresets, was, 14);
        if (now != was)
            p.dlssPreset = kValues[now];
        y += 70;
        note(kNotes[now]);
    }
    return y;
}

} // namespace

void drawGraphics(Ctx& c) {
    AppState& st = c.st;
    Profile& prof = *st.profile;
    GameSettings& s = prof.settings;
    const GameSettings before = s;
    const PatchSettings patchBefore = prof.patch;
    const Viewport& v = c.v;

    if (pageHeader(c, "GRAPHICS", true) || c.ui.input().back)
        st.page = Page::Main;

    const float top = metric::TopPad + 72 + 44;
    const float colL = std::round((v.contentW - 40) * 0.4634f);

    // Display.
    float x = v.left, y = top;
    sectionHead(c, x, y, "DISPLAY");
    y += 24 + 6 + 10;
    const Adapter* adapter = findAdapter(st, s.adapter);
    {
        std::string name = !st.adaptersReady ? std::string("Detecting\xE2\x80\xA6") : adapter ? adapter->name : "Default";
        const int d = stepperRow(c, makeId("adapter"), {x, y, colL, 60}, "Adapter", name, 230);
        if (d && st.adapters.size() > 1 && adapter) {
            const int i = static_cast<int>(adapter - st.adapters.data());
            const int j = std::clamp(i + d, 0, static_cast<int>(st.adapters.size()) - 1);
            if (j != i) {
                adapter = &st.adapters[static_cast<std::size_t>(j)];
                s.adapter = adapter->id;
                const DisplayMode m = pickResolution({s.width, s.height}, adapter->modes);
                s.width = m.width;
                s.height = m.height;
            }
        }
        c.ui.setDefaultFocus(makeId("adapter"));
    }
    y += 70;
    {
        std::vector<DisplayMode> modes;
        if (adapter)
            modes = adapter->modes;
        if (modes.empty() && st.desktop.width > 0)
            modes.push_back(st.desktop);
        const DisplayMode cur{s.width, s.height};
        if (std::find(modes.begin(), modes.end(), cur) == modes.end()) {
            modes.push_back(cur);
            std::sort(modes.begin(), modes.end(), [](DisplayMode a, DisplayMode b) {
                return a.width != b.width ? a.width < b.width : a.height < b.height;
            });
        }
        const int i = static_cast<int>(std::find(modes.begin(), modes.end(), cur) - modes.begin());
        char buf[32];
        std::snprintf(buf, sizeof buf, "%d \xC3\x97 %d", s.width, s.height);
        const int d = stepperRow(c, makeId("resolution"), {x, y, colL, 60}, "Resolution", buf, 230);
        const int j = std::clamp(i + d, 0, static_cast<int>(modes.size()) - 1);
        s.width = modes[static_cast<std::size_t>(j)].width;
        s.height = modes[static_cast<std::size_t>(j)].height;
    }
    y += 70;
    lockedRow(c, {x, y, colL, 60}, "Refresh rate",
              prof.patchActive() && prof.patch.frameRate != 60 ? "Set by patch" : "60 Hz");
    y += 70;
    {
        static const char* const kModes[] = {"Fullscreen", "Windowed"};
        s.fullscreen = optionRow(c, makeId("displaymode"), {x, y, colL, 60}, "Display mode", kModes, s.fullscreen ? 0 : 1) == 0;
    }
    y += 70;
    s.vsync = switchRow(c, makeId("vsync"), {x, y, colL, 60}, "V-Sync", s.vsync);
    y += 60 + 24;
    {
        static const Btn kNorth = Btn::North;
        const char* label = "Restore recommended";
        const Rect r{x, y, buttonWidth(c, label, 16, true, 20, 20), 52};
        if (button(c, makeId("restore"), r, label, ButtonStyle::Outline, 16, &kNorth) || c.ui.input().north)
            s = recommendedFor(prof, st.desktop, st.adapters);
    }

    // Quality.
    x = v.left + colL + 40;
    const float w = v.right - x;
    y = top;
    sectionHead(c, x, y, "QUALITY");
    y += 24 + 6 + 10;
    {
        static const char* const kPresets[] = {"Low", "Normal", "High", "Custom"};
        const int p = optionRow(c, makeId("preset"), {x, y, w, 60}, "Preset", kPresets, static_cast<int>(s.preset), 14);
        if (p != static_cast<int>(s.preset) && p != static_cast<int>(Preset::Custom))
            applyPreset(s, static_cast<Preset>(p));
    }
    y += 70;
    static const char* const kLevels[] = {"Low", "Medium", "High"};
    struct Level {
        const char* label;
        int* value;
    } levels[] = {{"Textures", &s.textureLevel}, {"Models", &s.modelLevel}, {"Shadows", &s.shadowLevel}, {"Water", &s.waterLevel}};
    for (const Level& l : levels) {
        *l.value = optionRow(c, makeId(l.label), {x, y, w, 60}, l.label, kLevels, std::clamp(*l.value, 0, 2), 14);
        y += 70;
    }
    s.ambientOcclusion = switchRow(c, makeId("Ambient occlusion"), {x, y, w, 60}, "Ambient occlusion", s.ambientOcclusion);
    y += 70;
    y = antialiasingRows(c, x, y, w);
    {
        // The patch never draws the game's motion blur with these (docs/RENDERING.md §4).
        const PatchSettings& p = prof.patch;
        if (prof.patchActive() && (p.hdr || p.upscaler))
            lockedRow(c, {x, y, w, 60}, "Motion blur",
                      p.hdr ? "Off with HDR" : p.upscaler == 1 ? "Off with FSR" : p.upscaler == 2 ? "Off with DLSS" : "Off");
        else
            s.motionBlur = switchRow(c, makeId("Motion blur"), {x, y, w, 60}, "Motion blur", s.motionBlur);
    }
    y += 70;
    s.screenSplash = switchRow(c, makeId("Screen splash"), {x, y, w, 60}, "Screen splash", s.screenSplash);

    if (!(s == before)) {
        s.preset = matchPreset(s);
        prof.settingsDirty = true;
    }
    if (!(prof.patch == patchBefore))
        prof.patchDirty = true;

    static const Hint kHints[] = {{Btn::Dpad, "Navigate"}, {Btn::South, "Change"},   {Btn::East, "Back"},
                                  {Btn::North, "Recommended"}, {Btn::LB, "Pages", true, Btn::RB}, {Btn::Menu, "Launch"}};
    hintBar(c, kHints);
}

} // namespace tl::ui
