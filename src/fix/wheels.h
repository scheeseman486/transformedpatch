#pragma once
// Blurs the wheels of cars along their turn ([Graphics] WheelBlur).
//
// At speed a wheel turns so far from one picture to the next that it seems to stand still or to turn backwards, at any frame
// rate. A camera would show a smear. Nothing is added to the cars for it: every pixel of a wheel becomes the average of the
// places it passes on its way round the axle, in the finished light of the scene. How far goes by how fast the wheel turns
// and not by the frame rate, so that it covers the gap between two spokes when it has to.
//
// It comes after the antialiasing and before the first particle, so sparks and smoke stay as they are.
//
// Two racers drive on treads. Those don't turn: the game slides a picture of their links along them. They get that picture blurred.
#include <d3d9.h>

namespace motion { struct Patch; }

namespace wheels {

bool install(const motion::Patch& patch, void (*log)(const char*, ...)); // hooks the game's cars. Changes nothing about them
bool on();
void want(bool on); // for tests, between frames

void nextFrame(); // from Present
// A view of the frame, by its camera: the solid scene begins, and the last stage before particles. The projection without jitter.
void sceneStarts(const float* view, const float* projection);
void lastStage(const float* view);

struct Points { // as DrawIndexedPrimitive has them
    D3DPRIMITIVETYPE type;
    INT base;
    UINT first, count, start, prims;
};
// A solid part of a model is about to be drawn, with this matrix.
struct Part {
    const void *entity, *model, *material;
    DWORD command; // which of the model's
    const float* world;
    const Points& points;
};
void drawn(IDirect3DDevice9* dev, const Part& p);
void afterDraw(IDirect3DDevice9* dev); // whatever was drawn: the game's own pictures are back

// On the scene as it is so far. `x`, `y`: how far its distances are moved against it, in pixels, right and down.
// Once for a view: after that it does nothing.
void blur(IDirect3DDevice9* dev, IDirect3DTexture9* scene, float x, float y);

struct Counts { DWORD seen, blurred, unmeasured; }; // since the last call, for the log
Counts counts();
void release(); // before a reset

} // namespace wheels
