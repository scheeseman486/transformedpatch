// Patch (docs/PLAN.md §6): Transformed Fix, installed from the exe, its switch and settings,
// and the extra racers.

#include "ui/screens.h"
#include "ui/widgets.h"

#include <SDL3/SDL_timer.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <vector>

namespace tl::ui {

namespace {

// An option row over a list of values. A value set by hand that isn't in the list shows as
// the nearest one, and is only replaced when the row is changed.
template <class T, std::size_t N>
void valueRow(Ctx& c, Id id, Rect r, const char* label, const char* const (&names)[N], const T (&values)[N], T& v) {
    int cur = 0;
    for (int i = 1; i < static_cast<int>(N); ++i)
        if (std::abs(values[i] - v) < std::abs(values[cur] - v))
            cur = i;
    const int sel = optionRow(c, id, r, label, names, cur, 14);
    if (sel != cur)
        v = values[sel];
}

std::string rateName(int fps) { return fps ? std::to_string(fps) + " FPS" : "Unlimited"; }

void warnBox(Ctx& c, Rect r, std::string_view text) {
    c.p.box(r, col::WarnFill, col::WarnEdge, 12, 1);
    c.p.icon(Icon::Warning, r.x + 16, r.cy() - 11, 22, col::WarnIcon, 2);
    c.p.text(Font::SemiBold, 16, r.x + 50, r.y, col::WarnText, text, 0, r.h);
}

// Transformed Fix: Install while it's missing. Remove is offered only while the patch is
// switched off, and asks for a second press within 4 s. Returns the y below the row and any
// error; `focusable` says whether the row can take the focus.
float fixRow(Ctx& c, float x, float y, float w, bool installed, bool& focusable) {
    AppState& st = c.st;
    FixView& f = st.fix;
    static constexpr const char* kLabel = "Transformed Fix";
    static Uint64 armedAt = 0;
    const Rect row{x, y, w, 60};
    focusable = false;
    if (f.busy) {
        lockedRow(c, row, kLabel, installed ? "Removing\xE2\x80\xA6" : "Installing\xE2\x80\xA6");
    } else if (!installed && f.blocked) {
        lockedRow(c, row, kLabel, "Another d3d9.dll is in the way");
    } else {
        focusable = true;
        const bool armed = installed && armedAt && SDL_GetTicks() - armedAt < 4000;
        const char* action = !installed ? "Install" : armed ? "Press again to remove" : "Remove";
        if (actionRow(c, makeId("fix"), row, kLabel, action)) {
            if (!installed) {
                st.requestFix = 1;
            } else if (armed) {
                st.requestFix = 0;
                armedAt = 0;
            } else {
                armedAt = SDL_GetTicks();
            }
        }
    }
    y += 70;
    if (!f.error.empty()) {
        warnBox(c, {x, y, w, 52}, f.error);
        y += 62;
    }
    return y;
}

// One set of extra racers: an action to get them, then a switch. Returns the y below. The
// character grid plugin they need is loaded by the patch's loader, on or off, and blocks online
// play while it's there, unless the patch allows it among its own players. `getFiles`: a second
// way to get them, with an action of its own, or null.
float racerRow(Ctx& c, float x, float y, float w, bool patchInstalled, RacersView& r, const char* id, const char* label,
               const char* action, const char* hint, bool& get, int& turn, bool* getFiles = nullptr) {
    const Rect row{x, y, w, 60};
    if (!r.known) {
        lockedRow(c, row, label, "Checking\xE2\x80\xA6");
    } else if (r.installed && (patchInstalled || r.enabled)) {
        const bool v = switchRow(c, makeId(id), row, label, r.enabled);
        if (v != r.enabled && !r.busy) {
            r.enabled = v;
            r.busy = true;
            r.error.clear();
            turn = v ? 1 : 0;
        }
    } else if (!patchInstalled) {
        lockedRow(c, row, label, "Needs the patch");
    } else {
        if (getFiles) {
            const int i = actionRow2(c, {makeId(id), makeId("mikufiles")}, row, label, {action, "Install from zip files"});
            get |= i == 0;
            *getFiles |= i == 1;
        } else if (actionRow(c, makeId(id), row, label, action)) {
            get = true;
        }
        c.p.text(Font::Medium, 15, x + 4, y + 60 + 8, col::Muted, hint, 0, 20);
        y += 28;
    }
    y += 70;
    if (!r.error.empty()) {
        warnBox(c, {x, y, w, 52}, r.error);
        y += 62;
    }
    return y;
}

void racersSection(Ctx& c, float x, float y, float w, bool patchInstalled) {
    AppState& st = c.st;
    sectionHead(c, x, y, "RACERS");
    y += 24 + 6 + 10;
    y = racerRow(c, x, y, w, patchInstalled, st.racers, "racers", "Avatar and Mii racers", "Import from disc",
                 "From your own copy of the Xbox 360 game (.iso)", st.requestImport, st.requestRacers);
    racerRow(c, x, y, w, patchInstalled, st.miku, "miku", "Hatsune Miku", "Download and install",
             "Mod by Aucratic and TheLightning, 251 MB from GameBanana", st.requestMiku, st.requestMikuSwitch,
             &st.requestMikuFiles);
}

} // namespace

namespace {

// Who made the mods, with their pages on GameBanana, and what the files are called there
// (kMikuModel and kMikuVoice in racers/miku.cpp).
constexpr struct {
    const char* id;
    const char* what;
    const char* who;
    const wchar_t* page;
    const char* fileId;
    const char* file;
} kMikuCredits[] = {
    {"mikumodel", "Model by ", "Aucratic", L"https://gamebanana.com/mods/533965", "mikumodelfile", "hatsune_miku_58f4f.zip"},
    {"mikuaudio", "Audio by ", "TheLightning", L"https://gamebanana.com/sounds/82550", "mikuaudiofile",
     "hatsune_miku_voice_replacement_mod_v11_1512f.rar"},
};
constexpr float kCreditButtonH = 44;

std::string fileName(const std::string& path) {
    const std::size_t slash = path.find_last_of("\\/");
    return slash == std::string::npos ? path : path.substr(slash + 1);
}

// UTF-8 text cut short with an ellipsis where it's wider than `w`.
std::string fitted(const Painter& p, Font f, float size, std::string text, float w) {
    if (p.textWidth(f, size, text) <= w)
        return text;
    static constexpr const char* kDots = "\xE2\x80\xA6";
    while (!text.empty() && p.textWidth(f, size, text + kDots) > w) {
        while (text.size() > 1 && (static_cast<unsigned char>(text.back()) & 0xC0) == 0x80)
            text.pop_back();
        text.pop_back();
    }
    return text + kDots;
}

} // namespace

void drawRacerImport(Ctx& c) {
    AppState& st = c.st;
    const bool miku = st.miku.popover();
    RacersView& r = miku ? st.miku : st.racers;
    const Painter& p = c.p;
    const Viewport& v = c.v;
    using S = RacersView::Stage;

    const char* title = "IMPORTING RACERS";
    std::string body = "Converting Avatar and Mii from your disc image.";
    std::string detail;  // a file name, on its own line
    if (r.stage == S::Found) {
        title = "DISC IMAGE FOUND";
        body = "Import Avatar and Mii from the disc image in the game folder?";
        detail = fileName(r.found);
    } else if (r.stage == S::Files) {
        title = "INSTALL HATSUNE MIKU";
        body = "Download both files from their GameBanana pages, then choose them here.";
    } else if (r.stage == S::Cancelling) {
        title = "CANCELLING";
        body = "Putting everything back.";
    } else if (miku && r.stage == S::Running) {
        title = "INSTALLING HATSUNE MIKU";
        body = r.downloading ? "Downloading the mod from GameBanana." : "Adding her to your game.";
    } else if (miku && r.stage == S::Done) {
        title = "HATSUNE MIKU INSTALLED";
        body = "She's now in the character select. The switch on this page turns her off and on.";
    } else if (miku && r.stage == S::Failed) {
        title = "INSTALL FAILED";
        body = r.message + " Nothing was changed.";
    } else if (r.stage == S::Done) {
        title = "RACERS IMPORTED";
        body = "Avatar and Mii are now in the character select. The switch on this page turns them off and on.";
    } else if (r.stage == S::Failed) {
        title = "IMPORT FAILED";
        body = r.message + " Nothing was changed.";
    }
    const bool running = r.stage == S::Running || r.stage == S::Cancelling;
    const bool files = r.stage == S::Files;
    // Asking for files, each credit has a second line with the file.
    const float creditH = files ? 54 : kCreditButtonH, creditGap = files ? 14 : 8;
    const float creditsH = 24 + 1 + 20 + 2 * creditH + creditGap;

    // Sized to its text: title, body, a file name or the progress bar, then the buttons.
    const float w = std::min(files ? 880.0f : 760.0f, v.contentW), innerW = w - 72;
    const float bodyH = p.wrappedHeight(Font::Medium, 18, innerW, body, 26);
    const float detailH = detail.empty() ? 0 : 10 + p.wrappedHeight(Font::SemiBold, 18, innerW, detail, 26);
    const float h = 28 + 52 + 14 + bodyH + detailH + (running ? 36 + 14 : 0) + (miku ? creditsH + (running ? 8 : 0) : 0) + 32 + 52 + 28;
    const float bottom = v.H - (c.ui.mode() == InputMode::Gamepad ? metric::HintBarH : 0);
    p.fill({0, 0, v.W, v.H}, Color(0x0B1F4D).alpha(0.45f));
    const Rect panel{std::round((v.W - w) / 2), std::round((bottom - h) / 2), w, h};
    p.box(panel, col::White, col::Border, 16, 1.5f);
    const float x = panel.x + 36;
    float y = panel.y + 28;
    p.text(Font::Title, 44, x, y, col::Navy, title, 0, 52);
    y += 52 + 14;
    p.textWrapped(Font::Medium, 18, x, y, innerW, col::Ink2, body, 26);
    y += bodyH;
    if (!detail.empty())
        p.textWrapped(Font::SemiBold, 18, x, y + 10, innerW, col::Navy, detail, 26);

    if (running) {
        y += 36;
        const float pct = std::clamp(r.progress, 0.0f, 1.0f);
        char label[8];
        std::snprintf(label, sizeof label, "%d%%", static_cast<int>(pct * 100));
        const float lw = 64;
        const Rect track{x, y, innerW - lw - 12, 14};
        p.box(track, col::Row, col::RowEdge, 7, 1);
        if (pct > 0)
            p.fill({track.x, track.y, std::max(14.0f, track.w * pct), track.h},
                   r.stage == S::Cancelling ? col::SwitchOff : col::Blue, 7);
        p.textIn({track.r() + 12, track.y - 10, lw, 34}, Font::SemiBold, 18, col::Navy, label, 1.0f);
    }

    static const Btn kEast = Btn::East, kSouth = Btn::South;
    const float bh = 52, by = panel.b() - 28 - bh;
    if (miku) {
        y = by - 32 - 2 * creditH - creditGap;
        p.fill({x, y - 21, innerW, 1}, col::Border);
        for (int i = 0; i < 2; ++i) {
            const auto& k = kMikuCredits[i];
            const float lineH = files ? 28 : creditH;
            const float tw = p.textWidth(Font::Medium, 18, k.what);
            p.text(Font::Medium, 18, x, y, col::Ink2, k.what, 0, lineH);
            p.text(Font::SemiBold, 18, x + tw, y, col::Navy, k.who, 0, lineH);
            const float ry = y + (creditH - kCreditButtonH) / 2;
            const float fw = files ? buttonWidth(c, "Choose file", 16, false) + 12 : 0;
            const float pw = buttonWidth(c, "GameBanana page", 16, false);
            const float px = x + innerW - fw - pw;
            if (button(c, makeId(k.id), {px, ry, pw, kCreditButtonH}, "GameBanana page", ButtonStyle::Outline))
                st.requestOpenPage = k.page;
            if (files) {
                if (button(c, makeId(k.fileId), {px + pw + 12, ry, fw - 12, kCreditButtonH}, "Choose file", ButtonStyle::Outline))
                    st.requestMikuFile = i;
                // The chosen file, or the one to look for.
                const float fy = y + lineH, room = px - 16 - x;
                if (r.files[i].empty()) {
                    p.text(Font::Medium, 15, x, fy, col::Muted, fitted(p, Font::Medium, 15, std::string("Look for ") + k.file, room), 0, 24);
                } else {
                    p.icon(Icon::Check, x, fy + 3, 18, col::Green, 2.6f);
                    p.text(Font::SemiBold, 15, x + 24, fy, col::Navy, fitted(p, Font::SemiBold, 15, fileName(r.files[i]), room - 24), 0, 24);
                }
            }
            y += creditH + creditGap;
        }
    }
    if (r.stage == S::Found) {
        // Import · Choose another · Cancel, right to left.
        const float iw = std::max(150.0f, buttonWidth(c, "Import", 16, false));
        const float ow = buttonWidth(c, "Choose another", 16, false);
        const float cw = std::max(130.0f, buttonWidth(c, "Cancel", 16, true));
        const Rect imp{panel.r() - 36 - iw, by, iw, bh};
        const Rect other{imp.x - 12 - ow, by, ow, bh};
        const Rect cancel{other.x - 12 - cw, by, cw, bh};
        if (button(c, makeId("foundcancel"), cancel, "Cancel", ButtonStyle::Ghost, 16, &kEast) || c.ui.input().back)
            r.stage = S::None;
        if (button(c, makeId("foundother"), other, "Choose another", ButtonStyle::Light))
            st.requestBrowse = true;
        if (button(c, makeId("foundimport"), imp, "Import", ButtonStyle::Primary))
            st.requestUseFound = true;
        c.ui.setDefaultFocus(makeId("foundimport"));
        static const Hint kHints[] = {{Btn::Dpad, "Navigate"}, {Btn::South, "Select"}, {Btn::East, "Cancel"}};
        hintBar(c, kHints);
    } else if (files) {
        // Cancel · Continue, which waits for both files.
        const bool ready = !r.files[0].empty() && !r.files[1].empty();
        const float nw = std::max(150.0f, buttonWidth(c, "Continue", 16, false));
        const float cw = std::max(130.0f, buttonWidth(c, "Cancel", 16, true));
        const Rect next{panel.r() - 36 - nw, by, nw, bh};
        if (button(c, makeId("filescancel"), {next.x - 12 - cw, by, cw, bh}, "Cancel", ButtonStyle::Ghost, 16, &kEast) || c.ui.input().back)
            r.stage = S::None;
        if (!ready) {
            p.box(next, col::Row, col::Border, 12, 1.5f);
            p.textIn(next, Font::SemiBold, 16, col::Muted, "Continue", 0.5f);
        } else if (button(c, makeId("filescontinue"), next, "Continue", ButtonStyle::Primary)) {
            st.requestUseMikuFiles = true;
        }
        c.ui.setDefaultFocus(makeId(ready ? "filescontinue" : kMikuCredits[r.files[0].empty() ? 0 : 1].fileId));
        static const Hint kHints[] = {{Btn::Dpad, "Navigate"}, {Btn::South, "Select"}, {Btn::East, "Cancel"}};
        hintBar(c, kHints);
    } else if (running) {
        const bool cancelling = r.stage == S::Cancelling;
        const char* text = cancelling ? "Cancelling\xE2\x80\xA6" : "Cancel";
        const float bw = std::max(150.0f, buttonWidth(c, text, 16, true));
        const Rect b{panel.r() - 36 - bw, by, bw, bh};
        if ((button(c, makeId("importcancel"), b, text, ButtonStyle::Light, 16, &kEast) || c.ui.input().back) && !cancelling)
            st.requestCancelImport = true;
        c.ui.setDefaultFocus(makeId("importcancel"));
        static const Hint kHints[] = {{Btn::East, "Cancel"}};
        static const Hint kLinks[] = {{Btn::Dpad, "Navigate"}, {Btn::South, "Select"}, {Btn::East, "Cancel"}};
        hintBar(c, miku ? std::span<const Hint>(kLinks) : kHints);
    } else {
        // From files, a failure goes back to them: one may be the wrong one.
        const bool again = miku && r.stage == S::Failed && r.fromFiles;
        const char* text = again ? "Back" : "OK";
        const float bw = std::max(150.0f, buttonWidth(c, text, 16, true));
        const Rect b{panel.r() - 36 - bw, by, bw, bh};
        // With the links there, A is for whichever has the focus; B always closes.
        if (button(c, makeId("importok"), b, text, ButtonStyle::Primary, 16, miku ? &kEast : &kSouth) || c.ui.input().back)
            r.stage = again ? S::Files : S::None;
        c.ui.setDefaultFocus(makeId("importok"));
        static const Hint kHints[] = {{Btn::South, "OK"}};
        static const Hint kLinks[] = {{Btn::Dpad, "Navigate"}, {Btn::South, "Select"}, {Btn::East, "Close"}};
        hintBar(c, miku ? std::span<const Hint>(kLinks) : kHints);
    }
}

void drawPatch(Ctx& c) {
    AppState& st = c.st;
    Profile& prof = *st.profile;
    PatchSettings& s = prof.patch;
    const Viewport& v = c.v;

    if (pageHeader(c, "PATCH", true) || c.ui.input().back)
        st.page = Page::Main;

    static const Hint kHints[] = {{Btn::Dpad, "Navigate"}, {Btn::South, "Change"}, {Btn::East, "Back"},
                                  {Btn::LB, "Pages", true, Btn::RB}, {Btn::Menu, "Launch"}};

    const float top = metric::TopPad + 72 + 44;
    const float colL = std::round((v.contentW - 40) * 0.4634f);
    float x = v.left, y = top;
    sectionHead(c, x, y, "RUNTIME PATCH");
    y += 24 + 6 + 10;
    if (!prof.patchInstalled) {
        bool focusable = false;
        y = fixRow(c, x, y, colL, false, focusable);
        if (focusable)
            c.ui.setDefaultFocus(makeId("fix"));
        racersSection(c, x, y + 14, colL, false);
        hintBar(c, kHints);
        return;
    }
    const PatchSettings before = s;
    s.enabled = switchRow(c, makeId("patch"), {x, y, colL, 60}, "Enable patch", s.enabled);
    c.ui.setDefaultFocus(makeId("patch"));
    y += 70;
    if (s.enabled) {
        s.online = switchRow(c, makeId("online"), {x, y, colL, 60}, "Enable patched online play (no VAC)", s.online);
        y += 70;
        if (s.online) {
            // Hidden while the racers are being switched: they change it.
            const std::string& code = c.st.onlineCode;
            c.p.text(Font::Medium, 15, x + 4, y - 2, col::Muted,
                     c.st.racersBusy() ? "Match code: \xE2\x80\xA6"
                     : c.st.onlineUnreadable ? "Online is off: some game files couldn't be read"
                     : code.empty() ? "Match code: \xE2\x80\xA6" : "Match code: " + code + ". Must be the same for everyone.", 0, 20);
            y += 28;
        }
        y += 14;
    } else {
        // Read before switching it on. The racers' grid plugin blocks online too, and only the
        // patch lifts that (src/fix/block_online.h).
        warnBox(c, {x, y, colL, 52}, c.st.racers.enabled || c.st.miku.enabled ? "Online is disabled while the racers are on"
                                     : s.online          ? "With the patch on, Online is patched players only"
                                                         : "Enabling the patch disables Online");
        y += 62 + 14;
    }

    const float xr = v.left + colL + 40, wr = v.right - xr;
    if (!s.enabled) {
        bool focusable = false;
        y = fixRow(c, x, y, colL, true, focusable);
        racersSection(c, x, y + 14, colL, true);
        if (!(s == before))
            prof.patchDirty = true;
        hintBar(c, kHints);
        return;
    }

    sectionHead(c, x, y, "DISPLAY");
    y += 24 + 6 + 10;
    {
        std::vector<int> rates = {60, 75, 90, 120, 144, 165, 240, 0};
        auto it = std::find(rates.begin(), rates.end(), s.frameRate);
        if (it == rates.end())  // set by hand
            it = rates.insert(std::find_if(rates.begin(), rates.end(), [&](int r) { return r == 0 || r > s.frameRate; }),
                              s.frameRate);
        const int i = static_cast<int>(it - rates.begin());
        const int d = stepperRow(c, makeId("framerate"), {x, y, colL, 60}, "Frame rate", rateName(s.frameRate), 150);
        s.frameRate = rates[static_cast<std::size_t>(std::clamp(i + d, 0, static_cast<int>(rates.size()) - 1))];
    }
    y += 70;
    {
        static const char* const kNames[] = {"Off", "1.5\xC3\x97", "2\xC3\x97", "3\xC3\x97", "4\xC3\x97"};
        static const float kValues[] = {1, 1.5f, 2, 3, 4};
        valueRow(c, makeId("scale"), {x, y, colL, 60}, "Supersampling", kNames, kValues, s.renderScale);
    }
    y += 70;
    s.dpiAware = switchRow(c, makeId("dpi"), {x, y, colL, 60}, "Ignore Windows scaling", s.dpiAware);
    y += 70;
    s.hdr = switchRow(c, makeId("hdr"), {x, y, colL, 60}, "HDR", s.hdr);
    y += 70;
    if (s.hdr) {
        c.p.text(Font::Medium, 15, x + 4, y - 2, col::Muted, "Set brightness in the game, under Display Options", 0, 20);
        y += 28;
    }
    y += 14;
    racersSection(c, x, y, colL, true);

    y = top;
    sectionHead(c, xr, y, "QUALITY");
    y += 24 + 6 + 10;
    {
        static const char* const kNames[] = {"Game", "2\xC3\x97", "4\xC3\x97", "8\xC3\x97", "16\xC3\x97"};
        static const int kValues[] = {0, 2, 4, 8, 16};
        valueRow(c, makeId("aniso"), {xr, y, wr, 60}, "Anisotropic filtering", kNames, kValues, s.anisotropic);
    }
    y += 70;
    {
        static const char* const kNames[] = {"1024", "2048", "4096"};
        static const int kValues[] = {1024, 2048, 4096};
        valueRow(c, makeId("shadowsize"), {xr, y, wr, 60}, "Shadow resolution", kNames, kValues, s.shadowMapSize);
    }
    y += 70;
    {
        static const char* const kNames[] = {"Game", "400", "600", "1000", "2000"};
        static const int kValues[] = {0, 400, 600, 1000, 2000};
        valueRow(c, makeId("shadowdistance"), {xr, y, wr, 60}, "Shadow distance", kNames, kValues, s.shadowDistance);
    }
    y += 70;
    s.smoothShadows = switchRow(c, makeId("smoothshadows"), {xr, y, wr, 60}, "Smooth shadows", s.smoothShadows);
    y += 70;
    s.smoothOcclusion = switchRow(c, makeId("smoothao"), {xr, y, wr, 60}, "Smooth ambient occlusion", s.smoothOcclusion);
    y += 70;
    {
        // Distances set by hand (2, 3...) count as on.
        const bool on = s.detailDistance != 1;
        if (switchRow(c, makeId("lod"), {xr, y, wr, 60}, "Full-detail models", on) != on)
            s.detailDistance = on ? 1.0f : 0.0f;
    }
    y += 70;
    s.splitScreenDetail =
        switchRow(c, makeId("splitdetail"), {xr, y, wr, 60}, "Full-detail split-screen", s.splitScreenDetail);
    y += 70;
    {
        static const char* const kNames[] = {"Top/bottom", "Side by side"};
        static const int kValues[] = {0, 1};
        valueRow(c, makeId("splitlayout"), {xr, y, wr, 60}, "2-player split", kNames, kValues, s.splitScreenLayout);
    }
    y += 70;
    s.fixTrackDecals = switchRow(c, makeId("trackdecals"), {xr, y, wr, 60}, "Fix floating scorch marks", s.fixTrackDecals);

    if (!(s == before))
        prof.patchDirty = true;
    hintBar(c, kHints);
}

} // namespace tl::ui
