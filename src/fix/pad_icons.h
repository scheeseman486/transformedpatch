#pragma once
// Shows the buttons of the controller or keyboard in use, by drawing from a repainted copy of the game's icon sheets.
#include <d3d9.h>

namespace pad_icons {

using Log = void (*)(const char*, ...);

void install(Log log);
// From the device's CreateTexture hook, for each texture made.
void created(IDirect3DTexture9* t, UINT w, UINT h, D3DFORMAT f, D3DPOOL pool);
// For the device's SetTexture hook: the texture to use in its place, usually itself.
IDirect3DBaseTexture9* pick(IDirect3DDevice9* dev, IDirect3DBaseTexture9* t);
// Once a frame, after pads::update.
void update();

} // namespace pad_icons
