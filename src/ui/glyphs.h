#pragma once
// Controller button glyphs, drawn as shapes (the mockups' Glyph board): face buttons in
// each family's style, shoulder and menu buttons as labelled pills, and the D-pad.

#include "ui/painter.h"

#include <string>

namespace tl::ui {

// PlayStation is the DualSense (its View is Create); PlayStation4 the DS4 and older
// (Share). They differ only in that label.
enum class PadFamily { Xbox, PlayStation, PlayStation4, Nintendo };

enum class Btn {
    South, East, West, North,
    LB, RB, LT, RT,
    Menu, View, LS, RS,
    Dpad, DpadH, DpadV, DpadL, DpadR, DpadU, DpadD,
};

// Width in du of a glyph drawn `height` du tall.
float glyphWidth(const Painter& p, Btn b, PadFamily f, float height = 40);
// Draws it with its top-left at (x, y); returns its width.
float drawGlyph(const Painter& p, Btn b, PadFamily f, float x, float y, float height = 40);
// A keyboard key: a pill like the shoulder buttons', labelled with the key's name.
float drawKey(const Painter& p, const std::string& label, float x, float y, float height = 40);

} // namespace tl::ui
