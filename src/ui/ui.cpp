#include "ui/ui.h"

namespace tl::ui {

void Ui::beginFrame(const FrameInput& in, InputMode mode) {
    in_ = in;
    mode_ = mode;
    targets_.clear();
    focusSeen_ = false;
    navConsumed_ = false;
    defaultFocus_ = 0;
    if (mode == InputMode::Mouse)
        editing_ = 0;
    if (editing_ && in_.back) {  // Back ends editing and stays on the page
        editing_ = 0;
        in_.back = false;
    }
}

bool Ui::hovering(Rect r) const {
    return mode_ == InputMode::Mouse && in_.mouseInWindow && r.contains(in_.mouse);
}

ItemState Ui::clickable(Id id, Rect r) {
    ItemState s;
    const bool over = in_.mouseInWindow && r.contains(in_.mouse);
    s.hovered = over && mode_ == InputMode::Mouse;
    if (over && in_.mousePressed)
        pressed_ = id;
    s.held = pressed_ == id && in_.mouseDown && over;
    s.activated = pressed_ == id && in_.mouseReleased && over;
    return s;
}

ItemState Ui::item(Id id, Rect r, unsigned flags) {
    ItemState s = clickable(id, r);
    if (!(flags & Focusable))
        return s;
    targets_.push_back({id, r});
    if (id == focus_) {
        focusSeen_ = true;
        focusRect_ = r;
        s.focused = true;
        s.ring = ringVisible();
        if (!(flags & Adjustable)) {
            if (in_.accept)
                s.activated = true;
        } else {
            if (in_.accept)
                editing_ = editing_ == id ? 0 : id;
            if (editing_ == id && !navConsumed_ && (in_.nav == NavDir::Left || in_.nav == NavDir::Right)) {
                s.adjust = in_.nav == NavDir::Left ? -1 : 1;
                navConsumed_ = true;
            }
            s.editing = editing_ == id;
        }
    }
    return s;
}

bool Ui::endFrame() {
    if (in_.mouseReleased || !in_.mouseDown)
        pressed_ = 0;
    if (!focusSeen_) {
        // The focused control is gone (page change, list change): fall back to the default.
        const Id fallback = defaultFocus_ ? defaultFocus_ : (targets_.empty() ? 0 : targets_.front().id);
        const bool changed = focus_ != fallback || editing_;
        focus_ = fallback;
        editing_ = 0;
        return changed;
    }
    NavDir dir = navConsumed_ ? NavDir::None : in_.nav;
    bool ended = false;
    if (editing_ && (dir == NavDir::Up || dir == NavDir::Down || in_.tabNext || in_.tabPrev)) {
        editing_ = 0;  // moving on keeps the value
        ended = true;
    }
    if (in_.tabNext || in_.tabPrev) {
        // Tab walks the targets in declaration order.
        for (std::size_t i = 0; i < targets_.size(); ++i)
            if (targets_[i].id == focus_) {
                const std::size_t n = targets_.size();
                focus_ = targets_[(i + (in_.tabNext ? 1 : n - 1)) % n].id;
                return true;
            }
    }
    if (dir == NavDir::None)
        return ended;
    const int next = navigate(focusRect_, dir, targets_, focus_);
    if (next < 0)
        return ended;
    focus_ = targets_[static_cast<std::size_t>(next)].id;
    return true;
}

} // namespace tl::ui
