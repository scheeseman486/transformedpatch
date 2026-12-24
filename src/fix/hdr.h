#pragma once
// HDR10 output. The game draws its scene with real highlights and cuts them off in its last step, so that step is replaced
// (hdr_curve.hlsl), everything after it keeps them, and the last pass turns the picture into HDR10 (hdr_out.hlsl).
// Needs DXVK, which has a door for this on the game's own swap chain.
#include "frame.h"

namespace hdr {

struct Levels { // in nits
    float peak = 1000;   // the brightest the screen can show
    float scene = 203;   // where the game's own white goes
    float menus = 203;   // the interface, on its own
    float test = 0;      // the picture for finding the peak: where its middle is, down the screen (0 to 1). 0: not shown
};

struct Screen {
    bool takes = false;      // HDR10
    float peak = 0;          // 0: it doesn't say
};
Screen ask(IDirect3DDevice9* dev);

bool start(IDirect3DDevice9* dev, const Levels& l); // after the device is made or reset, or when a level changes
void stop(IDirect3DDevice9* dev);

// The test picture: a square at the chosen peak inside one that is as bright as the signal goes. It is gone once the peak is
// the screen's own. Its size, as a share of the screen's height.
constexpr float kTestSize = 0.2f;

// For hdr_curve.hlsl: c216 and c217, from the game's own c37 to c48 for the picture being drawn.
void curve(const float (&game)[12][4], const Levels& l, float (&ours)[8]);

// The brightness view's scale along the bottom, with the picture's average and highest value. Null if it can't be made.
constexpr int kPanelW = 640, kPanelH = 44; // for a screen 720 lines high
IDirect3DTexture9* panel(IDirect3DDevice9* dev, const Levels& l, int w, int h, float zoom, float average, float highest);
void release(); // before a reset

} // namespace hdr
