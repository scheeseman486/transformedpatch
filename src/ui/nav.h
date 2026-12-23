#pragma once
// Spatial focus navigation (docs/PLAN.md §3, FocusNav): from the focused rectangle, the
// nearest target in the pressed direction, preferring ones that line up with it.

#include "ui/geometry.h"

#include <cstdint>
#include <span>

namespace tl::ui {

enum class NavDir { None, Up, Down, Left, Right };

struct NavTarget {
    std::uint32_t id;
    Rect rect;
};

// Index into `targets` of the best target from `from` in `dir`, or -1 if there's none.
int navigate(Rect from, NavDir dir, std::span<const NavTarget> targets, std::uint32_t fromId);

} // namespace tl::ui
