// Main (docs/PLAN.md §6, mockups R1 and R1b): Launch, the menu beside it, and a row for each page.

#include "core/quality.h"
#include "ui/screens.h"
#include "ui/widgets.h"

#include <algorithm>
#include <cmath>
#include <cstdio>

namespace tl::ui {

const char* languageName(int language) {
    static const char* const kNames[] = {"English", "Fran\xC3\xA7" "ais", "Deutsch", "Italiano", "Espa\xC3\xB1ol"};
    return kNames[std::clamp(language, 0, 4)];
}

namespace {

const char* qualityName(const Profile& prof) {
    static const char* const kPresets[] = {"Low", "Normal", "High", "Custom"};
    return kPresets[static_cast<int>(qualityPreset(prof.settings, prof.patch))];
}

constexpr float kLogoW = 540;  // it sits 16 du left of the column, as its art has a margin
constexpr float kLaunchW = 600, kLaunchH = 120;

float logoHeight(const Ctx& c) { return kLogoW * (c.art.available(Art::Logo) ? c.art.aspect(Art::Logo) : 0.476f); }
Rect launchRect(const Ctx& c) { return {c.v.left, metric::TopPad + logoHeight(c) + 28, kLaunchW, kLaunchH}; }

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
        const GameSettings& g = st.profile->settings;
        sub = std::to_string(g.width) + " \xC3\x97 " + std::to_string(g.height) + " \xC2\xB7 " + qualityName(*st.profile);
    }
    const float subH = 21, blockH = 60 + 6 + subH;
    const float top = r.y + (face.h - blockH) / 2;
    p.text(Font::Title, 60, r.x + 36, top, col::White, "LAUNCH", 0.03f, 60);
    p.text(Font::Medium, 17, r.x + 36, top + 66, col::LaunchSub, sub, 0, subH);
    p.icon(Icon::Play, r.r() - 36 - 48, r.y + (face.h - 48) / 2, 48, col::White);
    if (s.activated)
        c.st.requestLaunch = true;
}

// The button beside LAUNCH that opens the menu of other ways to start the game.
void menuButton(Ctx& c, Rect r) {
    const ItemState s = c.ui.item(makeId("launchmenu"), r);
    const bool lit = s.hovered || c.st.launchMenu;
    c.p.box(r, lit ? col::HoverFill : col::White, lit ? col::Blue : col::Border, 14, 1.5f);
    if (s.ring)
        c.p.ring(r, 14, 5);
    c.p.icon(Icon::Menu, r.cx() - 18, r.cy() - 18, 36, col::Navy, 2.2f);
    if (s.activated)
        c.st.launchMenu = true;
}

// How many of the Fixes page's switches are on.
std::string fixesValue(const PatchSettings& p) {
    const int on = p.fixTrackDecals + p.dpiAware + p.buttonIcons;
    return on == 3 ? "All on" : on == 0 ? "All off" : std::to_string(on) + " of 3 on";
}

const char* modsValue(const AppState& st) {
    const bool avatars = st.racers.known && st.racers.enabled, miku = st.miku.known && st.miku.enabled;
    return avatars && miku ? "3 racers" : avatars ? "Avatar and Mii" : miku ? "Hatsune Miku" : "None";
}

// `half`: one of two in a row, with less room around the text.
bool navRow(Ctx& c, Id id, Rect r, Icon icon, std::string_view label, std::string_view value, bool half = false) {
    const float padL = half ? 22 : 24, padR = half ? 18 : 24, gap = half ? 16 : 20;
    const Painter& p = c.p;
    const ItemState s = c.ui.item(id, r);
    p.box(r, s.hovered ? col::HoverFill : col::White, s.hovered ? col::Blue : col::Border, 14, 1.5f);
    if (s.ring)
        p.ring(r, 14);
    p.icon(icon, r.x + padL, r.cy() - 14, 28, col::Blue, 1.9f);
    p.text(Font::Display, 30, r.x + padL + 28 + gap, r.y, col::Navy, label, 0, r.h);
    const float chevX = r.r() - padR - 22;
    p.icon(Icon::ChevronRight, chevX, r.cy() - 11, 22, col::Chevron, 2);
    const float vw = p.textWidth(Font::Medium, 16, value);
    p.text(Font::Medium, 16, chevX - gap - vw, r.y, col::Muted, value, 0, r.h);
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

    if (!st.error.empty() || !st.fix.error.empty()) {
        const std::string text = !st.error.empty() ? st.error : "The patch couldn't be installed. " + st.fix.error;
        const float w = std::min(50 + p.textWidth(Font::SemiBold, 16, text) + 20, v.contentW);
        warnBox(c, {v.right - w, st.banner ? 112.0f : 56.0f, w, 52}, text);
    }

    logo(c, v.left - 16, metric::TopPad + logoHeight(c) / 2, kLogoW);

    const Rect lr = launchRect(c);
    launchButton(c, lr);
    c.ui.setDefaultFocus(makeId("launch"));
    menuButton(c, {lr.r() + 10, lr.y, 96, lr.h});
    float y = lr.b() + 10;
    const float x = v.left, w = lr.w;
    // The pages, in the order of their tabs. Display and Quality share a row.
    constexpr float kRow = 60;
    const Profile& prof = *st.profile;
    const float half = (w - 8) / 2;
    const int aa = antialiasing(prof.settings.antialias, prof.patch);
    if (navRow(c, makeId("display"), {x, y, half, kRow}, Icon::Monitor, "Display",
               aa == kAaDlss ? "DLSS" : aa == kAaFsr ? "FSR" : aa == kAaFxaa ? "FXAA" : "", true))
        st.page = Page::Display;
    if (navRow(c, makeId("quality"), {x + half + 8, y, half, kRow}, Icon::Picture, "Quality", qualityName(prof), true))
        st.page = Page::Quality;
    y += kRow + 8;
    if (navRow(c, makeId("fixes"), {x, y, w, kRow}, Icon::Shield, "Fixes", fixesValue(prof.patch)))
        st.page = Page::Fixes;
    y += kRow + 8;
    if (navRow(c, makeId("mods"), {x, y, w, kRow}, Icon::Layers, "Mods", modsValue(st)))
        st.page = Page::Mods;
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

void drawLaunchMenu(Ctx& c) {
    AppState& st = c.st;
    const Painter& p = c.p;
    const Rect lr = launchRect(c);
    const Rect menu{lr.r() + 10, lr.b() + 10, 480, 96};
    for (int i = 3; i > 0; --i)
        p.fill(Rect{menu.x, menu.y + 6, menu.w, menu.h}.expand(static_cast<float>(4 * i)), col::Navy.alpha(0.03f), 14 + 4.0f * i);
    p.box(menu, col::White, col::Border, 14, 1.5f);
    const Rect r{menu.x + 8, menu.y + 8, menu.w - 16, 80};
    const ItemState s = c.ui.item(makeId("unpatched"), r);
    c.ui.setDefaultFocus(makeId("unpatched"));
    if (s.hovered)
        p.fill(r, col::HoverFill, 10);
    if (s.ring)
        p.ring(r, 10, -2);
    // The game's own racer table lists the added racers, which only the patch can show.
    const bool racers = st.racers.enabled || st.miku.enabled;
    p.icon(Icon::PlayOutline, r.x + 18, r.cy() - 14, 28, racers ? col::Chevron : col::Blue, 1.9f);
    p.text(Font::Display, 28, r.x + 64, r.y + 12, racers ? col::Muted : col::Navy, "Launch unpatched", 0, 32);
    p.text(Font::Medium, 15, r.x + 64, r.y + 47, col::Muted,
           racers ? "Turn off the racers in Mods first" : "No fixes or mods, for official online play", 0, 20);
    if (s.activated) {
        st.launchMenu = false;
        if (racers)
            st.page = Page::Mods;
        else
            st.requestUnpatched = true;
    }
    // Back, or a click anywhere else, closes it.
    if (c.ui.input().back || (c.ui.input().mousePressed && !c.ui.hovering(menu)))
        st.launchMenu = false;
    static const Hint kHints[] = {{Btn::Dpad, "Navigate"}, {Btn::South, "Select"}, {Btn::East, "Close"}};
    hintBar(c, kHints);
}

} // namespace tl::ui
