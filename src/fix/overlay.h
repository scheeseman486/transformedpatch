#pragma once
// The game's interface on generated pictures. It stands still while the road behind it goes on, also where it lets that show
// through, so the generator never gets to see it. While the game draws it over the finished scene, the alpha of our back buffer,
// which nothing else reads, keeps how much of the scene still shows. That is all it takes to put it on another picture: there it
// changes by as much as the scene does, times that. Real pictures stay as they are, and nothing is drawn twice.
#include "frame.h"

namespace overlay {

void want(bool on);                                       // between frames
void sceneThere(IDirect3DDevice9* dev, const RECT& part); // the finished scene has just been drawn into our back buffer
// Around a draw of the game's over it, with all it has set still in place.
void start(IDirect3DDevice9* dev);
void end(IDirect3DDevice9* dev);

// How much of what is behind it a draw lets through, by its D3DRS_DESTBLEND, as a factor for alpha.
DWORD through(DWORD over);

// `made`, a picture without the interface, gets that of `screen` into `to`. `bare`: `screen` without it.
bool put(IDirect3DDevice9* dev, IDirect3DTexture9* made, IDirect3DTexture9* screen, IDirect3DTexture9* bare, IDirect3DTexture9* to);

void release(); // before a reset

} // namespace overlay
