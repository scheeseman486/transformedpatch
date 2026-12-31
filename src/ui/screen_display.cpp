// Display (docs/PLAN.md §6, mockup R2): the screen, split-screen, and anti-aliasing with upscaling.
// The game's own options go to settings.xml, the patch's to TransformedFix.ini.

#include "app/dlss_download.h"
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

// The ini keeps Auto while the choice is the best one here, so that a folder shared by Windows and Linux suits both.
// Returns where the next row goes.
float hdrOutput(Ctx& c, float x, float y, float w) {
    const AppState& st = c.st;
    PatchSettings& p = st.profile->patch;
    static const char* const kNames[] = {"HDR10", "scRGB"};
    const int best = bestHdrOutput(st.wine), used = hdrOutputUsed(p.hdrOutput, st.wine);
    const int now = optionRow(c, makeId("hdroutput"), {x, y, w, 60}, "HDR output", kNames, used - kHdr10) + kHdr10;
    if (now != used)
        p.hdrOutput = now == best ? kHdrAuto : now;
    rowNote(c, x, y + 60, "Set brightness in the game, under Display Options");
    y += 98;
    const char* warning = !st.protonHdr  ? "Valve's Proton can't show HDR. Use GE-Proton 11-1 or newer"
                          : now == best  ? nullptr
                          : now == kHdr10 ? "HDR10 can look washed out on Windows. Use scRGB"
                                          : "scRGB is untested on Linux. Use HDR10";
    if (warning) {
        warnBox(c, {x, y, w, 52}, warning);
        y += 62;
    }
    return y;
}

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
    if (const bool on = switchRow(c, makeId("hdr"), {x, y, w, 60}, "HDR", p.hdr); on != p.hdr) {
        p.hdr = on;
        p.hdrOutput = kHdrAuto;
    }
    if (p.hdr)
        y = hdrOutput(c, x, y + 70, w) - 70;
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
// patch doesn't include: it's downloaded from Nvidia, or the player puts their own in the upscalers folder.
void antialiasingSection(Ctx& c, float x, float y, float w) {
    AppState& st = c.st;
    GameSettings& s = st.profile->settings;
    PatchSettings& p = st.profile->patch;
    const UpscalerFiles& f = st.upscalers;
    // Any card in the computer: DXVK starts the game on a laptop's Nvidia chip even if its screen is on the other
    // one. Until they're known, DLSS isn't held back.
    const auto isRtx = [](const std::string& name) { return containsNoCase(name, "RTX"); };
    const bool rtx = !st.adaptersReady || (st.adapters.empty() && st.cards.empty()) || std::any_of(st.cards.begin(), st.cards.end(), isRtx) ||
                     std::any_of(st.adapters.begin(), st.adapters.end(), [&](const Adapter& a) { return isRtx(a.name); });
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
        const int i = actionRow2(c, {makeId("dlssget"), makeId("dlssfolder")}, {x, y, w, 60}, "Nvidia DLSS",
                                 {"Download and install", "Open folder"});
        if (i == 0)
            st.requestDlss = true;
        if (i == 1)
            st.requestOpenFolder = 3;
        rowNote(c, x, y + 60, std::to_string(kDlssMegabytes) + " MB from Nvidia. Or put your own nvngx_dlss.dll in upscalers\\");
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
    // Only where there's a choice. The library has the last word (upscaler/fsr.cpp), and the log says what runs.
    if (aa == kAaFsr && fsr && (p.fsrVersion == 4 || std::any_of(st.cards.begin(), st.cards.end(), [](const std::string& n) { return offersFsr4(n); }))) {
        static const char* const kVersions[] = {"3.1", "4"};
        p.fsrVersion = optionRow(c, makeId("fsrversion"), {x, y, w, 60}, "FSR version", kVersions, p.fsrVersion == 4, 14) ? 4 : 3;
        rowNote(c, x, y + 60, p.fsrVersion == 4 ? "Costs more, least on RX 9000. 3.1 is used if your driver lacks it" : "Recommended. Runs on every card");
        y += 98;
    }
    if (aa == kAaDlss && dlss) {
        // Measured on an RTX 3090 (docs/TEMPORAL.md).
        static const char* const kPresets[] = {"K", "L", "M", "J", "Auto"};
        static const int kValues[] = {11, 12, 13, 10, 0};
        static const char* const kNotes[] = {"Recommended. Light, a little soft on fast roads", "Sharper on fast roads, costs far more",
                                             "Close to L, a little lighter", "Older and light. Soft on fast roads",
                                             "Nvidia's choice, K for now"};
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

void drawDlssInstall(Ctx& c) {
    AppState& st = c.st;
    RacersView& r = st.dlss;
    const Painter& p = c.p;
    using S = RacersView::Stage;
    const char* title = r.stage == S::Done ? "DLSS INSTALLED" : r.stage == S::Failed ? "INSTALL FAILED"
                        : r.stage == S::Cancelling ? "CANCELLING" : "INSTALLING DLSS";
    const bool chosen = antialiasing(st.profile->settings.antialias, st.profile->patch) == kAaDlss;
    const std::string body = r.stage == S::Done     ? chosen ? "It's on." : "Choose DLSS under Anti-aliasing to use it."
                             : r.stage == S::Failed ? r.message + " Nothing was changed."
                             : r.stage == S::Cancelling ? "Removing what was downloaded." : "Downloading it from Nvidia's GitHub.";
    const bool running = r.stage == S::Running || r.stage == S::Cancelling;

    // Title, body, the progress bar, whose it is with the licence, the button.
    const float w = std::min(760.0f, c.v.contentW), innerW = w - 72, creditH = 44, bh = 52;
    const float bodyH = p.wrappedHeight(Font::Medium, 18, innerW, body, 26);
    const Rect panel = popoverPanel(c, w, 28 + 52 + 14 + bodyH + (running ? 36 + 14 + 8 : 0) + 24 + 1 + 20 + creditH + 32 + bh + 28);
    const float x = panel.x + 36, by = panel.b() - 28 - bh;
    float y = panel.y + 28;
    p.text(Font::Title, 44, x, y, col::Navy, title, 0, 52);
    y += 52 + 14;
    p.textWrapped(Font::Medium, 18, x, y, innerW, col::Ink2, body, 26);
    if (running)
        progressBar(c, x, y + bodyH + 36, innerW, r.progress, r.stage == S::Cancelling);

    y = by - 32 - creditH;
    p.fill({x, y - 21, innerW, 1}, col::Border);
    p.text(Font::Medium, 18, x, y, col::Ink2, "\xC2\xA9 NVIDIA Corporation. Its licence applies.", 0, creditH);
    const float lw = buttonWidth(c, "Licence", 16, false);
    if (button(c, makeId("dlsslicence"), {x + innerW - lw, y, lw, creditH}, "Licence", ButtonStyle::Outline))
        st.requestOpenPage = kDlssLicencePage;

    static const Btn kEast = Btn::East;
    const char* text = r.stage == S::Cancelling ? "Cancelling\xE2\x80\xA6" : running ? "Cancel" : "OK";
    const float bw = std::max(150.0f, buttonWidth(c, text, 16, true));
    const bool closed = button(c, makeId("dlssbutton"), {panel.r() - 36 - bw, by, bw, bh}, text,
                               running ? ButtonStyle::Light : ButtonStyle::Primary, 16, &kEast) || c.ui.input().back;
    if (closed && r.stage == S::Running)
        st.requestCancelImport = true;
    else if (closed && !running)
        r.stage = S::None;
    c.ui.setDefaultFocus(makeId("dlssbutton"));
    const Hint hints[] = {{Btn::Dpad, "Navigate"}, {Btn::South, "Select"}, {Btn::East, running ? "Cancel" : "Close"}};
    hintBar(c, hints);
}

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
