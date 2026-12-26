#include "overlay.h"

#include "hdr.h"
#include "shaders.h"

namespace overlay {

namespace {

bool g_on, g_ours;
IDirect3DPixelShader9 *g_all, *g_put;
constexpr D3DRENDERSTATETYPE kStates[] = {D3DRS_COLORWRITEENABLE, D3DRS_ALPHABLENDENABLE, D3DRS_SRCBLEND, D3DRS_DESTBLEND, D3DRS_BLENDOP,
                                          D3DRS_SEPARATEALPHABLENDENABLE, D3DRS_SRCBLENDALPHA, D3DRS_DESTBLENDALPHA, D3DRS_BLENDOPALPHA};
constexpr size_t kCount = sizeof kStates / sizeof *kStates;
DWORD g_game[kCount], g_now[kCount];

bool shader(IDirect3DDevice9* dev, IDirect3DPixelShader9*& s, const DWORD* code) { return s || SUCCEEDED(frame::raw.CreatePixelShader(dev, code, &s)); }

} // namespace

DWORD through(DWORD over) {
    switch (over) {
    case D3DBLEND_ONE: case D3DBLEND_ZERO: case D3DBLEND_SRCALPHA: case D3DBLEND_INVSRCALPHA: return over;
    case D3DBLEND_SRCCOLOR: return D3DBLEND_SRCALPHA; // a colour of its own for that isn't possible. Not seen in use
    case D3DBLEND_INVSRCCOLOR: return D3DBLEND_INVSRCALPHA;
    }
    return D3DBLEND_ONE;
}

void want(bool on) { g_on = on; }

void sceneThere(IDirect3DDevice9* dev, const RECT& part) {
    if (g_on && shader(dev, g_all, kOverlayAll)) frame::pass(dev, frame::backBuffer(), g_all, {}, {}, true, &part, 0, nullptr, 1, nullptr, D3DCOLORWRITEENABLE_ALPHA);
}

void start(IDirect3DDevice9* dev) {
    if (!g_on || g_ours || !frame::sceneThere()) return;
    for (size_t i = 0; i < kCount; i++) dev->GetRenderState(kStates[i], &g_game[i]);
    const auto [colour, blends, from, over, how, apart, alphaFrom, alphaOver, alphaHow] = g_game;
    if (!(colour & 7)) return;
    // Without blending, colours have to come out as they would, but the alpha is to be 0 and not the shader's.
    const DWORD now[] = {colour | D3DCOLORWRITEENABLE_ALPHA, 1, blends ? from : D3DBLEND_ONE, blends ? over : D3DBLEND_ZERO, blends ? how : D3DBLENDOP_ADD,
                         1, blends && from == D3DBLEND_DESTCOLOR ? D3DBLEND_DESTALPHA : D3DBLEND_ZERO, blends ? through(over) : D3DBLEND_ZERO, D3DBLENDOP_ADD};
    for (size_t i = 0; i < kCount; i++)
        if ((g_now[i] = now[i]) != g_game[i]) dev->SetRenderState(kStates[i], now[i]);
    g_ours = true;
}

void end(IDirect3DDevice9* dev) {
    if (!g_ours) return;
    for (size_t i = 0; i < kCount; i++)
        if (g_now[i] != g_game[i]) dev->SetRenderState(kStates[i], g_game[i]);
    g_ours = false;
}

bool put(IDirect3DDevice9* dev, IDirect3DTexture9* made, IDirect3DTexture9* screen, IDirect3DTexture9* bare, IDirect3DTexture9* to) {
    IDirect3DSurface9 *out = nullptr, *const back = frame::backBuffer();
    IDirect3DTexture9* shows = nullptr;
    const bool ok = back && shader(dev, g_put, kOverlayPut) && SUCCEEDED(back->GetContainer(IID_IDirect3DTexture9, reinterpret_cast<void**>(&shows))) && SUCCEEDED(to->GetSurfaceLevel(0, &out));
    const hdr::Levels* const l = frame::wants().hdr;
    // Filtered, as the back buffer may be larger than the screen.
    const float levels[16] = {0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 1e9f, 0, 0, l ? l->menus : 0}; // c7: the interface is never eased
    if (ok) frame::pass(dev, out, g_put, {made, screen, bare, shows}, {}, false, nullptr, 1 << 3, &levels);
    frame::drop(shows);
    frame::drop(out);
    return ok;
}

void release() {
    frame::drop(g_all);
    frame::drop(g_put);
}

} // namespace overlay
