#pragma once
// What HDR, antialiasing and the debug views share: a table of the game's shaders and ours, our own back buffer, the last
// pass from it to the screen, and our own pictures between the game's final composite and the back buffer.
// With nothing asked for, the game draws exactly as it would without any of it.
#include <d3d9.h>

namespace hdr { struct Levels; }

namespace frame {

using Log = void (*)(const char*, ...);

template <class T> void drop(T*& p) {
    if (p) p->Release();
    p = nullptr;
}

// The device's own functions, under every hook of the fix. Our own passes use these, so that what the hooks keep track of
// stays the game's.
struct Raw {
    HRESULT(STDMETHODCALLTYPE* GetBackBuffer)(IDirect3DDevice9*, UINT, UINT, D3DBACKBUFFER_TYPE, IDirect3DSurface9**);
    HRESULT(STDMETHODCALLTYPE* SetTexture)(IDirect3DDevice9*, DWORD, IDirect3DBaseTexture9*);
    HRESULT(STDMETHODCALLTYPE* SetSamplerState)(IDirect3DDevice9*, DWORD, D3DSAMPLERSTATETYPE, DWORD);
    HRESULT(STDMETHODCALLTYPE* DrawIndexedUP)(IDirect3DDevice9*, D3DPRIMITIVETYPE, UINT, UINT, UINT, const void*, D3DFORMAT, const void*, UINT);
    HRESULT(STDMETHODCALLTYPE* CreateVertexShader)(IDirect3DDevice9*, const DWORD*, IDirect3DVertexShader9**);
    HRESULT(STDMETHODCALLTYPE* SetVertexShader)(IDirect3DDevice9*, IDirect3DVertexShader9*);
    HRESULT(STDMETHODCALLTYPE* CreatePixelShader)(IDirect3DDevice9*, const DWORD*, IDirect3DPixelShader9**);
    HRESULT(STDMETHODCALLTYPE* SetPixelShader)(IDirect3DDevice9*, IDirect3DPixelShader9*);
};
extern Raw raw;

// ---- Shaders. The game keeps its own; where the table has one of ours, that is what gets bound.

enum class Kind : BYTE {
    Other,          // not in the table, or only replaced
    Interface,      // vertex: every picture and text
    OcclusionDepth, // pixel, as are the rest
    Occlusion,
    Composite, // the finished scene: exposure, bloom and the brightness curve
    Fxaa,      // or the plain copy in its place when antialiasing is off
    LensWater, // drops running down the lens, after FXAA
    Portal,    // the swirl and flash of a timed teleport, after FXAA
};

// Draw with `code` in place of the game's pixel shader with this hash. With `when`, only while it is true, which may change
// at any time. Call before the device is made.
void replace(DWORD hash, const DWORD* code, const bool* when = nullptr);

Kind vertexKind(); // of what the game has selected
Kind pixelKind();
void rebindPixelShader(IDirect3DDevice9* dev); // after drawing something with another one

// ---- Pictures

enum class View { None, Luminance };

struct Wants {
    bool own = false;                 // our own back buffer and pictures even where the game's would do
    D3DFORMAT format = D3DFMT_UNKNOWN; // of those; unknown is the game's own
    View view = View::None;
    const hdr::Levels* hdr = nullptr; // HDR10, with these levels, which may change at any time. Needs `own` and a float format
    bool gameCurve = false;           // for tests: HDR10, but with the game's own brightness curve
};

// Sizes: what the game draws at, and the window. Ours are needed when these differ, or when asked for.
void create(IDirect3DDevice9* dev, D3DFORMAT screenFormat, UINT drawW, UINT drawH, UINT realW, UINT realH, const Wants& wants);
void release(); // before a reset
// From now on. Works between frames: the game asks for the back buffer again after each.
void want(IDirect3DDevice9* dev, const Wants& wants);

IDirect3DSurface9* backBuffer(); // ours, or null when the game draws straight to the screen's

// Around the game's composite, FXAA and lens water draws: gives them our pictures to draw to and read from.
bool swaps(); // whether there's anything to do
void beforeDraw(IDirect3DDevice9* dev);
void afterDraw(IDirect3DDevice9* dev);

void lastPass(IDirect3DDevice9* dev, IDirect3DSurface9* screen); // before Present
// With HDR: the finished picture as an ordinary 8-bit one, for screenshots, since the screen's own is no use for that.
IDirect3DSurface9* plainPicture(IDirect3DDevice9* dev);

// Takes over the shader and back buffer functions of a new device. `patch` writes one entry of its function table.
void attach(IDirect3DDevice9* dev, void (*patch)(void** at, void* to), Log log);

} // namespace frame
