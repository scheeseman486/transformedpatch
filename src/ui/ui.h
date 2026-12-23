#pragma once
// The immediate-mode widget layer. Each frame the screens declare their controls with
// their rectangles; the layer answers hover, focus and activation, and moves focus with
// the D-pad or keyboard once the frame's targets are known.
//
// Hover and focus are separate (docs/PLAN.md §6, Hover): hover follows the mouse, focus
// follows the D-pad and keyboard, and a hovered control never takes focus.
//
// Editing (docs/PLAN.md §6, Focus): Left / Right move between columns until Select starts
// editing an adjustable row; then they change its value. Select, Back, Up, Down or Tab end
// editing, keeping the value.

#include "ui/input.h"
#include "ui/painter.h"

#include <cstdint>
#include <string_view>
#include <vector>

namespace tl::ui {

using Id = std::uint32_t;

// A stable id from a name and an index.
constexpr Id makeId(std::string_view name, int index = 0) {
    std::uint32_t h = 2166136261u;
    for (char c : name)
        h = (h ^ static_cast<std::uint8_t>(c)) * 16777619u;
    h = (h ^ static_cast<std::uint32_t>(index)) * 16777619u;
    return h ? h : 1;
}

struct ItemState {
    bool hovered = false;    // under the mouse, in mouse mode
    bool focused = false;    // has the D-pad / keyboard focus
    bool ring = false;       // focused and the ring is showing
    bool held = false;       // mouse button down on it
    bool activated = false;  // clicked, or accepted while focused (not adjustable items)
    bool editing = false;    // adjustable, and Select started editing it
    int adjust = 0;          // -1 / +1: Left / Right while editing
};

class Ui {
public:
    enum Flags : unsigned {
        Focusable = 1,
        Adjustable = 2,  // Select starts editing; then Left / Right change its value
    };

    void beginFrame(const FrameInput& in, InputMode mode);
    // Resolves navigation. True if focus moved, so another frame is needed.
    bool endFrame();

    ItemState item(Id id, Rect r, unsigned flags = Focusable);
    // A mouse-only target inside a focusable item: an arrow, an option.
    ItemState clickable(Id id, Rect r);
    bool hovering(Rect r) const;

    void setDefaultFocus(Id id) { defaultFocus_ = id; }
    void setFocus(Id id) {
        focus_ = id;
        editing_ = 0;
    }
    Id focus() const { return focus_; }
    bool editing() const { return editing_ != 0; }
    bool ringVisible() const { return mode_ != InputMode::Mouse; }
    InputMode mode() const { return mode_; }
    const FrameInput& input() const { return in_; }
    // Input already used by a screen this frame (so the layer doesn't also navigate).
    void consumeNav() { navConsumed_ = true; }

private:
    FrameInput in_;
    InputMode mode_ = InputMode::Mouse;
    Id focus_ = 0;
    Id editing_ = 0;  // the focused adjustable item, while editing
    Id defaultFocus_ = 0;
    Id pressed_ = 0;  // mouse went down on this
    bool focusSeen_ = false;
    bool navConsumed_ = false;
    Rect focusRect_;
    std::vector<NavTarget> targets_;
};

} // namespace tl::ui
