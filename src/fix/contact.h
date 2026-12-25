#pragma once
// What the generator can't follow, and never gets to see: contact shading, and flames, splashes and glows. See contact.hlsl.
#include <d3d9.h>
#include "frame.h"

namespace contact {

struct Quad { // the arguments of the game's own draw
    UINT lo, n, prims;
    const void* corners;
    D3DFORMAT format;
    const void* points;
    UINT stride;
};
// Around a draw into the shadow mask. False: nothing to do.
bool maskStarts(IDirect3DDevice9* dev);
void maskEnds(IDirect3DDevice9* dev);
// After any draw over the whole picture, with all it has set still in place. Does something after the one with the sun's light.
void light(IDirect3DDevice9* dev, const Quad& q);
// Right after the game's occlusion draw, likewise. `toLast`: the constants of was.hlsl, `ways`: the first three rows of the same
// for each thing that moves (motion.h). `blurred`: the fix's own blur was on it.
void occlusion(IDirect3DDevice9* dev, const Quad& q, IDirect3DTexture9* depth, IDirect3DTexture9* motion, UINT w, UINT h, const float (&toLast)[16], const float (*ways)[3][4], UINT count, bool blurred);
// When the game puts the occlusion on the picture: how dark full occlusion is.
void combined(IDirect3DDevice9* dev);
// When everything solid is drawn: how all of it moves. The game may only add the water's depth later, after the foam on it, so which
// ground can still be seen is found before the composite. `toLast`: as above. `view`: half its width and height at distance 1.
void solid(IDirect3DTexture9* depth, IDirect3DTexture9* motion, UINT w, UINT h, const float (&toLast)[16], const float (&view)[2]);
// After antialiasing: only flames, splashes and glows still come.
void smoothed(IDirect3DDevice9* dev, IDirect3DTexture9* scene);
// From then on, where those are to be drawn a second time, as they were half a frame ago. Its colour is their light, its alpha how
// much of what is behind them all shows through. Null: not needed.
IDirect3DSurface9* layer();
// Before the game's final composite: how light becomes a finished picture. `nits`: of the scene's white, for HDR10.
void composite(IDirect3DDevice9* dev, float nits);

struct Pictures { // what the generator gets, and where its picture goes
    IDirect3DTexture9 *screen, *bare, *between;
};
// Once a frame. The two finished pictures without it, or null.
const Pictures* off(IDirect3DDevice9* dev, IDirect3DTexture9* screen, IDirect3DTexture9* bare, UINT w, UINT h);
void on(IDirect3DDevice9* dev, IDirect3DTexture9* screen, IDirect3DTexture9* bare, IDirect3DTexture9* to); // the generated one, with it, into `to`

void next(IDirect3DDevice9* dev); // the frame is over

float back(); // how far back the second time is, in frames: a half

// For tests: leave those to the generator.
void leaveOut(bool shading, bool effects);
// For tests: draw the effects this many hundredths of a frame back, -1 for 0 and 100 in turn. `alone`: 1, with nothing behind them; 2, instead of the
// picture, in red where the water is one picture's, in green where it goes by the
// ground below, and in blue where nothing stands in front of it.
void effectsAt(int hundredths, int alone);
void release();          // before a reset

} // namespace contact
