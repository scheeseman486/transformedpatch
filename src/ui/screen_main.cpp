// Main (docs/PLAN.md §6, mockup "Main").

#include "ui/screens.h"
#include "ui/widgets.h"

#include <algorithm>
#include <cmath>
#include <cstdio>

namespace tl::ui {

std::string graphicsSummary(const GameSettings& s) {
    static const char* const kPresets[] = {"Low", "Normal", "High", "Custom"};
    char buf[64];
    std::snprintf(buf, sizeof buf, "%d \xC3\x97 %d \xC2\xB7 %s", s.width, s.height,
                  kPresets[std::clamp(static_cast<int>(s.preset), 0, 3)]);
    return buf;
}

const char* languageName(int language) {
    static const char* const kNames[] = {"English", "Fran\xC3\xA7" "ais", "Italiano", "Deutsch", "Espa\xC3\xB1ol"};
    return kNames[std::clamp(language, 0, 4)];
}

namespace {

void backdrop(Ctx& c) {
    const Viewport& v = c.v;
    const Painter& p = c.p;
    const float panelL = v.left + 680;
    const Vec panel[4] = {{panelL + 291, 0}, {v.W, 0}, {v.W, v.contentH}, {panelL, v.contentH}};
    p.polygon(panel, 4, col::Panel);
    const float sl = panelL - 100, k = v.contentH / 984;
    const Vec red[4] = {{sl + 355, 0}, {sl + 371, 0}, {sl + 80, 984 * k}, {sl + 64, 984 * k}};
    const Vec gold[4] = {{sl + 325, 0}, {sl + 333, 0}, {sl + 42, 984 * k}, {sl + 34, 984 * k}};
    p.polygon(red, 4, col::Red);
    p.polygon(gold, 4, col::Gold);

    const float artR = v.stageL + v.stageW - 40;
    const float artW = std::clamp(artR - panelL, 624.0f, 1040.0f);
    const float artT = std::round(v.contentH - 90 - artW * 0.575f);
    const float aspect = c.art.available(Art::Racer) ? c.art.aspect(Art::Racer) : 0.575f;
    if (SDL_Texture* t = c.art.get(Art::Racer, static_cast<int>(std::lround(p.px(artW)))))
        p.image(t, {artR - artW, artT, artW, artW * aspect});
}

void launchButton(Ctx& c, Rect r) {
    const Painter& p = c.p;
    const AppState& st = c.st;
    const ItemState s = c.ui.item(makeId("launch"), r);
    const float k = s.hovered ? 0.86f : 1.0f;
    p.fill(r, darken(col::RedEdge, k), 14);
    const Rect face{r.x, r.y, r.w, r.h - 5};
    if (st.counting) {
        const float split = r.x + r.w * std::clamp(st.countdownProgress, 0.0f, 1.0f);
        p.pushClip({r.x, r.y, split - r.x, r.h});
        p.fill(face, darken(col::Red, k), 14);
        p.popClip();
        p.pushClip({split, r.y, r.r() - split, r.h});
        p.fill(face, darken(col::RedDark, k), 14);
        p.popClip();
    } else {
        p.fill(face, darken(col::Red, k), 14);
    }
    if (s.ring)
        p.ring(r, 14, 5);

    std::string sub;
    if (st.counting) {
        char buf[80];
        std::snprintf(buf, sizeof buf, "Starting in %d s \xC2\xB7 press any button to stay", st.countdownLeft);
        sub = buf;
    } else if (!st.gameFound) {
        sub = "Game not found";
    } else {
        sub = graphicsSummary(st.profile->settings);
    }
    const float subH = 21, blockH = 60 + 6 + subH;
    const float top = r.y + (face.h - blockH) / 2;
    p.text(Font::Title, 60, r.x + 36, top, col::White, "LAUNCH", 0.03f, 60);
    p.text(Font::Medium, 17, r.x + 36, top + 66, col::LaunchSub, sub, 0, subH);
    p.icon(Icon::Play, r.r() - 36 - 48, r.y + (face.h - 48) / 2, 48, col::White);
    if (s.activated)
        c.st.requestLaunch = true;
}

bool navRow(Ctx& c, Id id, Rect r, Icon icon, std::string_view label, std::string_view value) {
    const Painter& p = c.p;
    const ItemState s = c.ui.item(id, r);
    p.box(r, s.hovered ? col::HoverFill : col::White, s.hovered ? col::Blue : col::Border, 14, 1.5f);
    if (s.ring)
        p.ring(r, 14);
    p.icon(icon, r.x + 24, r.cy() - 14, 28, col::Blue, 1.9f);
    p.text(Font::Display, 30, r.x + 24 + 28 + 20, r.y, col::Navy, label, 0, r.h);
    const float chevX = r.r() - 24 - 22;
    p.icon(Icon::ChevronRight, chevX, r.cy() - 11, 22, col::Chevron, 2);
    const float vw = p.textWidth(Font::Medium, 16, value);
    p.text(Font::Medium, 16, chevX - 20 - vw, r.y, col::Muted, value, 0, r.h);
    return s.activated;
}

} // namespace

void drawMain(Ctx& c) {
    const Viewport& v = c.v;
    const Painter& p = c.p;
    AppState& st = c.st;
    backdrop(c);

    if (st.banner) {
        const char* text = "Recommended settings applied";
        const float w = 18 + 20 + 10 + p.textWidth(Font::Medium, 16, text) + 18;
        const Rect b{v.right - w, 56, w, 40};
        p.box(b, col::White, col::OkEdge, 20, 1);
        p.icon(Icon::Check, b.x + 18, b.cy() - 10, 20, col::Green, 2.4f);
        p.text(Font::Medium, 16, b.x + 18 + 20 + 10, b.y, col::OkText, text, 0, b.h);
    }

    // The logo sits 16 du left of the column, as its art has a margin.
    const float logoW = 540;
    const float logoH = logoW * (c.art.available(Art::Logo) ? c.art.aspect(Art::Logo) : 0.476f);
    logo(c, v.left - 16, metric::TopPad + logoH / 2, logoW);

    float y = metric::TopPad + logoH + 28;
    const float x = v.left, w = 600;
    launchButton(c, {x, y, w, 120});
    c.ui.setDefaultFocus(makeId("launch"));
    y += 120 + 10;
    // The pages, in the order of their tabs.
    constexpr float kRow = 68;
    if (navRow(c, makeId("graphics"), {x, y, w, kRow}, Icon::Monitor, "Graphics", graphicsSummary(st.profile->settings)))
        st.page = Page::Graphics;
    y += kRow + 8;
    const Profile& prof = *st.profile;
    if (navRow(c, makeId("patch"), {x, y, w, kRow}, Icon::Bolt, "Patch",
               !prof.patchInstalled ? "Not installed" : prof.patch.enabled ? "On" : "Off"))
        st.page = Page::Patch;
    y += kRow + 8;
    const int n = static_cast<int>(st.pads.size());
    char count[32];
    std::snprintf(count, sizeof count, n == 1 ? "1 controller" : "%d controllers", n);
    const bool keyboard = st.profile->prefs.keyboardFallback;
    if (navRow(c, makeId("controls"), {x, y, w, kRow}, Icon::Gamepad, "Controls",
               n ? count : keyboard ? "Keyboard" : "No controller"))
        st.page = Page::Controls;
    y += kRow + 8;
    if (navRow(c, makeId("settings"), {x, y, w, kRow}, Icon::Sliders, "Settings", languageName(st.profile->settings.language)))
        st.page = Page::Settings;
    y += kRow + 8;
    {
        const Rect q{x, y, w, 60};
        const ItemState s = c.ui.item(makeId("quit"), q);
        if (s.hovered)
            p.fill(q, col::HoverFill, 14);
        if (s.ring)
            p.ring(q, 14);
        p.icon(Icon::Power, q.x + 24, q.cy() - 14, 28, col::Ink2, 1.9f);
        p.text(Font::Display, 28, q.x + 24 + 28 + 20, q.y, col::Ink2, "Quit", 0, q.h);
        if (s.activated)
            st.requestQuit = true;
    }
    y += 60 + 26;

    // Controllers in player order, two to a row.
    struct ChipInfo {
        std::string name;
        bool warn;
    };
    std::vector<ChipInfo> chips;
    for (const PadView& pv : st.pads)
        chips.push_back({pv.name, pv.limited});
    if (chips.empty() && keyboard)
        chips.push_back({"Keyboard", false});
    float colW = 0;
    for (const ChipInfo& ci : chips)
        colW = std::max(colW, chipWidth(c, ci.name, ci.warn));
    for (std::size_t i = 0; i < chips.size() && i < 4; ++i) {
        const Rect r{x + static_cast<float>(i % 2) * (colW + 10), y + static_cast<float>(i / 2) * 50,
                     chipWidth(c, chips[i].name, chips[i].warn), 40};
        bool hovered = false;
        if (chips[i].warn) {
            const ItemState s = c.ui.clickable(makeId("chip", static_cast<int>(i)), r);
            hovered = s.hovered;
            if (s.activated)
                st.page = Page::Controls;
        }
        chip(c, r, static_cast<int>(i), chips[i].name, chips[i].warn, hovered);
    }

    if (c.ui.input().back)
        st.requestQuit = true;
    static const Hint kHints[] = {
        {Btn::Dpad, "Navigate"}, {Btn::South, "Select"}, {Btn::East, "Quit"}, {Btn::Menu, "Launch"}};
    hintBar(c, kHints);
}

} // namespace tl::ui
