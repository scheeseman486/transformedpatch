#pragma once
// Motion vectors: how far each pixel of the scene moved since the last frame, for antialiasing over time, upscaling and
// frame generation. Nothing is estimated. The game draws every model through one function, which knows the model's entity,
// part and matrix; this keeps last frame's, and has the game's own shaders, rewritten (motion_shaders.h), work out both places.
//
// The picture is RG16F, as large as the scene: pixels, from where something is to where it was, x right, y down.
#include <d3d9.h>
#include "contact.h"
#include "frame.h"
#include "wheels.h"

namespace motion {

struct Patch { // the fix's own, see fix.cpp
    bool (*poke)(DWORD at, const void* now, const void* expect, size_t n, const char* what);
    bool (*call)(DWORD at, DWORD from, const void* to, const char* what);
};
// Hooks the game's model drawing. Does nothing to the picture until want(true): until then it only looks for wheels (wheels.h).
bool install(const Patch& patch, frame::Log log);
void attach(IDirect3DDevice9* dev, void (*patch)(void** at, void* to));
// The game begins the last stage of a view: water, sky, see-through models, then particles. What is solid is drawn and lit.
void lastStage();
void endScene(IDirect3DDevice9* dev); // the game goes on to something else: the view is antialiased if it wasn't yet
// Right after the game's occlusion draw. See contact.h.
void occlusion(IDirect3DDevice9* dev, const contact::Quad& q, bool blurred);
// Numbers what moves by itself in the game's shadow map, for contact.h: from 1, in its colour's alpha.
constexpr UINT kMovers = 60;
void markShadows(bool on);
void filterShadows(const uint32_t* filter); // for rewriteShadow, in the water shaders with motion too
IDirect3DTexture9* shadowMarks(); // null: there are none
UINT movers(const float (**back)[12]); // this frame's, and the way from where each is to where it was, as three rows
void want(bool on); // between frames
bool on();

void created(IDirect3DVertexShader9* s, DWORD hash); // from the loading thread too
void created(IDirect3DPixelShader9* s, DWORD hash);

struct Draw { // around every draw of the game
    IDirect3DDevice9* dev;
    explicit Draw(IDirect3DDevice9* d, const wheels::Points* points = nullptr); // for wheels.h, where the game draws models
    ~Draw();
    // After the draw: whether to repeat it just as it was. That one goes to contact.h's layer.
    bool again();
};
void putAway(IDirect3DDevice9* dev); // before drawing something of our own: the game's targets and shaders are as it left them
void release();                      // before a reset

IDirect3DTexture9* picture(); // of the view drawn last; null if there is none

struct Counts { // for tests, since the last call
    DWORD draws, moved, still, byEntity, none, skinned, skinnedNone, refused, masked, instanced, full, views, otherCamera, water, late, layered, placed, notPlaced, notHalfway, notLayered;
};
Counts counts();

} // namespace motion
