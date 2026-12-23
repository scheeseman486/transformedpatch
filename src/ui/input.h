#pragma once
// What one frame's events add up to, in terms the screens use.

#include "ui/geometry.h"
#include "ui/nav.h"

namespace tl::ui {

// The last device used decides the mode (docs/PLAN.md §5, point 8). Mouse mode hides the
// focus ring and the glyphs; keyboard mode shows the ring only; gamepad mode shows both.
enum class InputMode { Mouse, Keyboard, Gamepad };

struct FrameInput {
    Vec mouse{-1, -1};  // in du
    bool mouseInWindow = false;
    bool mousePressed = false;   // left button went down this frame
    bool mouseReleased = false;  // and up
    bool mouseDown = false;
    float wheel = 0;  // lines, positive = up

    NavDir nav = NavDir::None;  // D-pad, left stick, arrows (with repeat)
    bool tabNext = false, tabPrev = false;
    bool accept = false;  // South, Enter, Space
    bool back = false;    // East, Esc, mouse back button
    bool west = false;    // X / Square: Identify, Clear
    bool del = false;     // Delete: Clear
    bool north = false;   // Y / Triangle: Recommended, Reset
    bool pagePrev = false, pageNext = false;  // LB / RB
    bool launch = false;  // Start / Menu
};

} // namespace tl::ui
