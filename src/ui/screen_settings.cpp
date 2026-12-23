// Settings (docs/PLAN.md §6, mockup "Settings") and its Licences overlay.

#include "assets/embedded.h"
#include "ui/screens.h"
#include "ui/widgets.h"

#include <SDL3/SDL_timer.h>

#include <algorithm>
#include <cmath>

namespace tl::ui {

void drawSettings(Ctx& c) {
    AppState& st = c.st;
    Profile& prof = *st.profile;
    const Painter& p = c.p;
    if (pageHeader(c, "SETTINGS", true) || c.ui.input().back)
        st.page = Page::Main;

    const float x = c.v.left, w = 820;
    float y = metric::TopPad + 72 + 44;
    {
        const int d = stepperRow(c, makeId("language"), {x, y, w, 60}, "Language", languageName(prof.settings.language), 150);
        const int lang = std::clamp(prof.settings.language + d, 0, 4);
        if (lang != prof.settings.language) {
            prof.settings.language = lang;
            prof.settingsDirty = true;
        }
        c.ui.setDefaultFocus(makeId("language"));
    }
    y += 70;
    {
        static const char* const kAuto[] = {"Off", "1 s", "3 s", "5 s"};
        static const int kSeconds[] = {0, 1, 3, 5};
        const int cur = static_cast<int>(std::find(kSeconds, kSeconds + 4, prof.prefs.autoLaunchSeconds) - kSeconds);
        const int sel = optionRow(c, makeId("autolaunch"), {x, y, w, 60}, "Auto launch", kAuto, std::min(cur, 3));
        if (kSeconds[sel] != prof.prefs.autoLaunchSeconds) {
            prof.prefs.autoLaunchSeconds = kSeconds[sel];
            prof.prefsDirty = true;
        }
    }
    y += 70;
    {
        static const char* const kWindow[] = {"Fullscreen", "Windowed"};
        const bool windowed =
            optionRow(c, makeId("window"), {x, y, w, 60}, "Launcher window", kWindow, prof.prefs.windowed ? 1 : 0) == 1;
        if (windowed != prof.prefs.windowed) {
            prof.prefs.windowed = windowed;
            prof.prefsDirty = true;
            st.requestWindowMode = true;
        }
    }
    y += 60 + 30;

    // Reset asks for a second press within 4 s rather than opening a dialog.
    static Uint64 resetArmedAt = 0;
    const bool armed = resetArmedAt && SDL_GetTicks() - resetArmedAt < 4000;
    const char* resetLabel = armed ? "Press again to reset" : "Reset all settings";
    struct Btn_ {
        const char* label;
        int action;
    } buttons[] = {{resetLabel, 0}, {"Open settings folder", 1}, {"Open game folder", 2}};
    float bx = x;
    for (const Btn_& b : buttons) {
        const Rect r{bx, y, buttonWidth(c, b.label, 16, false), 52};
        if (button(c, makeId("settingsbtn", b.action), r, b.label, ButtonStyle::Outline, 16)) {
            switch (b.action) {
            case 0:
                if (armed) {
                    st.requestReset = true;
                    resetArmedAt = 0;
                } else {
                    resetArmedAt = SDL_GetTicks();
                }
                break;
            case 1: st.requestOpenFolder = 1; break;
            default: st.requestOpenFolder = 2; break;
            }
        }
        bx = r.r() + 12;
    }
    // The version line, with Licences beside it.
    y += 52 + 20;
    const char* version = "Transformed Launcher " TL_VERSION;
    p.text(Font::Medium, 15, x, y, col::Muted, version, 0, 40);
    const Rect lic{x + p.textWidth(Font::Medium, 15, version) + 16, y, buttonWidth(c, "Licences", 15, false, 16, 16), 40};
    if (button(c, makeId("licences"), lic, "Licences", ButtonStyle::Outline, 15)) {
        st.licencesOpen = true;
        st.licenceIndex = 0;
        st.licenceScroll = 0;
    }

    static const Hint kHints[] = {{Btn::Dpad, "Navigate"}, {Btn::South, "Change"}, {Btn::East, "Back"},
                                  {Btn::LB, "Pages", true, Btn::RB}, {Btn::Menu, "Launch"}};
    hintBar(c, kHints);
}

void drawLicences(Ctx& c) {
    AppState& st = c.st;
    const Painter& p = c.p;
    const Viewport& v = c.v;
    static const std::vector<std::pair<std::string, std::string>> texts = licenseTexts();
    const int n = static_cast<int>(texts.size());
    if (n == 0) {
        st.licencesOpen = false;
        return;
    }
    st.licenceIndex = std::clamp(st.licenceIndex, 0, n - 1);

    p.fill({0, 0, v.W, v.H}, Color(0x0B1F4D).alpha(0.45f));
    const float top = 40, bottom = v.H - (c.ui.mode() == InputMode::Gamepad ? metric::HintBarH : 0) - 40;
    const Rect panel{v.left, top, v.contentW, bottom - top};
    p.box(panel, col::White, col::Border, 16, 1.5f);
    p.text(Font::Title, 44, panel.x + 32, panel.y + 24, col::Navy, "LICENCES", 0, 52);
    {
        const Rect close{panel.r() - 24 - 120, panel.y + 24, 120, 52};
        static const Btn kEast = Btn::East;
        if (button(c, makeId("licclose"), close, "Close", ButtonStyle::Light, 16, &kEast) || c.ui.input().back)
            st.licencesOpen = false;
        c.ui.setDefaultFocus(makeId("licclose"));
    }

    // Names on the left, the selected text on the right.
    const float listX = panel.x + 24, listW = 300, listTop = panel.y + 24 + 52 + 24;
    float y = listTop;
    for (int i = 0; i < n; ++i) {
        const Rect r{listX, y, listW, 44};
        const ItemState s = c.ui.clickable(makeId("lic", i), r);
        const bool cur = i == st.licenceIndex;
        if (cur)
            p.fill(r, col::Blue, 10);
        else if (s.hovered)
            p.fill(r, col::HoverFill, 10);
        p.text(cur ? Font::SemiBold : Font::Medium, 16, r.x + 14, r.y, cur ? col::White : col::Ink2,
               texts[static_cast<std::size_t>(i)].first, 0, r.h);
        if (s.activated && !cur) {
            st.licenceIndex = i;
            st.licenceScroll = 0;
        }
        y += 46;
    }
    const FrameInput& in = c.ui.input();
    if (in.pagePrev || in.pageNext || in.nav == NavDir::Left || in.nav == NavDir::Right) {
        const int d = in.pagePrev || in.nav == NavDir::Left ? -1 : 1;
        const int i = std::clamp(st.licenceIndex + d, 0, n - 1);
        if (i != st.licenceIndex) {
            st.licenceIndex = i;
            st.licenceScroll = 0;
        }
        c.ui.consumeNav();
    }

    const Rect textBox{listX + listW + 24, listTop, panel.r() - 24 - (listX + listW + 24), panel.b() - 24 - listTop};
    p.box(textBox, col::Row, col::RowEdge, 12, 1);
    const std::string& text = texts[static_cast<std::size_t>(st.licenceIndex)].second;
    const float lineH = 21, innerW = textBox.w - 40;
    const float contentH = p.wrappedHeight(Font::Medium, 15, innerW, text, lineH);
    const float maxScroll = std::max(0.0f, contentH - (textBox.h - 32));
    float scroll = st.licenceScroll;
    if (in.wheel != 0 && textBox.contains(in.mouse))
        scroll -= in.wheel * lineH * 3;
    if (in.nav == NavDir::Down || in.nav == NavDir::Up) {
        scroll += (in.nav == NavDir::Down ? 1 : -1) * lineH * 4;
        c.ui.consumeNav();
    }
    st.licenceScroll = std::clamp(scroll, 0.0f, maxScroll);
    p.pushClip(textBox.inset(1));
    p.textWrapped(Font::Medium, 15, textBox.x + 20, textBox.y + 16 - st.licenceScroll, innerW, col::Navy, text, lineH);
    p.popClip();
    if (maxScroll > 0) {
        const float trackH = textBox.h - 16, thumbH = std::max(40.0f, trackH * (textBox.h - 32) / contentH);
        const float ty = textBox.y + 8 + (trackH - thumbH) * (st.licenceScroll / maxScroll);
        p.fill({textBox.r() - 10, ty, 4, thumbH}, col::BorderStrong, 2);
    }

    static const Hint kHints[] = {{Btn::DpadV, "Scroll"}, {Btn::LB, "Licence", true, Btn::RB}, {Btn::East, "Close"}};
    hintBar(c, kHints);
}

} // namespace tl::ui
