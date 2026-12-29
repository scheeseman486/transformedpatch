#pragma once
// What HDR, antialiasing and the debug views share: a table of the game's shaders and ours, our own back buffer, the last
// pass from it to the screen, and our own pictures between the game's final composite and the back buffer.
// With nothing asked for, the game draws exactly as it would without any of it.
#include <d3d9.h>
#include <cstdint>
#include <initializer_list>
#include <vector>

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
    HRESULT(STDMETHODCALLTYPE* CreateTexture)(IDirect3DDevice9*, UINT, UINT, UINT, DWORD, D3DFORMAT, D3DPOOL, IDirect3DTexture9**, HANDLE*);
    HRESULT(STDMETHODCALLTYPE* SetTexture)(IDirect3DDevice9*, DWORD, IDirect3DBaseTexture9*);
    HRESULT(STDMETHODCALLTYPE* SetSamplerState)(IDirect3DDevice9*, DWORD, D3DSAMPLERSTATETYPE, DWORD);
    HRESULT(STDMETHODCALLTYPE* DrawIndexed)(IDirect3DDevice9*, D3DPRIMITIVETYPE, INT, UINT, UINT, UINT, UINT);
    HRESULT(STDMETHODCALLTYPE* DrawUP)(IDirect3DDevice9*, D3DPRIMITIVETYPE, UINT, const void*, UINT);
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
    ShadowArea,     // vertex: what the next ShadowMask covers, into the stencil
    OcclusionDepth, // pixel, as are the rest
    Occlusion,
    ShadowMask,
    Combine,   // the occlusion and the fog, onto the lit scene
    Quarter,   // the scene at a quarter of the size, for exposure and bloom
    Composite, // the finished scene: exposure, bloom and the brightness curve
    Fxaa,      // or the plain copy in its place when antialiasing is off
    LensWater, // drops running down the lens, after FXAA
    Portal,    // the swirl and flash of a timed teleport, after FXAA
};

// Draw with `code` in place of the game's pixel shader with this hash. With `when`, only while it is true, which may change
// at any time. Call before the device is made.
void replace(DWORD hash, const DWORD* code, const bool* when = nullptr);
// The same with what `change` makes of the game's own, which it gets twice: to read and to change.
void change(DWORD hash, bool (*change)(const DWORD* game, std::vector<uint32_t>& code));

Kind vertexKind(); // of what the game has selected
Kind pixelKind();
void rebindPixelShader(IDirect3DDevice9* dev); // after drawing something with another one

// What the game has selected, and how often it has. When a count is what it was, so is the device's shader.
struct Bound {
    IDirect3DVertexShader9* vertex;
    IDirect3DPixelShader9* pixel;
    UINT vertexTimes, pixelTimes;
};
extern Bound bound;

// ---- Pictures

struct Picture {
    IDirect3DTexture9* texture;
    IDirect3DSurface9* surface;
    HRESULT make(IDirect3DDevice9* dev, UINT w, UINT h, D3DFORMAT f);
    void free();
};

// Draws over all of `to`, or a part, with one of our shaders, then puts everything back. `smooth`: a bit for each texture to
// read filtered. Works while there is a back buffer of our own.
void pass(IDirect3DDevice9* dev, IDirect3DSurface9* to, IDirect3DPixelShader9* shader, std::initializer_list<IDirect3DBaseTexture9*> from,
          const float (&c)[16], bool inScene, const RECT* part = nullptr, DWORD smooth = 0, const float (*more)[16] = nullptr, UINT blocks = 1, // more: c4 to c7, and on from there
          IDirect3DSurface9* depth = nullptr, // the shader's own distances go there, and `to`, which is as large, stays as it is
          DWORD channels = 15);

// While there is one of these, the device is ours: within a scene, without blending. Then everything is as the game had it.
// Works without a back buffer of our own too.
class Ours {
    IDirect3DDevice9* const dev_;
    IDirect3DStateBlock9* const state_;
    IDirect3DSurface9 *rt_[4] = {}, *ds_ = nullptr;

public:
    explicit Ours(IDirect3DDevice9* dev);
    ~Ours();
    explicit operator bool() const { return state_; }
    void to(IDirect3DSurface9* picture, IDirect3DSurface9* depth = nullptr);
    void from(DWORD stage, IDirect3DBaseTexture9* t, bool smooth);
    void draw(const RECT& part, UINT w, UINT h); // with the pixel shader that is set. The picture's size
};

enum class View { None, Luminance, Motion };

struct Wants {
    bool own = false;                 // our own back buffer and pictures even where the game's would do
    D3DFORMAT format = D3DFMT_UNKNOWN; // of those; unknown is the game's own
    View view = View::None;
    bool temporal = false;             // antialiasing over time: no motion blur, and no FXAA on top. Needs `own`
    const hdr::Levels* hdr = nullptr; // HDR, with these levels, which may change at any time. Needs `own` and a float format
    bool gameCurve = false;           // for tests: HDR, but with the game's own brightness curve
    bool fxaa = false;                // with `temporal`: keep FXAA, since nothing else smooths the edges
    bool bare = false;                // keep the picture from before the interface. Needs `own`
};

// Sizes: what the game draws at, and the window. Ours are needed when these differ, or when asked for.
void create(IDirect3DDevice9* dev, D3DFORMAT screenFormat, UINT drawW, UINT drawH, UINT realW, UINT realH, const Wants& wants);
void release(); // before a reset
// From now on. Works between frames: the game asks for the back buffer again after each.
void want(IDirect3DDevice9* dev, const Wants& wants);

const Wants& wants();
IDirect3DTexture9* exposure(); // the game's, 1 x 1, of the last frame. With temporal or the brightness view

IDirect3DSurface9* backBuffer(); // ours, or null when the game draws straight to the screen's
bool sceneThere();               // the finished scene is in it, and only the interface still comes

// Around the game's composite, FXAA and lens water draws: gives them our pictures to draw to and read from.
bool swaps(); // whether there's anything to do
void beforeDraw(IDirect3DDevice9* dev);
void afterDraw(IDirect3DDevice9* dev);

// Before Present. `bare`: gets the same without the interface. Returns whether it did: not in menus, which have no scene.
// `scrgb`: with HDR, in scRGB instead of HDR10.
bool lastPass(IDirect3DDevice9* dev, IDirect3DSurface9* screen, IDirect3DSurface9* bare, bool scrgb);
void toScrgb(IDirect3DDevice9* dev, IDirect3DTexture9* hdr10, IDirect3DSurface9* screen); // a finished picture of the same size
// With HDR: the finished picture as an ordinary 8-bit one, for screenshots, since the screen's own is no use for that.
IDirect3DSurface9* plainPicture(IDirect3DDevice9* dev);

// Takes over the shader and back buffer functions of a new device. `patch` writes one entry of its function table.
void attach(IDirect3DDevice9* dev, void (*patch)(void** at, void* to), Log log);

} // namespace frame
