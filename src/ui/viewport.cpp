#include "ui/viewport.h"

#include <algorithm>
#include <cmath>

namespace tl::ui {

Viewport computeViewport(int pixelW, int pixelH) {
    Viewport v;
    const float w = static_cast<float>(std::max(pixelW, 1)), h = static_cast<float>(std::max(pixelH, 1));
    v.s = std::min(h / 1080.0f, w / 1440.0f);
    v.W = w / v.s;
    v.H = h / v.s;
    v.stageW = std::min(v.W, 1920.0f);
    v.stageL = std::round((v.W - v.stageW) / 2);
    v.margin = std::round(64 + 56 * std::clamp((v.stageW - 1440) / 480, 0.0f, 1.0f));
    v.left = v.stageL + v.margin;
    v.contentW = v.stageW - 2 * v.margin;
    v.right = v.left + v.contentW;
    v.contentH = v.H - 96;
    return v;
}

} // namespace tl::ui
