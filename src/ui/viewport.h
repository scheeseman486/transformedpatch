#pragma once
// Scaling (docs/PLAN.md §6): the UI is laid out in design units (du) and scaled by
// s = min(height / 1080, width / 1440). The stage is at most 1920 du wide and centred;
// its side margins shrink from 120 du at 1920 du to 64 du at 1440 du.

namespace tl::ui {

struct Viewport {
    float s = 1;           // pixels per du
    float W = 1920, H = 1080;  // window in du
    float stageL = 0, stageW = 1920;
    float margin = 120;
    float left = 120;      // content's left edge (stage left + margin)
    float right = 1800;    // content's right edge
    float contentW = 1680;
    float contentH = 984;  // above the hint bar's space
};

Viewport computeViewport(int pixelW, int pixelH);

} // namespace tl::ui
