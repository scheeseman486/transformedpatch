#pragma once
// The 3D scene drawn smaller than the screen, for FSR or DLSS to enlarge ([Graphics] Upscaling).
//
// The game never knows. Its pictures stay as large as they are, but from the start of a view's solid scene until its
// antialiasing, each one the scene is drawn to has a smaller one of ours in its place. Then the enlarged scene goes into the
// game's own, and its distances too, so particles, bloom and the interface are drawn on it at full size, as they always are.
//
// In between, viewports and scissors are the game's, in its own sizes, for the fix as well: those get kept and put back.
// Targets and textures are what they really are, so whatever the fix draws goes by the smaller size by itself.
#include <d3d9.h>
#include "frame.h"

namespace scaled {

struct Patch {
    void (*vtable)(void** at, void* to); // writes one entry of the device's function table
};
void attach(IDirect3DDevice9* dev, const Patch& patch, frame::Log log); // after motion.h's
void want(float share); // of the screen's width and height. 1: off, and nothing is any different
void frame(bool on);    // between frames: whether the next one's scenes are to be smaller

float share();   // what is wanted
bool on();       // this frame's scenes are smaller
bool inScene();  // the scene is being drawn, smaller
UINT of(UINT full); // how large a scene that is this large is drawn
float bias();    // how many mipmap levels finer its textures should be read for that
float pixels();  // of the game's, how many there are now: a share

void created(IDirect3DTexture9* t, DWORD usage); // by the game
IDirect3DBaseTexture9* pick(DWORD stage, IDirect3DBaseTexture9* t); // what to bind when the game binds this
IDirect3DTexture9* game(IDirect3DTexture9* t); // the game's own in whose place this is, or itself

// A pixel's middle in Direct3D 9 is on its corner, and the game moves the corners of what covers the whole picture by half of
// one, of its own size. Returns the same with half of ours, in `room`, or `v` if it's something else.
constexpr UINT kRoom = 256;
const void* corners(const void* v, UINT n, UINT stride, BYTE (&room)[kRoom]);
void size(IDirect3DDevice9* dev, UINT& w, UINT& h); // of the scene being drawn. Unchanged when not on
void viewport(IDirect3DDevice9* dev, D3DVIEWPORT9* v); // as it really is

// The scene is done, and the game's pictures are back. `enlarged`: it's in the game's own already. `x`, `y`: how far the
// camera was moved in this frame, in shares of the picture, right and down.
void finish(IDirect3DDevice9* dev, bool enlarged, float x, float y);

struct Counts { int scenes, plain; }; // plain: enlarged without FSR or DLSS
Counts counts(); // since the last call

void release(); // before a reset

} // namespace scaled
