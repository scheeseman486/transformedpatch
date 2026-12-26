#include "ui/widgets.h"

#include <imgui.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <iterator>

namespace tl::ui {

namespace {

bool padMode(const Ctx& c) { return c.ui.mode() == InputMode::Gamepad; }

// Dashes along a rounded rectangle's straight edges, solid corners.
void dashedBorder(const Painter& p, Rect r, Color col, float radius) {
    ImDrawList* dl = p.drawList();
    const float w = std::fmax(1.0f, std::round(p.px(1)));
    const float x0 = p.snap(r.x) + w / 2, y0 = p.snap(r.y) + w / 2, x1 = p.snap(r.r()) - w / 2, y1 = p.snap(r.b()) - w / 2;
    const float rad = p.px(radius) - w / 2, dash = p.px(6), gapPx = p.px(4);
    auto run = [&](ImVec2 a, ImVec2 b) {
        const float len = std::hypot(b.x - a.x, b.y - a.y);
        const ImVec2 d{(b.x - a.x) / len, (b.y - a.y) / len};
        for (float t = 0; t < len; t += dash + gapPx) {
            const float e = std::fmin(t + dash, len);
            dl->AddLine({a.x + d.x * t, a.y + d.y * t}, {a.x + d.x * e, a.y + d.y * e}, col.abgr(), w);
        }
    };
    run({x0 + rad, y0}, {x1 - rad, y0});
    run({x0 + rad, y1}, {x1 - rad, y1});
    run({x0, y0 + rad}, {x0, y1 - rad});
    run({x1, y0 + rad}, {x1, y1 - rad});
    const float pi = 3.14159265f;
    const ImVec2 cs[4] = {{x0 + rad, y0 + rad}, {x1 - rad, y0 + rad}, {x1 - rad, y1 - rad}, {x0 + rad, y1 - rad}};
    for (int i = 0; i < 4; ++i) {
        dl->PathArcTo(cs[i], rad, pi + static_cast<float>(i) * pi / 2, pi + static_cast<float>(i + 1) * pi / 2, 8);
        dl->PathStroke(col.abgr(), w);
    }
}

constexpr float kGlyph = 40;

} // namespace

float buttonWidth(Ctx& c, std::string_view label, float textSize, bool withGlyph, float padL, float padR) {
    float w = padL + c.p.textWidth(Font::SemiBold, textSize, label) + padR;
    if (withGlyph && padMode(c))
        w += kGlyph + 12;
    return w;
}

bool button(Ctx& c, Id id, Rect r, std::string_view label, ButtonStyle style, float textSize, const Btn* glyph,
            Font font) {
    const ItemState s = c.ui.item(id, r);
    const Painter& p = c.p;
    const float radius = 12;
    Color text = col::Navy;
    switch (style) {
    case ButtonStyle::Outline:
        p.box(r, s.hovered ? col::HoverFill : col::White, s.hovered ? col::Blue : col::Border, radius, 1.5f);
        break;
    case ButtonStyle::Primary:
        p.fill(r, s.hovered ? darken(col::Blue) : col::Blue, radius);
        text = col::White;
        break;
    case ButtonStyle::Light:
        p.box(r, s.hovered ? col::HoverFill : col::Row, s.hovered ? col::Blue : col::BorderStrong, radius, 1.5f);
        break;
    case ButtonStyle::Ghost:
        if (s.hovered)
            p.fill(r, col::HoverFill, radius);
        text = col::Ink2;
        break;
    }
    if (s.ring)
        p.ring(r, radius);
    const bool showGlyph = glyph && padMode(c);
    const float tw = p.textWidth(font, textSize, label);
    const float content = tw + (showGlyph ? kGlyph + 12 : 0);
    float x = r.x + (r.w - content) / 2;
    if (showGlyph) {
        x += drawGlyph(p, *glyph, c.st.glyphs, x, r.cy() - kGlyph / 2, kGlyph) + 12;
    }
    p.text(font, textSize, x, r.y, text, label, 0, r.h);
    return s.activated;
}

void rowBackground(Ctx& c, Rect r, const ItemState& s, std::string_view label) {
    // Editing tints the row like a binding row waiting for a press.
    c.p.box(r, s.editing ? col::Listening : col::Row, col::RowEdge, metric::RowRadius, 1);
    if (s.ring)
        c.p.ring(r, metric::RowRadius);
    c.p.text(Font::Medium, 19, r.x + 20, r.y, col::Navy, label, 0, r.h);
}

int stepperRow(Ctx& c, Id id, Rect r, std::string_view label, std::string_view value, float valueW) {
    const ItemState s = c.ui.item(id, r, Ui::Focusable | Ui::Adjustable);
    rowBackground(c, r, s, label);
    const float bw = 34, gap = 8;
    const Rect next{r.r() - 12 - bw, r.cy() - bw / 2, bw, bw};
    const Rect field{next.x - gap - valueW, r.y, valueW, r.h};
    const Rect prev{field.x - gap - bw, next.y, bw, bw};
    int delta = s.adjust;
    const Rect arrows[2] = {prev, next};
    for (int i = 0; i < 2; ++i) {
        const ItemState a = c.ui.clickable(id ^ (0x9E3779B9u + static_cast<Id>(i)), arrows[i]);
        c.p.box(arrows[i], a.hovered ? col::HoverFill : col::White, a.hovered || s.editing ? col::Blue : col::Border, 8, 1);
        c.p.icon(i ? Icon::ChevronRight : Icon::ChevronLeft, arrows[i].x + 8, arrows[i].y + 8, 18, col::Navy, 2.4f);
        if (a.activated)
            delta = i ? 1 : -1;
    }
    // Long values (adapter names) shrink to fit rather than overflow.
    float size = 17;
    while (size > 13 && c.p.textWidth(Font::Medium, size, value) > valueW)
        size -= 1;
    c.p.pushClip(field);
    c.p.textIn(field, Font::Medium, size, col::Navy, value, 0.5f);
    c.p.popClip();
    return delta;
}

int optionRow(Ctx& c, Id id, Rect r, std::string_view label, std::span<const char* const> options, int selected,
              float padX, unsigned unavailable) {
    const ItemState s = c.ui.item(id, r, Ui::Focusable | Ui::Adjustable);
    rowBackground(c, r, s, label);
    const int n = static_cast<int>(options.size());
    const float h = 34;
    float total = 8 + 4 * static_cast<float>(n - 1);
    for (const char* o : options)
        total += c.p.textWidth(Font::SemiBold, 16, o) + 2 * padX;
    const Rect group{r.r() - 12 - total, r.cy() - (h + 8) / 2, total, h + 8};
    c.p.box(group, col::White, col::Border, 10, 1);
    int result = selected;
    float x = group.x + 4;
    for (int i = 0; i < n; ++i) {
        const float w = c.p.textWidth(Font::SemiBold, 16, options[static_cast<std::size_t>(i)]) + 2 * padX;
        const Rect b{x, group.y + 4, w, h};
        const bool can = !(unavailable >> i & 1u);
        const ItemState o = can ? c.ui.clickable(id ^ (0x85EBCA6Bu + static_cast<Id>(i)), b) : ItemState{};
        const bool on = i == selected;
        if (on)
            c.p.fill(b, !can ? col::Chevron : o.hovered ? darken(col::Blue) : col::Blue, 7);
        else if (o.hovered)
            c.p.fill(b, col::HoverFill, 7);
        c.p.textIn(b, Font::SemiBold, 16, on ? col::White : can ? col::Ink2 : col::SwitchOff,
                   options[static_cast<std::size_t>(i)], 0.5f);
        if (o.activated)
            result = i;
        x += w + 4;
    }
    if (s.adjust) {
        // To the next one that can be chosen, if there is one that way.
        for (int i = selected + s.adjust; i >= 0 && i < n; i += s.adjust)
            if (!(unavailable >> i & 1u)) {
                result = i;
                break;
            }
    }
    return result;
}

bool switchRow(Ctx& c, Id id, Rect r, std::string_view label, bool on) {
    const ItemState s = c.ui.item(id, r, Ui::Focusable | Ui::Adjustable);
    rowBackground(c, r, s, label);
    const Rect track{r.r() - 16 - 58, r.cy() - 16, 58, 32};
    const ItemState t = c.ui.clickable(id ^ 0xC2B2AE35u, track);
    const bool hover = t.hovered || (c.ui.hovering(r) && !s.focused);
    if (hover)
        c.p.fill(track.expand(5), Color(0x0A54A3).alpha(0.22f), 21);
    c.p.fill(track, on ? col::Green : col::SwitchOff, 16);
    c.p.circle({on ? track.r() - 16 : track.x + 16, track.cy()}, 13, col::White);
    bool v = on;
    if (s.activated || t.activated)
        v = !on;
    if (s.adjust)
        v = s.adjust > 0;
    return v;
}

bool actionRow(Ctx& c, Id id, Rect r, std::string_view label, std::string_view action) {
    const ItemState s = c.ui.item(id, r);
    rowBackground(c, r, s, label);
    const float tw = c.p.textWidth(Font::SemiBold, 17, action);
    const Rect pill{r.r() - 12 - 16 - tw - 6 - 18 - 14, r.cy() - 19, 16 + tw + 6 + 18 + 14, 38};
    c.p.box(pill, s.hovered ? col::HoverFill : col::White, s.hovered || s.focused ? col::Blue : col::Border, 10, 1);
    c.p.text(Font::SemiBold, 17, pill.x + 16, r.y, col::Blue, action, 0, r.h);
    c.p.icon(Icon::ChevronRight, pill.r() - 14 - 18, r.cy() - 9, 18, col::Blue, 2.4f);
    return s.activated;
}

int actionRow2(Ctx& c, const Id (&ids)[2], Rect r, std::string_view label, const char* const (&actions)[2]) {
    rowBackground(c, r, {}, label);
    const Painter& p = c.p;
    const float gap = 10, tw[2] = {p.textWidth(Font::SemiBold, 17, actions[0]), p.textWidth(Font::SemiBold, 17, actions[1])};
    const float pad = 16 + 6 + 18 + 14;
    int chosen = -1;
    float x = r.r() - 12 - tw[0] - tw[1] - 2 * pad - gap;
    for (int i = 0; i < 2; ++i) {
        const Rect pill{x, r.cy() - 19, tw[i] + pad, 38};
        const ItemState s = c.ui.item(ids[i], pill);
        p.box(pill, s.hovered ? col::HoverFill : col::White, s.hovered || s.focused ? col::Blue : col::Border, 10, 1);
        if (s.ring)
            p.ring(pill, 10);
        p.text(Font::SemiBold, 17, pill.x + 16, r.y, col::Blue, actions[i], 0, r.h);
        p.icon(Icon::ChevronRight, pill.r() - 14 - 18, r.cy() - 9, 18, col::Blue, 2.4f);
        if (s.activated)
            chosen = i;
        x = pill.r() + gap;
    }
    return chosen;
}

void lockedRow(Ctx& c, Rect r, std::string_view label, std::string_view value) {
    c.p.fill(r, col::White, metric::RowRadius);
    dashedBorder(c.p, r, col::Border, metric::RowRadius);
    c.p.text(Font::Medium, 19, r.x + 20, r.y, col::Subtle, label, 0, r.h);
    const float tw = c.p.textWidth(Font::Medium, 17, value);
    c.p.text(Font::Medium, 17, r.r() - 20 - tw, r.y, col::Subtle, value, 0, r.h);
    c.p.icon(Icon::Lock, r.r() - 20 - tw - 8 - 18, r.cy() - 9, 18, col::Muted, 2);
}

void rowNote(Ctx& c, float x, float rowBottom, std::string_view text) {
    c.p.text(Font::Medium, 15, x + 4, rowBottom + 8, col::Muted, text, 0, 20);
}

Rect popoverPanel(Ctx& c, float w, float h) {
    const Viewport& v = c.v;
    const float bottom = v.H - (c.ui.mode() == InputMode::Gamepad ? metric::HintBarH : 0);
    c.p.fill({0, 0, v.W, v.H}, Color(0x0B1F4D).alpha(0.45f));
    const Rect panel{std::round((v.W - w) / 2), std::round((bottom - h) / 2), w, h};
    c.p.box(panel, col::White, col::Border, 16, 1.5f);
    return panel;
}

void progressBar(Ctx& c, float x, float y, float w, float share, bool cancelling) {
    const float pct = std::clamp(share, 0.0f, 1.0f);
    char label[8];
    std::snprintf(label, sizeof label, "%d%%", static_cast<int>(pct * 100));
    const float lw = 64;
    const Rect track{x, y, w - lw - 12, 14};
    c.p.box(track, col::Row, col::RowEdge, 7, 1);
    if (pct > 0)
        c.p.fill({track.x, track.y, std::max(14.0f, track.w * pct), track.h}, cancelling ? col::SwitchOff : col::Blue, 7);
    c.p.textIn({track.r() + 12, track.y - 10, lw, 34}, Font::SemiBold, 18, col::Navy, label, 1.0f);
}

void warnBox(Ctx& c, Rect r, std::string_view text) {
    c.p.box(r, col::WarnFill, col::WarnEdge, 12, 1);
    c.p.icon(Icon::Warning, r.x + 16, r.cy() - 11, 22, col::WarnIcon, 2);
    c.p.text(Font::SemiBold, 16, r.x + 50, r.y, col::WarnText, text, 0, r.h);
}

float leftColumn(const Viewport& v) { return std::round((v.contentW - 40) * 0.4634f); }

void sectionHead(Ctx& c, float x, float y, std::string_view text) {
    c.p.fill({x, y + 3, 4, 18}, col::Red, 2);
    c.p.text(Font::Display, 19, x + 14, y, col::Subtle, text, 0.2f, 24);
}

float chipWidth(Ctx& c, std::string_view name, bool warn) {
    float w = 6 + 26 + 10 + c.p.textWidth(Font::Bold, 16, "P1") + 10 + c.p.textWidth(Font::Medium, 16, name) + 16;
    if (warn)
        w += 18 + 10 + c.p.textWidth(Font::Medium, 16, " \xC2\xB7 Limited");
    return w;
}

void chip(Ctx& c, Rect r, int player, std::string_view name, bool warn, bool hovered) {
    const Painter& p = c.p;
    if (warn)
        p.box(r, hovered ? col::WarnHoverFill : col::WarnFill, hovered ? col::WarnHoverEdge : col::WarnEdge, r.h / 2, 1);
    else
        p.box(r, col::White, col::Border, r.h / 2, 1);
    const PlayerColor pc = kPlayerColors[player & 3];
    const Vec sw{r.x + 6 + 13, r.cy()};
    p.circle(sw, 13, pc.edge);
    p.circle(sw, 11.5f, pc.fill);
    const Color text = warn ? col::WarnText : col::Navy;
    char tag[4] = {'P', static_cast<char>('1' + (player & 3)), 0, 0};
    float x = r.x + 6 + 26 + 10;
    p.text(Font::Bold, 16, x, r.y, text, tag, 0, r.h);
    x += p.textWidth(Font::Bold, 16, tag) + 10;
    if (warn) {
        p.icon(Icon::Warning, x, r.cy() - 9, 18, col::WarnIcon, 2);
        x += 18 + 10;
    }
    p.text(Font::Medium, 16, x, r.y, text, name, 0, r.h);
    if (warn)
        p.text(Font::Medium, 16, x + p.textWidth(Font::Medium, 16, name), r.y, text, " \xC2\xB7 Limited", 0, r.h);
}

bool pageHeader(Ctx& c, std::string_view title, bool tabs) {
    const Painter& p = c.p;
    const float top = metric::TopPad, h = 72;
    const float cy = top + h / 2;
    // Back.
    const bool pad = padMode(c);
    const float backW = 10 + (pad ? kGlyph : 24) + 10 + p.textWidth(Font::SemiBold, 19, "Back") + 22;
    const Rect back{c.v.left, cy - 28, backW, 56};
    const ItemState bs = c.ui.item(makeId("back"), back);
    p.box(back, bs.hovered ? col::HoverFill : col::Row, bs.hovered ? col::Blue : col::BorderStrong, 12, 1.5f);
    if (bs.ring)
        p.ring(back, 12);
    float x = back.x + 10;
    if (pad)
        x += drawGlyph(p, Btn::East, c.st.glyphs, x, cy - kGlyph / 2, kGlyph);
    else {
        p.icon(Icon::ChevronLeft, x, cy - 12, 24, col::Navy, 2.2f);
        x += 24;
    }
    p.text(Font::SemiBold, 19, x + 10, back.y, col::Navy, "Back", 0, back.h);
    // Logo, divider, title. The tabs need the logo's room on 16:10, 4:3 and 5:4 screens.
    x = back.r() + 28;
    if (!tabs || c.v.contentW >= 1540) {
        logo(c, x, cy, 200);
        x += 200 + 28;
        p.fill({x, top, 2, h}, col::RowEdge);
        x += 2 + 28;
    }
    p.text(Font::Title, 58, x, top, col::Navy, title, 0, h);

    if (tabs) {
        static const char* const kTabs[] = {"Display", "Quality", "Fixes", "Mods", "Controls", "Settings"};
        static_assert(std::size(kTabs) == std::size(kTabPages));
        const int n = static_cast<int>(std::size(kTabPages));
        const float th = 46;
        float total = 0;
        for (int i = 0; i < n; ++i)
            total += p.textWidth(kTabPages[i] == c.st.page ? Font::SemiBold : Font::Medium, 19, kTabs[i]) + 48 + (i ? 10 : 0);
        const float gw = pad ? glyphWidth(p, Btn::LB, c.st.glyphs) : 0;
        if (pad)
            total += 2 * (gw + 10);
        float tx = c.v.right - total;
        if (pad)
            tx += drawGlyph(p, Btn::LB, c.st.glyphs, tx, cy - 20) + 10;
        for (int i = 0; i < n; ++i) {
            const bool cur = kTabPages[i] == c.st.page;
            const Font f = cur ? Font::SemiBold : Font::Medium;
            const Rect t{tx, cy - th / 2, p.textWidth(f, 19, kTabs[i]) + 48, th};
            if (cur) {
                p.fill(t, col::Blue, th / 2);
            } else {
                const ItemState ts = c.ui.clickable(makeId("tab", i), t);
                p.box(t, ts.hovered ? col::HoverFill : col::White, ts.hovered ? col::Blue : col::Border, th / 2, 1.5f);
                if (ts.activated)
                    c.st.page = kTabPages[i];
            }
            p.textIn(t, f, 19, cur ? col::White : col::Ink2, kTabs[i], 0.5f);
            tx += t.w + 10;
        }
        if (pad)
            drawGlyph(p, Btn::RB, c.st.glyphs, tx, cy - 20);
    }
    return bs.activated;
}

void hintBar(Ctx& c, std::span<const Hint> hints) {
    if (!padMode(c))
        return;
    static const Hint kEditing[] = {{Btn::DpadH, "Change"}, {Btn::South, "Done"}, {Btn::Menu, "Launch"}};
    if (c.ui.editing())
        hints = kEditing;
    const Painter& p = c.p;
    const Rect bar{0, c.v.H - metric::HintBarH, c.v.W, metric::HintBarH};
    p.fill(bar, col::Row);
    p.fill({0, bar.y, c.v.W, 1}, col::RowEdge);
    float x = c.v.left;
    p.icon(Icon::Gamepad, x, bar.cy() - 14, 28, col::Subtle, 1.9f);
    p.text(Font::Medium, 17, x + 28 + 12, bar.y, col::Subtle, c.st.glyphDevice, 0, bar.h);
    // Right-aligned items, 28 apart.
    float total = 0;
    for (const Hint& h : hints) {
        total += glyphWidth(p, h.btn, c.st.glyphs) + 12 + p.textWidth(Font::Medium, 19, h.label);
        if (h.second)
            total += 6 + glyphWidth(p, h.btn2, c.st.glyphs);
    }
    total += 28 * static_cast<float>(hints.size() > 0 ? hints.size() - 1 : 0);
    x = c.v.right - total;
    for (const Hint& h : hints) {
        x += drawGlyph(p, h.btn, c.st.glyphs, x, bar.cy() - 20);
        if (h.second)
            x += 6 + drawGlyph(p, h.btn2, c.st.glyphs, x + 6, bar.cy() - 20);
        x += 12;
        p.text(Font::Medium, 19, x, bar.y, col::Navy, h.label, 0, bar.h);
        x += p.textWidth(Font::Medium, 19, h.label) + 28;
    }
}

void logo(Ctx& c, float x, float cy, float width) {
    const float h = width * (c.art.available(Art::Logo) ? c.art.aspect(Art::Logo) : 0.476f);
    const int pxW = static_cast<int>(std::lround(c.p.px(width)));
    if (SDL_Texture* t = c.art.get(Art::Logo, pxW)) {
        c.p.image(t, {x, cy - h / 2, width, h});
        return;
    }
    if (!c.art.available(Art::Logo)) {
        // No art pack: the name in type, two lines.
        const float size = width * 0.13f;
        c.p.text(Font::Title, size, x, cy - size * 1.15f, col::Blue, "SONIC & ALL-STARS", 0, size * 1.1f);
        c.p.text(Font::Title, size, x, cy, col::Red, "RACING TRANSFORMED", 0, size * 1.1f);
    }
}

} // namespace tl::ui
