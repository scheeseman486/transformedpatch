#include "ui/nav.h"

#include <cmath>
#include <limits>

namespace tl::ui {

namespace {

// Distance between the intervals [a0, a1] and [b0, b1]; 0 if they overlap.
float gap(float a0, float a1, float b0, float b1) {
    if (b1 < a0) return a0 - b1;
    if (b0 > a1) return b0 - a1;
    return 0;
}

} // namespace

int navigate(Rect from, NavDir dir, std::span<const NavTarget> targets, std::uint32_t fromId) {
    if (dir == NavDir::None)
        return -1;
    const bool vertical = dir == NavDir::Up || dir == NavDir::Down;
    const float sign = (dir == NavDir::Down || dir == NavDir::Right) ? 1.0f : -1.0f;
    int best = -1;
    float bestScore = std::numeric_limits<float>::max();
    for (std::size_t i = 0; i < targets.size(); ++i) {
        const NavTarget& t = targets[i];
        if (t.id == fromId)
            continue;
        const Rect& r = t.rect;
        // Must lie beyond the current target's centre in the pressed direction.
        const float along = vertical ? (r.cy() - from.cy()) * sign : (r.cx() - from.cx()) * sign;
        if (along <= 1)
            continue;
        const float primary = vertical ? (sign > 0 ? r.y - from.b() : from.y - r.b())
                                       : (sign > 0 ? r.x - from.r() : from.x - r.r());
        const float lateral = vertical ? gap(from.x, from.r(), r.x, r.r()) : gap(from.y, from.b(), r.y, r.b());
        const float offset = vertical ? std::fabs(r.cx() - from.cx()) : std::fabs(r.cy() - from.cy());
        const float score = std::fmax(primary, 0.0f) + lateral * 3 + offset * 0.05f;
        if (score < bestScore) {
            bestScore = score;
            best = static_cast<int>(i);
        }
    }
    return best;
}

} // namespace tl::ui
