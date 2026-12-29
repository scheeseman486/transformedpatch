#pragma once
// Antialiasing over time, by AMD's or Nvidia's upscaler (upscale.h), or by our own ([Debug] Temporal=1): a proof of concept,
// soft in motion.
// The camera is moved by a part of a pixel each frame, a different one every time, and the frames are put together along
// the motion vectors (motion.h). Particles are drawn afterwards, on a still camera: they have no motion of their own to
// follow, and would leave trails.
#include <d3d9.h>
#include "contact.h"
#include "frame.h"
#include "motion.h"

namespace temporal {

// Hooks the one place where the engine hands a camera's projection to its renderer. Until want(true), it only passes on what the
// wheels need to know (wheels.h).
bool install(const motion::Patch& patch, frame::Log log);
void want(bool on); // between frames. Needs motion vectors, and frame::Wants::own
bool on();

struct Shift {
    float x, y;             // of the picture in clip space, per unit of distance: x right, y up
    float jitterX, jitterY; // the part of it that is another in every frame: pixels, right and down
};
// How far the camera with this view matrix (as the shaders have it, three rows) is moved in this frame.
Shift shiftOf(const float* view);

// The scene so far, on the game's target, becomes the antialiased one. Before the first particle.
struct Scene {
    int view;                   // which of the frame's views, from 0
    bool follows;               // the same view was drawn a frame ago
    IDirect3DTexture9 *motion, *depth;
    Shift shift;
};
void resolve(IDirect3DDevice9* dev, const Scene& scene);
void occlusion(IDirect3DDevice9* dev, const Scene& scene, const contact::Quad& q, bool blurred); // see upscale.h
// Over the game's quarter-size copy of the scene, which its exposure and bloom are made from: the same with the true light.
void glow(IDirect3DDevice9* dev);

IDirect3DTexture9* textureOf(IDirect3DSurface9* s); // for the caller to release, or null

// While an upscaler is at work, the scene's textures are read from finer mipmaps, as AMD and Nvidia both ask for: the
// upscaler averages several frames, which would blur them once more. `bias` is in mipmap levels.
void wantMipBias(float bias);
void mipBias(IDirect3DDevice9* dev, bool scene); // on for the scene, off for everything that is drawn only once
bool gameMipBias(IDirect3DDevice9* dev, DWORD sampler, DWORD value); // from the SetSamplerState hook. True: this has set it

void release(); // before a reset

} // namespace temporal
