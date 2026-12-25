// Display (docs/PLAN.md §6, mockup R2): the screen, split-screen, and anti-aliasing with upscaling.
// The game's own options go to settings.xml, the patch's to TransformedFix.ini.

#include "core/quality.h"
#include "ui/screens.h"
#include "ui/widgets.h"

#include <algorithm>
#include <cstdio>
#include <span>
#include <string_view>

namespace tl::ui {

namespace {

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

std::string rateName(int fps) { return fps ? std::to_string(fps) + " FPS" : "Unlimited"; }

std::string sizeName(int w, int h) { return std::to_string(w) + " \xC3\x97 " + std::to_string(h); }

void screenSection(Ctx& c, float x, float y, float w) {
    AppState& st = c.st;
    GameSettings& s = st.profile->settings;
    PatchSettings& p = st.profile->patch;
    sectionHead(c, x, y, "DISPLAY");
    y += 24 + 6 + 10;
    const Adapter* adapter = findAdapter(st, s.adapter);
    {
        std::string name = !st.adaptersReady ? std::string("Detecting\xE2\x80\xA6") : adapter ? adapter->name : "Default";
        const int d = stepperRow(c, makeId("adapter"), {x, y, w, 60}, "Adapter", name, 230);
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
        const int d = stepperRow(c, makeId("resolution"), {x, y, w, 60}, "Resolution", sizeName(s.width, s.height), 230);
        const int j = std::clamp(i + d, 0, static_cast<int>(modes.size()) - 1);
        s.width = modes[static_cast<std::size_t>(j)].width;
        s.height = modes[static_cast<std::size_t>(j)].height;
        c.ui.setDefaultFocus(makeId("resolution"));
    }
    y += 70;
    {
        static const char* const kModes[] = {"Fullscreen", "Windowed"};
        s.fullscreen = optionRow(c, makeId("displaymode"), {x, y, w, 60}, "Display mode", kModes, s.fullscreen ? 0 : 1) == 0;
    }
    y += 70;
    {
        std::vector<int> rates = {60, 75, 90, 120, 144, 165, 240, 0};
        auto it = std::find(rates.begin(), rates.end(), p.frameRate);
        if (it == rates.end())  // set by hand
            it = rates.insert(std::find_if(rates.begin(), rates.end(), [&](int r) { return r == 0 || r > p.frameRate; }),
                              p.frameRate);
        const int i = static_cast<int>(it - rates.begin());
        const int d = stepperRow(c, makeId("framerate"), {x, y, w, 60}, "Frame rate", rateName(p.frameRate), 150);
        p.frameRate = rates[static_cast<std::size_t>(std::clamp(i + d, 0, static_cast<int>(rates.size()) - 1))];
    }
    y += 70;
    s.vsync = switchRow(c, makeId("vsync"), {x, y, w, 60}, "V-Sync", s.vsync);
    y += 70;
    p.hdr = switchRow(c, makeId("hdr"), {x, y, w, 60}, "HDR", p.hdr);
    if (p.hdr) {
        rowNote(c, x, y + 60, "Set brightness in the game, under Display Options");
        y += 28;
    }
    y += 70 + 14;

    sectionHead(c, x, y, "SPLIT-SCREEN");
    y += 24 + 6 + 10;
    {
        static const char* const kNames[] = {"Top/bottom", "Side by side"};
        static const int kValues[] = {0, 1};
        valueRow(c, makeId("splitlayout"), {x, y, w, 60}, "2-player split", kNames, kValues, p.splitScreenLayout);
    }
    y += 70;
    p.splitScreenDetail = switchRow(c, makeId("splitdetail"), {x, y, w, 60}, "Full-detail split-screen", p.splitScreenDetail);
}

// Anti-aliasing: the game's own FXAA, or FSR or DLSS in its place (docs/TEMPORAL.md), which can also draw
// the scene at fewer pixels and enlarge it. DLSS needs an Nvidia RTX card, and Nvidia's file, which the
// patch doesn't include: the player puts their own in the upscalers folder.
void antialiasingSection(Ctx& c, float x, float y, float w) {
    AppState& st = c.st;
    GameSettings& s = st.profile->settings;
    PatchSettings& p = st.profile->patch;
    const UpscalerFiles& f = st.upscalers;
    // Any card the game could use. Until they're known, DLSS isn't held back.
    const bool rtx = !st.adaptersReady || st.adapters.empty() ||
                     std::any_of(st.adapters.begin(), st.adapters.end(), [](const Adapter& a) { return containsNoCase(a.name, "RTX"); });
    const bool fsr = f.helper && f.fsr, dlss = f.helper && f.dlss && rtx;

    sectionHead(c, x, y, "ANTI-ALIASING AND UPSCALING");
    y += 24 + 6 + 10;
    static const char* const kNames[] = {"Off", "FXAA", "FSR", "DLSS"};
    const int was = antialiasing(s.antialias, p);
    const int aa = optionRow(c, makeId("Anti-aliasing"), {x, y, w, 60}, "Anti-aliasing", kNames, was, 14,
                             (fsr ? 0u : 4u) | (dlss ? 0u : 8u));
    if (aa != was)
        chooseAntialiasing(aa, s.antialias, p);
    std::string note = !f.helper ? "FSR and DLSS need TransformedUpscaler.exe in upscalers\\"
                       : aa == kAaFsr && !f.fsr ? "FSR's files are missing from upscalers\\"
                       : aa == kAaDlss && !f.dlss ? "nvngx_dlss.dll is missing from upscalers\\"
                       : aa == kAaFsr  ? "AMD FSR. Works on any graphics card"
                       : aa == kAaDlss ? "Nvidia DLSS" + (f.dlssVersion.empty() ? "" : " \xC2\xB7 nvngx_dlss.dll " + f.dlssVersion + " found")
                       : aa == kAaFxaa ? "The game's own. Fast, a little soft"
                                       : "Sharp, with jagged edges";
    if (f.helper && !rtx)
        note += " \xC2\xB7 DLSS needs an Nvidia RTX card";
    else if (f.helper && !f.fsr && aa != kAaFsr)
        note += " \xC2\xB7 FSR's files are missing";
    rowNote(c, x, y + 60, note);
    y += 98;
    if (f.helper && rtx && !f.dlss) {
        if (actionRow(c, makeId("dlssfolder"), {x, y, w, 60}, "Nvidia DLSS", "Open folder"))
            st.requestOpenFolder = 3;
        rowNote(c, x, y + 60, "Not included with the patch. Put Nvidia's nvngx_dlss.dll in upscalers\\");
        y += 98;
    }

    const bool runs = (aa == kAaFsr && fsr) || (aa == kAaDlss && dlss);
    if (runs) {
        static const char* const kModes[] = {"Off", "Quality", "Balanced", "Performance"};
        p.upscaling = optionRow(c, makeId("upscaling"), {x, y, w, 60}, "Upscaling", kModes, p.upscaling, 14);
        const float share = upscalingShare(p);
        const std::string full = sizeName(s.width, s.height);
        rowNote(c, x, y + 60,
                share == 1 ? "Renders at " + full + (aa == kAaDlss ? " \xC2\xB7 DLAA" : " \xC2\xB7 native anti-aliasing")
                           : "Renders at " + sizeName(drawnSize(s.width, share), drawnSize(s.height, share)) + ", upscaled to " + full);
        y += 98;
    } else {
        lockedRow(c, {x, y, w, 60}, "Upscaling", "FSR or DLSS only");
        y += 70;
    }
    if (aa == kAaDlss && dlss) {
        // Measured on an RTX 3090 (docs/TEMPORAL.md).
        static const char* const kPresets[] = {"L", "M", "K", "J", "Auto"};
        static const int kValues[] = {12, 13, 11, 10, 0};
        static const char* const kNotes[] = {"Recommended. Keeps fast roads sharp, costs the most", "Close to L, a little lighter",
                                             "Light, but blurs road rushing at the camera",
                                             "Older and light. Blurs road rushing at the camera",
                                             "Nvidia's choice, K for now: blurs road rushing at the camera"};
        const int at = static_cast<int>(std::find(kValues, kValues + 5, p.dlssPreset) - kValues);
        const int cur = at < 5 ? at : 0;
        const int now = optionRow(c, makeId("dlsspreset"), {x, y, w, 60}, "DLSS preset", kPresets, cur, 14);
        if (now != cur)
            p.dlssPreset = kValues[now];
        rowNote(c, x, y + 60, kNotes[now]);
        y += 98;
    }
    // Without the files the game runs as with FSR and DLSS off, supersampling included.
    if (runs && upscalingShare(p) < 1) {
        lockedRow(c, {x, y, w, 60}, "Supersampling", "Off while upscaling");
    } else {
        static const char* const kScales[] = {"Off", "1.5\xC3\x97", "2\xC3\x97", "3\xC3\x97", "4\xC3\x97"};
        static const float kValues[] = {1, 1.5f, 2, 3, 4};
        valueRow(c, makeId("scale"), {x, y, w, 60}, "Supersampling", kScales, kValues, p.renderScale);
    }
}

} // namespace

void drawDisplay(Ctx& c) {
    AppState& st = c.st;
    Profile& prof = *st.profile;
    const GameSettings before = prof.settings;
    const PatchSettings patchBefore = prof.patch;
    const Viewport& v = c.v;

    if (pageHeader(c, "DISPLAY", true) || c.ui.input().back)
        st.page = Page::Main;

    const float top = metric::TopPad + 72 + 44, colL = leftColumn(v);
    screenSection(c, v.left, top, colL);
    const float x = v.left + colL + 40;
    antialiasingSection(c, x, top, v.right - x);

    if (!(prof.patch == patchBefore)) {
        prof.patchDirty = true;
        prof.settings.preset = qualityPreset(prof.settings, prof.patch);  // whether motion blur counts
    }
    if (!(prof.settings == before))
        prof.settingsDirty = true;

    static const Hint kHints[] = {{Btn::Dpad, "Navigate"}, {Btn::South, "Change"}, {Btn::East, "Back"},
                                  {Btn::LB, "Pages", true, Btn::RB}, {Btn::Menu, "Launch"}};
    hintBar(c, kHints);
}

} // namespace tl::ui
