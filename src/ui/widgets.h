#pragma once
// Controls shared by the screens, drawn as in the mockups.

#include "ui/state.h"

#include <cmath>
#include <span>
#include <string_view>

namespace tl::ui {

enum class ButtonStyle {
    Outline,  // white, grey border: hover light blue with a blue border
    Primary,  // blue fill: hover darkens
    Light,    // row grey (Back)
    Ghost,    // borderless (Quit): hover light blue
};

// A button. `glyph` (gamepad mode only) is drawn before the label.
bool button(Ctx& c, Id id, Rect r, std::string_view label, ButtonStyle style, float textSize = 16,
            const Btn* glyph = nullptr, Font font = Font::SemiBold);
float buttonWidth(Ctx& c, std::string_view label, float textSize, bool withGlyph, float padL = 22,
                  float padR = 22);

// A settings row: grey background with the label on the left.
void rowBackground(Ctx& c, Rect r, const ItemState& s, std::string_view label);
// Row with ‹ value ›. Returns -1, 0 or +1.
int stepperRow(Ctx& c, Id id, Rect r, std::string_view label, std::string_view value, float valueW);
// Row with a segmented choice. Returns the new selection. Options whose bit is set in `unavailable`
// are greyed out and can't be chosen; the selection may still be one of them.
int optionRow(Ctx& c, Id id, Rect r, std::string_view label, std::span<const char* const> options,
              int selected, float padX = 16, unsigned unavailable = 0);
// The same over a list of values. A value set by hand that isn't in the list shows as the nearest
// one, and is only replaced when the row is changed.
template <class T, std::size_t N>
void valueRow(Ctx& c, Id id, Rect r, std::string_view label, const char* const (&names)[N], const T (&values)[N], T& v) {
    int cur = 0;
    for (int i = 1; i < static_cast<int>(N); ++i)
        if (std::abs(values[i] - v) < std::abs(values[cur] - v))
            cur = i;
    const int sel = optionRow(c, id, r, label, names, cur, 14);
    if (sel != cur)
        v = values[sel];
}
// Row with a switch. Returns the new value.
bool switchRow(Ctx& c, Id id, Rect r, std::string_view label, bool on);
// Row with an action on the right, e.g. "Import from disc ›". Returns true when chosen.
bool actionRow(Ctx& c, Id id, Rect r, std::string_view label, std::string_view action);
// Row with two actions, each with a focus of its own. Returns the one chosen, or -1.
int actionRow2(Ctx& c, const Id (&ids)[2], Rect r, std::string_view label, const char* const (&actions)[2]);
// A read-only row (dashed border) with a value, e.g. the locked refresh rate.
void lockedRow(Ctx& c, Rect r, std::string_view label, std::string_view value);

// A line under a row, 8 below it.
void rowNote(Ctx& c, float x, float rowBottom, std::string_view text);
// The panel of a popover, in the middle over the dimmed page. Returns where it is.
Rect popoverPanel(Ctx& c, float w, float h);
// A progress bar with its percentage, 0 to 1; grey while cancelling.
void progressBar(Ctx& c, float x, float y, float w, float share, bool cancelling);
// A yellow box with a warning, 52 high.
void warnBox(Ctx& c, Rect r, std::string_view text);

// "DISPLAY" with the red bar.
void sectionHead(Ctx& c, float x, float y, std::string_view text);
// A player's colour swatch and "P1" with a name, as on Main and Bindings.
float chipWidth(Ctx& c, std::string_view name, bool warn);
void chip(Ctx& c, Rect r, int player, std::string_view name, bool warn, bool hovered);

// Level-1 and level-2 page header: Back, the small logo, a divider and the title.
// Returns true if Back was activated.
bool pageHeader(Ctx& c, std::string_view title, bool tabs);

// The left of two columns, 40 apart.
float leftColumn(const Viewport& v);

// The bottom hint bar (gamepad mode only).
struct Hint {
    Btn btn;
    const char* label;
    bool second = false;
    Btn btn2 = Btn::South;
};
void hintBar(Ctx& c, std::span<const Hint> hints);

// The logo, vertically centred on `cy`; a text title without the art pack.
void logo(Ctx& c, float x, float cy, float width);

} // namespace tl::ui
