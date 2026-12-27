// Controls (docs/PLAN.md §6, mockup "Controls"): who is which player, and what's wrong.

#include "ui/screens.h"
#include "ui/widgets.h"

#include <algorithm>
#include <cmath>

namespace tl::ui {

namespace {

constexpr float kWarnText = 16, kWarnLine = 21, kFixText = 15, kFixLine = 20;

// The warning box's height for a card `w` du wide.
float warningHeight(Ctx& c, const PadView& pv, float w) {
    const float textW = w - 48 - 32 - 22 - 12;
    const Painter& p = c.p;
    float h = 14 + p.wrappedHeight(Font::SemiBold, kWarnText, textW, pv.warning, kWarnLine);
    for (const std::string& f : pv.fixes)
        h += (&f == &pv.fixes.front() ? 8 : 6) + p.wrappedHeight(Font::Medium, kFixText, textW - 18, f, kFixLine);
    if (!pv.note.empty())
        h += 8 + p.wrappedHeight(Font::Medium, kFixText, textW, pv.note, kFixLine);
    return h + 14;
}

void warningBox(Ctx& c, const PadView& pv, Rect r) {
    const Painter& p = c.p;
    p.box(r, col::WarnFill, col::WarnEdge, 12, 1);
    p.icon(Icon::Warning, r.x + 16, r.y + 15, 22, col::WarnIcon, 2);
    const float tx = r.x + 16 + 22 + 12, tw = r.r() - 16 - tx;
    float y = r.y + 14;
    y += p.textWrapped(Font::SemiBold, kWarnText, tx, y, tw, col::WarnText, pv.warning, kWarnLine);
    for (const std::string& f : pv.fixes) {
        y += &f == &pv.fixes.front() ? 8 : 6;
        p.circle({tx + 6, y + kFixLine / 2}, 2.5f, col::WarnText);
        y += p.textWrapped(Font::Medium, kFixText, tx + 18, y, tw - 18, col::WarnText, f, kFixLine);
    }
    if (!pv.note.empty())
        p.textWrapped(Font::Medium, kFixText, tx, y + 8, tw, col::WarnText, pv.note, kFixLine);
}

void badge(Ctx& c, float x, float y, int player) {
    const Painter& p = c.p;
    const PlayerColor pc = kPlayerColors[player];
    char label[12] = "PLAYER 1";
    label[7] = static_cast<char>('1' + player);
    const float w = 22 + 9 + p.textWidth(Font::Bold, 15, label) + 12, h = 28;
    p.box({x, y, w, h}, col::White, pc.edge, h / 2, 1.5f);
    p.pushClip({x, y, 22, h});
    p.box({x, y, h, h}, pc.fill, pc.edge, h / 2, 1.5f);
    p.popClip();
    p.fill({x + 21, y, 1.5f, h}, pc.edge);
    p.text(Font::Bold, 15, x + 22 + 9, y, col::Navy, label, 0, h);
}

void dashedCard(const Painter& p, Rect r) {
    p.fill(r, col::OpenSlot, 16);
    // A dashed outline: short segments along the straight edges.
    const float dash = 8, gap = 6;
    for (float t = 16; t < r.w - 16; t += dash + gap) {
        const float e = std::min(t + dash, r.w - 16);
        p.fill({r.x + t, r.y, e - t, 1.5f}, col::Border);
        p.fill({r.x + t, r.b() - 1.5f, e - t, 1.5f}, col::Border);
    }
    for (float t = 16; t < r.h - 16; t += dash + gap) {
        const float e = std::min(t + dash, r.h - 16);
        p.fill({r.x, r.y + t, 1.5f, e - t}, col::Border);
        p.fill({r.r() - 1.5f, r.y + t, 1.5f, e - t}, col::Border);
    }
}

} // namespace

void drawControls(Ctx& c) {
    AppState& st = c.st;
    const Painter& p = c.p;
    const Viewport& v = c.v;
    if (pageHeader(c, "CONTROLS", true) || c.ui.input().back)
        st.page = Page::Main;

    float y = metric::TopPad + 72 + 40;
    // Status pills.
    {
        float x = v.left;
        const char* steam = st.steamInput ? "Steam Input on" : "Steam Input off";
        const float sw = 16 + 9 + 10 + p.textWidth(Font::Medium, 16, steam) + 16;
        const Rect a{x, y, sw, 40};
        if (st.steamInput)
            p.box(a, col::OkFill, col::OkEdge, 20, 1);
        else
            p.box(a, col::Row, col::RowEdge, 20, 1);
        p.circle({a.x + 16 + 4.5f, a.cy()}, 4.5f, st.steamInput ? col::Green : col::Chevron);
        p.text(Font::Medium, 16, a.x + 16 + 9 + 10, a.y, st.steamInput ? col::OkText : col::Ink2, steam, 0, a.h);
        x = a.r() + 12;
        const char* bound = "Bound automatically at launch";
        const Rect b{x, y, 32 + p.textWidth(Font::Medium, 16, bound), 40};
        p.box(b, col::Row, col::RowEdge, 20, 1);
        p.text(Font::Medium, 16, b.x + 16, b.y, col::Ink2, bound, 0, b.h);
    }
    y += 40 + 20;

    // Player cards: four across while each stays 320 du wide, else two by two.
    const int cols = (v.contentW - 72) / 4 >= 320 ? 4 : 2;
    const bool wide = cols == 2;
    const float cw = (v.contentW - 24 * static_cast<float>(cols - 1)) / static_cast<float>(cols);
    std::vector<PadView> pads = st.pads;
    const bool keyboard = pads.empty() && st.profile->prefs.keyboardFallback;
    if (keyboard) {
        PadView kb;
        kb.name = "Keyboard";
        kb.sub = "No controller connected";
        pads.push_back(std::move(kb));
    }

    auto cardHeight = [&](int i) {
        if (i >= static_cast<int>(pads.size()))
            return 200.0f;
        const PadView& pv = pads[static_cast<std::size_t>(i)];
        float h = 24 + 28 + 18 + 27 + 4 + 18 + 18;
        if (pv.limited)
            h += warningHeight(c, pv, cw) + 18;
        else if (!pv.note.empty())
            h += c.p.wrappedHeight(Font::Medium, kFixText, cw - 48, pv.note, kFixLine) + 18;
        const bool identify = !(keyboard && i == 0);
        h += wide || !identify ? 50 : 50 + 18 + 46;
        return h + 24;
    };
    const int rows = 4 / cols;
    for (int row = 0; row < rows; ++row) {
        float rowH = 0;
        for (int col = 0; col < cols; ++col)
            rowH = std::max(rowH, cardHeight(row * cols + col));
        for (int col = 0; col < cols; ++col) {
            const int i = row * cols + col;
            const Rect r{v.left + static_cast<float>(col) * (cw + 24), y, cw, rowH};
            if (i >= static_cast<int>(pads.size())) {
                dashedCard(p, r);
                const PlayerColor pc = kPlayerColors[i];
                char label[12] = "PLAYER 1";
                label[7] = static_cast<char>('1' + i);
                const float bw = 12 + 10 + 8 + p.textWidth(Font::Bold, 15, label) + 12;
                const Rect b{r.cx() - bw / 2, r.cy() - 28, bw, 28};
                p.border(b, col::BorderStrong, 14, 1);
                p.circle({b.x + 12 + 5, b.cy()}, 5, pc.edge);
                p.circle({b.x + 12 + 5, b.cy()}, 3.5f, pc.fill);
                p.text(Font::Bold, 15, b.x + 12 + 10 + 8, b.y, col::Subtle, label, 0, b.h);
                p.textIn({r.x, b.b() + 10, r.w, 21}, Font::Medium, 17, col::Muted, "Open", 0.5f);
                continue;
            }
            const PadView& pv = pads[static_cast<std::size_t>(i)];
            p.box(r, col::White, pv.limited ? col::WarnEdge : col::Border, 16, 1.5f);
            float cy = r.y + 24;
            const float cx = r.x + 24, inner = r.w - 48;
            badge(c, cx, cy, i);
            p.circle({r.r() - 24 - 5, cy + 14}, 5, pv.device >= 0 || !st.padsReady ? col::Green : col::Chevron);
            cy += 28 + 18;
            p.text(Font::SemiBold, 22, cx, cy, col::Navy, pv.name, 0, 27);
            p.text(Font::Medium, 15, cx, cy + 31, col::Muted, pv.sub, 0, 18);
            cy += 27 + 4 + 18 + 18;
            if (pv.limited) {
                const float wh = warningHeight(c, pv, cw);
                warningBox(c, pv, {cx, cy, inner, wh});
                cy += wh + 18;
            } else if (!pv.note.empty()) {
                cy += p.textWrapped(Font::Medium, kFixText, cx, cy, inner, col::Subtle, pv.note, kFixLine) + 18;
            }
            // Buttons sit at the bottom of the card.
            const bool identify = !(keyboard && i == 0);
            const float btnH = wide || !identify ? 50 : 50 + 18 + 46;
            cy = r.b() - 24 - btnH;
            const Rect bind{cx, cy, wide && identify ? (inner - 12) / 2 : inner, 50};
            if (button(c, makeId("bind", i), bind, "Bindings", i == 0 ? ButtonStyle::Primary : ButtonStyle::Light, 17)) {
                st.bindingsPlayer = i;
                st.bindingsKeys = st.steamPageFailed = false;
                st.page = Page::Bindings;
            }
            if (i == 0)
                c.ui.setDefaultFocus(makeId("bind", 0));
            if (identify) {
                const Rect idr = wide ? Rect{bind.r() + 12, cy, bind.w, 50} : Rect{cx, cy + 50 + 18, inner, 46};
                static const Btn kWest = Btn::West;
                const bool focusedHere = c.ui.focus() == makeId("bind", i) || c.ui.focus() == makeId("identify", i);
                if (button(c, makeId("identify", i), idr, "Identify", ButtonStyle::Outline, 16, focusedHere ? &kWest : nullptr,
                           Font::Medium) ||
                    (focusedHere && c.ui.input().west))
                    st.requestIdentify = pv.sdlId ? pv.sdlId : ~0u;
            }
        }
        y += rowH + 24;
    }
    y += wide ? 20 - 24 : 40 - 24;  // two rows of cards leave little room

    // Toggles.
    const float tw = (v.contentW - 24) / 2;
    Profile& prof = *st.profile;
    const bool p1 = switchRow(c, makeId("launchp1"), {v.left, y, tw, 60}, "Launching controller is Player 1",
                              prof.prefs.launchingPadIsPlayer1);
    if (p1 != prof.prefs.launchingPadIsPlayer1) {
        prof.prefs.launchingPadIsPlayer1 = p1;
        prof.prefsDirty = true;
        st.requestRebind = true;  // the player order changes
    }
    const bool kb = switchRow(c, makeId("kbfallback"), {v.left + tw + 24, y, tw, 60}, "Keyboard controls Player 1",
                              prof.prefs.keyboardFallback);
    if (kb != prof.prefs.keyboardFallback) {
        prof.prefs.keyboardFallback = kb;
        prof.prefsDirty = true;
    }
    y += 70;
    // Its flicks and tilting come through Steam Input's sensors.
    static const char* const kGyro[] = {"Off", "Flick for stunts", "Stunts + tilt steering"};
    const int gyro = optionRow(c, makeId("gyro"), {v.left, y, v.contentW, 60}, "Gyro", kGyro, prof.patch.steamInput ? prof.patch.gyro : 0, 14,
                               prof.patch.steamInput ? 0u : 6u);
    if (prof.patch.steamInput && gyro != prof.patch.gyro) {
        prof.patch.gyro = gyro;
        prof.patchDirty = true;
    }

    static const Hint kHints[] = {{Btn::Dpad, "Navigate"}, {Btn::South, "Select"}, {Btn::West, "Identify"},
                                  {Btn::East, "Back"},     {Btn::LB, "Pages", true, Btn::RB}, {Btn::Menu, "Launch"}};
    hintBar(c, kHints);
}

} // namespace tl::ui
