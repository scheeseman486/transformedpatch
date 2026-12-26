#pragma once
// HDR output, as HDR10 or scRGB. The game draws its scene with real highlights and cuts them off in its last step, so that step is replaced
// (hdr_curve.hlsl), everything after it keeps them, and the last pass turns the picture into either (hdr_out.hlsl).
// Needs DXVK, which has a door for this on the game's own swap chain.
#include "frame.h"

namespace hdr {

// What the levels can be set to, in nits. HDR10's signal ends at 10000.
constexpr float kPeakLeast = 400, kPeakMost = 10000, kWhiteLeast = 80, kWhiteMost = 2000;
constexpr float kPeakUsual = 1000, kWhiteUsual = 400; // the peak if the screen doesn't say, and the default for both whites

struct Levels { // in nits
    float peak = kPeakUsual;   // the brightest the screen can show
    float scene = kWhiteUsual; // where the game's own white goes
    float menus = kWhiteUsual; // the interface, on its own
    float test = 0;            // the picture for finding the peak: where its middle is, down the screen (0 to 1). 0: not shown
};

// scRGB: linear, in half floats, twice the size of HDR10's pictures. Chosen once, before there is a device.
void useScrgb(bool on);
bool scrgb();
void unlock(IDirect3D9* d3d); // before the device is made
D3DFORMAT backBuffer(); // what the swap chain has to be made with

struct Screen {
    bool takes = false;      // the output in use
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
