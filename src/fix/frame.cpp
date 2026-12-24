#include <initguid.h> // IID_IDirect3DTexture9

#include "frame.h"
#include "hdr.h"
#include "shaders.h"

#include <math.h>
#include <algorithm>
#include <initializer_list>
#include <type_traits>

namespace frame {

Raw raw;

namespace {

Log g_log;

// ---------------------------------------------------------------- shader table

struct Row {
    DWORD hash;
    Kind kind;
    const DWORD* code;          // ours, if any
    const bool* when;           // null: always
    IDirect3DPixelShader9* made;
    bool tried;
};
Row g_rows[32] = {
    {0xf0dc11bd, Kind::Interface}, {0x169508a1, Kind::Interface},
    {0x01e24cdd, Kind::OcclusionDepth}, {0x3288e0a6, Kind::Occlusion},
    {0x989f22ac, Kind::Composite}, {0xa304bd82, Kind::Composite}, // the second with the game's motion blur
    {0xbde7ec92, Kind::Fxaa}, {0x364af9c2, Kind::Fxaa}, // the second takes its place when antialiasing is off
    {0x9317db1d, Kind::LensWater}, {0xa1974c57, Kind::LensWater}, // the second not seen in use
    {0x144ff81b, Kind::Portal},
};
int g_rowCount = 11;

Row* rowOf(DWORD hash) {
    for (int i = 0; i < g_rowCount; i++)
        if (g_rows[i].hash == hash) return &g_rows[i];
    return nullptr;
}

// The game's shaders that have a row, by address. Written while loading, maybe on another thread, and read on every bind
// without a lock: an entry's row is set before its address, and entries never move.
constexpr UINT kSlots = 1024;
struct Slot { void* volatile shader; Row* volatile row; } g_slots[kSlots];
SRWLOCK g_lock = SRWLOCK_INIT;

UINT slotOf(const void* shader) { return (reinterpret_cast<DWORD>(shader) >> 4) * 2654435761u >> 22; }

Row* find(const void* shader) {
    if (!shader) return nullptr;
    for (UINT i = slotOf(shader), n = 0; n < kSlots; n++, i = (i + 1) % kSlots) {
        const void* at = g_slots[i].shader;
        if (at == shader) return g_slots[i].row;
        if (!at) return nullptr;
    }
    return nullptr;
}

// A new shader can have the address of one the game has thrown away, so those without a row matter too.
void keep(void* shader, Row* row) {
    for (UINT i = slotOf(shader), n = 0; n < kSlots; n++, i = (i + 1) % kSlots) {
        if (g_slots[i].shader == shader) {
            g_slots[i].row = row;
            return;
        }
        if (g_slots[i].shader) continue;
        if (!row) return;
        g_slots[i].row = row;
        MemoryBarrier();
        g_slots[i].shader = shader;
        return;
    }
    if (row) g_log("shader table full: %08lx left as it is", row->hash);
}

template <class S> DWORD hashOf(S* s) {
    static BYTE code[65536]; // under g_lock
    UINT n = 0;
    DWORD h = 2166136261u;
    if (FAILED(s->GetFunction(nullptr, &n)) || n > sizeof code || FAILED(s->GetFunction(code, &n))) return 0;
    for (UINT i = 0; i < n; i++) h = (h ^ code[i]) * 16777619u;
    return h;
}

Wants g_wants;
IDirect3DPixelShader9* g_ps; // the game's
Row *g_psRow, *g_vsRow;
bool g_curve; // HDR's own final composite
bool g_clamp; // HDR, and the interface is being drawn: its shaders count on an 8-bit screen to cut off what is too bright

IDirect3DPixelShader9* bound() {
    const Row* r = g_psRow;
    return r && r->made && (!r->when || *r->when) ? r->made : g_ps;
}

HRESULT STDMETHODCALLTYPE CreateVertexShader(IDirect3DDevice9* dev, const DWORD* code, IDirect3DVertexShader9** out) {
    const HRESULT hr = raw.CreateVertexShader(dev, code, out);
    if (FAILED(hr) || !out) return hr;
    AcquireSRWLockExclusive(&g_lock);
    keep(*out, rowOf(hashOf(*out)));
    ReleaseSRWLockExclusive(&g_lock);
    return hr;
}

HRESULT STDMETHODCALLTYPE SetVertexShader(IDirect3DDevice9* dev, IDirect3DVertexShader9* s) {
    g_vsRow = find(s);
    const bool clamp = g_wants.hdr && g_vsRow && g_vsRow->kind == Kind::Interface;
    if (clamp != g_clamp) {
        g_clamp = clamp;
        if (g_psRow && g_psRow->when == &g_clamp) raw.SetPixelShader(dev, bound());
    }
    return raw.SetVertexShader(dev, s);
}

HRESULT STDMETHODCALLTYPE CreatePixelShader(IDirect3DDevice9* dev, const DWORD* code, IDirect3DPixelShader9** out) {
    const HRESULT hr = raw.CreatePixelShader(dev, code, out);
    if (FAILED(hr) || !out) return hr;
    AcquireSRWLockExclusive(&g_lock);
    Row* r = rowOf(hashOf(*out));
    if (r && r->code && !r->tried) {
        r->tried = true;
        const HRESULT made = raw.CreatePixelShader(dev, r->code, &r->made);
        g_log("shader %08lx replaced: %08lx", r->hash, made);
        if (FAILED(made)) r->made = nullptr;
    }
    keep(*out, r);
    ReleaseSRWLockExclusive(&g_lock);
    return hr;
}

HRESULT STDMETHODCALLTYPE SetPixelShader(IDirect3DDevice9* dev, IDirect3DPixelShader9* s) {
    g_ps = s;
    g_psRow = find(s);
    return raw.SetPixelShader(dev, bound());
}

// ---------------------------------------------------------------- pictures

struct Picture {
    IDirect3DTexture9* texture;
    IDirect3DSurface9* surface;
    HRESULT make(IDirect3DDevice9* dev, UINT w, UINT h, D3DFORMAT f) {
        const HRESULT hr = dev->CreateTexture(w, h, 1, D3DUSAGE_RENDERTARGET, f, D3DPOOL_DEFAULT, &texture, nullptr);
        if (FAILED(hr)) texture = nullptr;
        else texture->GetSurfaceLevel(0, &surface);
        return hr;
    }
    void free() {
        drop(surface);
        drop(texture);
    }
};

UINT g_drawW, g_drawH, g_realW, g_realH;
D3DFORMAT g_screenFormat;

Picture g_back;
Picture g_exposure; // 1 x 1
IDirect3DPixelShader9 *g_box, *g_viewShader, *g_exposureShader;
// HDR
Picture g_before; // the back buffer after the finishing steps, before the interface; black where there were none
bool g_beforeUsed;
Picture g_plain;  // 8-bit, for screenshots
IDirect3DPixelShader9 *g_out, *g_test, *g_measure, *g_measure2;
Picture g_steps[6]; // for the brightness view: average and highest, each an eighth of the one before, down to 1 x 1
int g_stepCount;
IDirect3DSurface9* g_read[3]; // the last of those on its way back, a few frames late
UINT g_readAt;
float g_measured[2];
IDirect3DStateBlock9* g_saved;

// The game's finished pictures and ours that stand in for them, each at the game's size: in split-screen every player's
// view has a set of its own.
struct Own {
    const void* game; // only compared, never used
    UINT w, h, used;  // the last frame it was drawn to
    Picture ours;
} g_own[16];
UINT g_frame = 1;
constexpr UINT kKeep = 3600; // frames an unused one is kept: the lens water's comes and goes

Own* ownFor(IDirect3DDevice9* dev, const void* game, UINT w, UINT h) {
    Own* at = nullptr;
    for (Own& o : g_own)
        if (o.game == game) at = &o;
    if (!at)
        for (Own& o : g_own)
            if (!at || o.used < at->used) at = &o;
    if (at->game != game || at->w != w || at->h != h) {
        if (at->used == g_frame) return nullptr; // more than there's room for
        at->ours.free();
        *at = {game, w, h};
        const HRESULT hr = at->ours.make(dev, w, h, g_wants.format == D3DFMT_UNKNOWN ? D3DFMT_A8R8G8B8 : g_wants.format);
        g_log("own picture %ux%u: %08lx", w, h, hr);
    }
    if (!at->ours.surface) return nullptr;
    at->used = g_frame;
    return at;
}

// Draws over all of `to` with one of our shaders, then puts everything back.
void pass(IDirect3DDevice9* dev, IDirect3DSurface9* to, IDirect3DPixelShader9* shader, std::initializer_list<IDirect3DTexture9*> from,
          const float (&c)[16], bool inScene, const RECT* part = nullptr) {
    IDirect3DSurface9 *rt[4] = {}, *ds = nullptr;
    for (int i = 0; i < 4; i++) dev->GetRenderTarget(i, &rt[i]);
    dev->GetDepthStencilSurface(&ds);
    g_saved->Capture();
    D3DSURFACE_DESC d;
    to->GetDesc(&d);

    if (!inScene) dev->BeginScene();
    dev->SetRenderTarget(0, to);
    for (int i = 1; i < 4; i++) dev->SetRenderTarget(i, nullptr);
    dev->SetDepthStencilSurface(nullptr);
    const struct { D3DRENDERSTATETYPE s; DWORD v; } rs[] = {
        {D3DRS_ZENABLE, 0}, {D3DRS_ALPHABLENDENABLE, 0}, {D3DRS_ALPHATESTENABLE, 0}, {D3DRS_STENCILENABLE, 0},
        {D3DRS_SCISSORTESTENABLE, 0}, {D3DRS_CULLMODE, D3DCULL_NONE}, {D3DRS_COLORWRITEENABLE, 15},
        {D3DRS_SRGBWRITEENABLE, 0}, {D3DRS_FILLMODE, D3DFILL_SOLID}, {D3DRS_CLIPPLANEENABLE, 0}};
    for (auto& r : rs) dev->SetRenderState(r.s, r.v);
    const struct { D3DSAMPLERSTATETYPE s; DWORD v; } ss[] = {
        {D3DSAMP_MINFILTER, D3DTEXF_POINT}, {D3DSAMP_MAGFILTER, D3DTEXF_POINT}, {D3DSAMP_MIPFILTER, D3DTEXF_NONE},
        {D3DSAMP_ADDRESSU, D3DTADDRESS_CLAMP}, {D3DSAMP_ADDRESSV, D3DTADDRESS_CLAMP}, {D3DSAMP_SRGBTEXTURE, 0}};
    DWORD n = 0;
    for (IDirect3DTexture9* t : from) {
        raw.SetTexture(dev, n, t);
        for (auto& s : ss) raw.SetSamplerState(dev, n, s.s, s.v);
        n++;
    }
    raw.SetVertexShader(dev, nullptr);
    raw.SetPixelShader(dev, shader);
    dev->SetPixelShaderConstantF(0, c, 4);
    const RECT r = part ? *part : RECT{0, 0, LONG(d.Width), LONG(d.Height)};
    const float x0 = r.left - .5f, y0 = r.top - .5f, x1 = r.right - .5f, y1 = r.bottom - .5f;
    const struct V { float x, y, z, rhw, u, v; } q[4] = {{x0, y0, 0, 1, 0, 0}, {x1, y0, 0, 1, 1, 0}, {x0, y1, 0, 1, 0, 1}, {x1, y1, 0, 1, 1, 1}};
    dev->SetFVF(D3DFVF_XYZRHW | D3DFVF_TEX1);
    dev->DrawPrimitiveUP(D3DPT_TRIANGLESTRIP, 2, q, sizeof(V));
    if (!inScene) dev->EndScene();

    for (int i = 0; i < 4; i++) {
        if (i || rt[0]) dev->SetRenderTarget(i, rt[i]);
        drop(rt[i]);
    }
    dev->SetDepthStencilSurface(ds);
    drop(ds);
    g_saved->Apply();
}

// ---------------------------------------------------------------- swapping ours in

struct Swapped {
    IDirect3DSurface9* target; // the game's
    D3DVIEWPORT9 view;
    RECT clip;
    int stage = -1; // the texture that was changed
    IDirect3DBaseTexture9* texture;
    bool curve;     // HDR's constants are in place of these
    float constants[8];
    bool finishes;  // draws the finished scene to the back buffer
} g_swapped;
constexpr UINT kCurveAt = 216; // hdr_curve.hlsl, hdr_portal.hlsl

void drawTo(IDirect3DDevice9* dev, IDirect3DSurface9* target) { // setting a target resets both of these
    D3DVIEWPORT9 view;
    RECT clip;
    dev->GetViewport(&view);
    dev->GetScissorRect(&clip);
    dev->SetRenderTarget(0, target);
    dev->SetViewport(&view);
    dev->SetScissorRect(&clip);
}

// If the game is drawing to a picture of its own, draw to ours instead.
void takeTarget(IDirect3DDevice9* dev) {
    IDirect3DSurface9* t = nullptr;
    IDirect3DTexture9* of = nullptr;
    if (FAILED(dev->GetRenderTarget(0, &t))) return;
    const Own* o = nullptr;
    g_swapped.finishes = t == g_back.surface;
    if (t != g_back.surface && SUCCEEDED(t->GetContainer(IID_IDirect3DTexture9, reinterpret_cast<void**>(&of)))) {
        D3DSURFACE_DESC d;
        t->GetDesc(&d);
        o = ownFor(dev, of, d.Width, d.Height);
        drop(of);
    }
    if (!o) {
        drop(t);
        return;
    }
    drawTo(dev, o->ours.surface);
    g_swapped.target = t; // released in afterDraw
}

// If the game reads one of those this frame, let it read ours.
bool takeTexture(IDirect3DDevice9* dev) {
    for (DWORD i = 0; i < 8; i++) {
        IDirect3DBaseTexture9* t = nullptr;
        dev->GetTexture(i, &t);
        if (!t) continue;
        for (const Own& o : g_own) {
            if (o.game != t || o.used != g_frame) continue;
            raw.SetTexture(dev, i, o.ours.texture);
            g_swapped.stage = i;
            g_swapped.texture = t; // released in afterDraw
            return true;
        }
        drop(t);
    }
    return false;
}

// ---------------------------------------------------------------- back buffer

HRESULT STDMETHODCALLTYPE GetBackBuffer(IDirect3DDevice9* dev, UINT chain, UINT i, D3DBACKBUFFER_TYPE t, IDirect3DSurface9** out) {
    if (!g_back.surface || chain || i) return raw.GetBackBuffer(dev, chain, i, t, out);
    g_back.surface->AddRef();
    *out = g_back.surface;
    return D3D_OK;
}

void buildHdr(IDirect3DDevice9* dev) {
    const HRESULT a = g_before.make(dev, g_drawW, g_drawH, g_wants.format), b = raw.CreatePixelShader(dev, g_wants.view == View::None ? kHdrOut : kHdrView, &g_out);
    g_log("HDR: %08lx %08lx", a, b);
    if (!g_before.surface || !g_out) {
        release();
        return;
    }
    dev->ColorFill(g_before.surface, nullptr, 0);
    g_curve = !g_wants.gameCurve;
    if (g_wants.view == View::None) return;
    HRESULT c = raw.CreatePixelShader(dev, kHdrMeasure, &g_measure), d = raw.CreatePixelShader(dev, kHdrMeasure2, &g_measure2);
    UINT w = g_drawW, h = g_drawH;
    while ((w > 1 || h > 1) && g_stepCount < 6 && SUCCEEDED(c)) {
        w = (w + 7) / 8;
        h = (h + 7) / 8;
        c = g_steps[g_stepCount++].make(dev, w, h, D3DFMT_A16B16G16R16F);
    }
    for (auto& s : g_read)
        if (FAILED(dev->CreateOffscreenPlainSurface(1, 1, D3DFMT_A16B16G16R16F, D3DPOOL_SYSTEMMEM, &s, nullptr))) s = nullptr;
    g_log("brightness view: %08lx %08lx", c, d);
    if (FAILED(c) || FAILED(d)) g_stepCount = 0;
}

void build(IDirect3DDevice9* dev) {
    const bool scaled = g_drawW != g_realW || g_drawH != g_realH, view = g_wants.view != View::None;
    if (!scaled && !g_wants.own && !view) return;
    D3DFORMAT f = g_wants.format;
    if (f == D3DFMT_UNKNOWN) f = g_screenFormat;
    if (f == D3DFMT_X8R8G8B8 || f == D3DFMT_UNKNOWN) f = D3DFMT_A8R8G8B8;
    const HRESULT a = g_back.make(dev, g_drawW, g_drawH, f), b = raw.CreatePixelShader(dev, kBoxShader, &g_box), c = dev->CreateStateBlock(D3DSBT_ALL, &g_saved);
    g_log("own back buffer %ux%u format %d: target %08lx shader %08lx state %08lx", g_drawW, g_drawH, f, a, b, c);
    if (!g_back.surface || !g_box || !g_saved) { // it could never reach the screen
        release();
        return;
    }
    if (view && !g_wants.hdr) {
        const HRESULT d = raw.CreatePixelShader(dev, kView, &g_viewShader), e = raw.CreatePixelShader(dev, kExposure, &g_exposureShader),
                      x = g_exposure.make(dev, 1, 1, D3DFMT_R32F);
        g_log("debug view: %08lx %08lx %08lx", d, e, x);
    }
    if (g_wants.hdr) buildHdr(dev);
}

} // namespace

// ---------------------------------------------------------------- shaders, for the rest of the fix

void replace(DWORD hash, const DWORD* code, const bool* when) {
    Row* r = rowOf(hash);
    if (!r) {
        if (g_rowCount == int(sizeof g_rows / sizeof *g_rows)) return;
        r = &g_rows[g_rowCount++];
        *r = {hash};
    }
    r->code = code;
    r->when = when;
}

Kind vertexKind() { return g_vsRow ? g_vsRow->kind : Kind::Other; }
Kind pixelKind() { return g_psRow ? g_psRow->kind : Kind::Other; }
void rebindPixelShader(IDirect3DDevice9* dev) { raw.SetPixelShader(dev, bound()); }

// ---------------------------------------------------------------- pictures, for the rest of the fix

void create(IDirect3DDevice9* dev, D3DFORMAT screenFormat, UINT drawW, UINT drawH, UINT realW, UINT realH, const Wants& wants) {
    g_screenFormat = screenFormat;
    g_drawW = drawW;
    g_drawH = drawH;
    g_realW = realW;
    g_realH = realH;
    g_wants = wants;
    build(dev);
}

void release() {
    afterDraw(nullptr);
    g_back.free();
    g_exposure.free();
    for (Own& o : g_own) {
        o.ours.free();
        o = {};
    }
    drop(g_box);
    drop(g_viewShader);
    drop(g_exposureShader);
    drop(g_saved);
    g_curve = g_beforeUsed = false;
    g_before.free();
    g_plain.free();
    drop(g_out);
    drop(g_test);
    drop(g_measure);
    drop(g_measure2);
    for (auto& p : g_steps) p.free();
    g_stepCount = 0;
    for (auto& s : g_read) drop(s);
    g_measured[0] = g_measured[1] = 0;
    hdr::release();
}

void want(IDirect3DDevice9* dev, const Wants& w) {
    if (w.own == g_wants.own && w.format == g_wants.format && w.view == g_wants.view && w.hdr == g_wants.hdr && w.gameCurve == g_wants.gameCurve) return;
    release();
    g_wants = w;
    build(dev);
}

IDirect3DSurface9* backBuffer() { return g_back.surface; }

bool swaps() {
    const Kind k = pixelKind();
    return k >= Kind::Composite && g_back.surface && (g_wants.own || (k == Kind::Composite && g_exposure.surface));
}

void beforeDraw(IDirect3DDevice9* dev) {
    const Kind k = pixelKind();
    if (k == Kind::Composite && g_exposure.surface && g_exposureShader) {
        IDirect3DBaseTexture9* bloom = nullptr;
        dev->GetTexture(1, &bloom);
        if (bloom && bloom->GetType() == D3DRTYPE_TEXTURE) pass(dev, g_exposure.surface, g_exposureShader, {static_cast<IDirect3DTexture9*>(bloom)}, {}, true);
        drop(bloom);
    }
    if ((k == Kind::Composite || k == Kind::Portal) && g_curve) {
        float game[12][4], ours[8] = {0, 0, 0, g_wants.hdr->scene / g_wants.hdr->menus};
        dev->GetPixelShaderConstantF(kCurveAt, g_swapped.constants, 2);
        if (k == Kind::Composite) {
            dev->GetPixelShaderConstantF(37, game[0], 12);
            hdr::curve(game, *g_wants.hdr, ours);
        }
        dev->SetPixelShaderConstantF(kCurveAt, ours, 2);
        g_swapped.curve = true;
    }
    if (!g_wants.own) return;
    if (k != Kind::Composite && !takeTexture(dev)) return;
    takeTarget(dev);
}

void afterDraw(IDirect3DDevice9* dev) {
    if (g_swapped.target && dev) drawTo(dev, g_swapped.target);
    if (g_swapped.stage >= 0 && dev) raw.SetTexture(dev, g_swapped.stage, g_swapped.texture);
    if (g_swapped.curve && dev) dev->SetPixelShaderConstantF(kCurveAt, g_swapped.constants, 2);
    if (g_swapped.finishes && g_before.surface && dev) { // one player's part of the screen, in split-screen
        D3DVIEWPORT9 v;
        dev->GetViewport(&v);
        const RECT part = {LONG(v.X), LONG(v.Y), LONG(v.X + v.Width), LONG(v.Y + v.Height)};
        dev->StretchRect(g_back.surface, &part, g_before.surface, &part, D3DTEXF_NONE);
        g_beforeUsed = true;
    }
    g_swapped.curve = g_swapped.finishes = false;
    drop(g_swapped.target);
    drop(g_swapped.texture);
    g_swapped.stage = -1;
}

void hdrPass(IDirect3DDevice9* dev, IDirect3DSurface9* screen) {
    const hdr::Levels& l = *g_wants.hdr;
    const float w = float(g_realW), h = float(g_realH), W = float(g_drawW), H = float(g_drawH);
    if (!g_stepCount) {
        pass(dev, screen, g_out, {g_back.texture, g_before.texture}, {W, H, 1 / W, 1 / H, W / w, H / h, l.menus, l.peak, l.scene, w, h}, false);
        return;
    }
    IDirect3DTexture9* from = g_back.texture;
    float fw = W, fh = H;
    for (int i = 0; i < g_stepCount; i++) {
        D3DSURFACE_DESC d;
        g_steps[i].surface->GetDesc(&d);
        pass(dev, g_steps[i].surface, i ? g_measure2 : g_measure, {from, g_before.texture}, {fw, fh, 1 / fw, 1 / fh, 1, 1, l.menus, l.peak, l.scene, float(d.Width), float(d.Height)}, false);
        from = g_steps[i].texture;
        fw = float(d.Width);
        fh = float(d.Height);
    }
    // The one written longest ago is read first, and never waited for.
    IDirect3DSurface9* s = g_read[g_readAt];
    D3DLOCKED_RECT r;
    if (s && SUCCEEDED(s->LockRect(&r, nullptr, D3DLOCK_READONLY | D3DLOCK_DONOTWAIT))) {
        for (int i = 0; i < 2; i++) { // half floats
            const WORD v = static_cast<WORD*>(r.pBits)[i];
            g_measured[i] = v & 0x7c00 ? ldexpf(float((v & 0x3ff) | 0x400), (v >> 10 & 31) - 25) : ldexpf(float(v & 0x3ff), -24);
        }
        s->UnlockRect();
        dev->GetRenderTargetData(g_steps[g_stepCount - 1].surface, s);
        g_readAt = (g_readAt + 1) % 3;
    }
    // On the right, clear of the menus' line of help and of the map in a race.
    const float zoom = std::max(1.f, h / 720), pw = floorf(std::min(hdr::kPanelW * zoom, w / 2)), ph = floorf(hdr::kPanelH * zoom);
    IDirect3DTexture9* p = hdr::panel(dev, l, int(pw), int(ph), zoom, g_measured[0], g_measured[1]);
    pass(dev, screen, g_out, {g_back.texture, g_before.texture, p},
         {W, H, 1 / W, 1 / H, W / w, H / h, l.menus, l.peak, l.scene, w, h, 0, floorf(w - 100 * zoom - pw), floorf(h * 0.9f - ph), 1 / pw, 1 / ph}, false);
}

void testPicture(IDirect3DDevice9* dev, IDirect3DSurface9* screen) {
    if (!g_test && FAILED(raw.CreatePixelShader(dev, kHdrTest, &g_test))) return;
    const float h = float(g_realH);
    const LONG half = lroundf(h * hdr::kTestSize / 2), x = g_realW / 2, y = lroundf(h * g_wants.hdr->test);
    const RECT r = {x - half, y - half, x + half, y + half};
    pass(dev, screen, g_test, {}, {0, 0, 0, 0, 0, 0, 0, g_wants.hdr->peak, 0, 2.f * half, 2.f * half}, false, &r);
}

void lastPass(IDirect3DDevice9* dev, IDirect3DSurface9* screen) {
    if (!g_back.surface) return;
    const float w = float(g_realW), h = float(g_realH), W = float(g_drawW), H = float(g_drawH);
    if (g_out) {
        hdrPass(dev, screen);
        if (g_wants.hdr->test) testPicture(dev, screen);
        if (g_beforeUsed) dev->ColorFill(g_before.surface, nullptr, 0);
        g_beforeUsed = false;
    } else if (g_viewShader && g_exposure.texture) pass(dev, screen, g_viewShader, {g_back.texture, g_exposure.texture}, {w, h}, false);
    else pass(dev, screen, g_box, {g_back.texture}, {W, H, 1 / W, 1 / H, W / w, H / h}, false);
    g_frame++;
    for (Own& o : g_own)
        if (o.game && g_frame - o.used > kKeep) {
            o.ours.free();
            o = {};
        }
}

IDirect3DSurface9* plainPicture(IDirect3DDevice9* dev) {
    if (!g_out || (!g_plain.surface && FAILED(g_plain.make(dev, g_realW, g_realH, D3DFMT_A8R8G8B8)))) return nullptr;
    const float w = float(g_realW), h = float(g_realH), W = float(g_drawW), H = float(g_drawH);
    pass(dev, g_plain.surface, g_box, {g_back.texture}, {W, H, 1 / W, 1 / H, W / w, H / h}, false);
    return g_plain.surface;
}

void attach(IDirect3DDevice9* dev, void (*patch)(void** at, void* to), Log log) {
    g_log = log;
    for (DWORD h : {0x989f22acu, 0xa304bd82u}) replace(h, kHdrCurve, &g_curve); // the second without its motion blur
    replace(0x144ff81b, kHdrPortal, &g_curve);
    replace(0xc36a8e5f, kHdrPicture, &g_clamp);
    replace(0xbec7c8a8, kHdrFlat, &g_clamp);
    void** v = *reinterpret_cast<void***>(dev);
    if (v[91] == reinterpret_cast<void*>(CreateVertexShader)) return; // another device of the same kind
    auto own = [&](auto& f, int i) { f = reinterpret_cast<std::remove_reference_t<decltype(f)>>(v[i]); };
    own(raw.GetBackBuffer, 18);
    own(raw.SetTexture, 65);
    own(raw.SetSamplerState, 69);
    own(raw.DrawIndexedUP, 84);
    own(raw.CreateVertexShader, 91);
    own(raw.SetVertexShader, 92);
    own(raw.CreatePixelShader, 106);
    own(raw.SetPixelShader, 107);
    patch(&v[18], reinterpret_cast<void*>(GetBackBuffer));
    patch(&v[91], reinterpret_cast<void*>(CreateVertexShader));
    patch(&v[92], reinterpret_cast<void*>(SetVertexShader));
    patch(&v[106], reinterpret_cast<void*>(CreatePixelShader));
    patch(&v[107], reinterpret_cast<void*>(SetPixelShader));
}

} // namespace frame
