// Graphics (docs/PLAN.md §6, mockup "Graphics"): settings.xml's display and quality.

#include "ui/screens.h"
#include "ui/widgets.h"

#include <algorithm>
#include <cmath>
#include <cstdio>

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

} // namespace

void drawGraphics(Ctx& c) {
    AppState& st = c.st;
    Profile& prof = *st.profile;
    GameSettings& s = prof.settings;
    const GameSettings before = s;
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
    struct Toggle {
        const char* label;
        bool* value;
    } toggles[] = {{"Ambient occlusion", &s.ambientOcclusion}, {"Anti-aliasing", &s.antialias},
                   {"Motion blur", &s.motionBlur}, {"Screen splash", &s.screenSplash}};
    for (const Toggle& t : toggles) {
        if (t.value == &s.motionBlur && prof.patchActive() && prof.patch.hdr) {
            lockedRow(c, {x, y, w, 60}, t.label, "Off with HDR");
            y += 70;
            continue;
        }
        *t.value = switchRow(c, makeId(t.label), {x, y, w, 60}, t.label, *t.value);
        y += 70;
    }

    if (!(s == before)) {
        s.preset = matchPreset(s);
        prof.settingsDirty = true;
    }

    static const Hint kHints[] = {{Btn::Dpad, "Navigate"}, {Btn::South, "Change"},   {Btn::East, "Back"},
                                  {Btn::North, "Recommended"}, {Btn::LB, "Pages", true, Btn::RB}, {Btn::Menu, "Launch"}};
    hintBar(c, kHints);
}

} // namespace tl::ui
