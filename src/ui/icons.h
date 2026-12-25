#pragma once
// UI icons: the mockups' stroked 24 × 24 SVG paths, flattened once into polylines and
// drawn with ImDrawList, so they stay sharp at any scale.

#include <vector>

#include "ui/geometry.h"

namespace tl::ui {

enum class Icon {
    ChevronLeft,
    ChevronRight,
    Warning,
    Check,
    Power,
    Sliders,
    Monitor,
    Gamepad,
    Play,  // filled
    Lock,
    Shield,
    Picture,
    Layers,
    Menu,
    PlayOutline,
    Count
};

struct Polyline {
    std::vector<Vec> points;
    bool closed = false;
};

// Flattens SVG path data (M L H V C A Z, absolute and relative) into polylines.
std::vector<Polyline> parseSvgPath(const char* d);

const std::vector<Polyline>& iconPaths(Icon icon);
bool iconFilled(Icon icon);

} // namespace tl::ui
