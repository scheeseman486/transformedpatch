#pragma once

#include <algorithm>

namespace tl::ui {

struct Vec {
    float x = 0, y = 0;
};

// A rectangle in design units.
struct Rect {
    float x = 0, y = 0, w = 0, h = 0;

    float r() const { return x + w; }
    float b() const { return y + h; }
    float cx() const { return x + w / 2; }
    float cy() const { return y + h / 2; }
    bool contains(Vec p) const { return p.x >= x && p.x < x + w && p.y >= y && p.y < y + h; }
    Rect inset(float d) const { return {x + d, y + d, w - 2 * d, h - 2 * d}; }
    Rect inset(float dx, float dy) const { return {x + dx, y + dy, w - 2 * dx, h - 2 * dy}; }
    Rect expand(float d) const { return inset(-d); }
};

} // namespace tl::ui
