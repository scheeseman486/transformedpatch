#include "scaled.h"

#include "motion.h"
#include "shaders.h"
#include "temporal.h"

#include <algorithm>
#include <math.h>
#include <string.h>
#include <utility>

namespace scaled {

namespace {

frame::Log g_log;
float g_share = 1;
bool g_attached, g_on;
UINT g_frame;

constexpr GUID kTheirs = {0x6a4d2c3e, 0x51f7, 0x4b0a, {0x9d, 0x3c, 0x7e, 0x15, 0x88, 0x42, 0xa6, 0x1b}}; // on the game's own targets

struct Pair {
    IDirect3DTexture9* game; // held, so that its address stays its own
    IDirect3DSurface9* surface;
    frame::Picture ours;
    UINT w, h; // of ours
    D3DFORMAT format;
    UINT used;
} g_pairs[64]; // some nine for each view
constexpr UINT kKeep = 600; // frames an unused one is kept

struct Scene {
    bool on;
    UINT W, H, w, h; // the game's size of the view, and ours
    Pair* pairs[24];
    int count;
    Pair* colour; // the one it ends up in
} g_scene;
IDirect3DBaseTexture9* g_bound[16]; // as the game has set them. Only compared
IDirect3DPixelShader9* g_depthUp;
Counts g_counts;

// Shadows, light volumes and the water's soft edge get from clip space to a place in the picture with a constant: half and
// half, and half a pixel of the game's size. These registers hold it now.
struct Offset { UINT at; float v[4]; } g_offsets[8]; // as the game has set it
int g_offsetCount;
DWORD g_hasOffset[7]; // a bit for each register

HRESULT(STDMETHODCALLTYPE* o_SetConstants)(IDirect3DDevice9*, UINT, const float*, UINT);
HRESULT(STDMETHODCALLTYPE* o_StretchRect)(IDirect3DDevice9*, IDirect3DSurface9*, const RECT*, IDirect3DSurface9*, const RECT*, D3DTEXTUREFILTERTYPE);
HRESULT(STDMETHODCALLTYPE* o_SetRenderTarget)(IDirect3DDevice9*, DWORD, IDirect3DSurface9*);
HRESULT(STDMETHODCALLTYPE* o_SetDepth)(IDirect3DDevice9*, IDirect3DSurface9*);
HRESULT(STDMETHODCALLTYPE* o_SetViewport)(IDirect3DDevice9*, const D3DVIEWPORT9*);
HRESULT(STDMETHODCALLTYPE* o_GetViewport)(IDirect3DDevice9*, D3DVIEWPORT9*);
HRESULT(STDMETHODCALLTYPE* o_SetScissor)(IDirect3DDevice9*, const RECT*);
HRESULT(STDMETHODCALLTYPE* o_GetScissor)(IDirect3DDevice9*, RECT*);

// ---- Sizes. A place in the game's picture and the same one in ours. Edges go to edges, and half the size to half.

LONG across(LONG x) { return lroundf(float(x) * g_scene.w / g_scene.W); }
LONG down(LONG y) { return lroundf(float(y) * g_scene.h / g_scene.H); }
LONG acrossBack(LONG x) { return lroundf(float(x) * g_scene.W / g_scene.w); }
LONG downBack(LONG y) { return lroundf(float(y) * g_scene.H / g_scene.h); }

// ---- Constants

bool isOffset(const float* v, float w, float h) { return v[0] == 0.5f && v[1] == -0.5f && fabsf(v[2] - 0.5f - 0.5f / w) < 2e-7f && fabsf(v[3] - 0.5f - 0.5f / h) < 2e-7f; }

void setOffsets(IDirect3DDevice9* dev, bool ours) {
    for (int i = 0; i < g_offsetCount; i++) {
        const Offset& o = g_offsets[i];
        if (!isOffset(o.v, float(g_scene.W), float(g_scene.H))) continue; // of another view
        const float v[4] = {0.5f, -0.5f, 0.5f + 0.5f / g_scene.w, 0.5f + 0.5f / g_scene.h};
        o_SetConstants(dev, o.at, ours ? v : o.v, 1);
    }
}

HRESULT STDMETHODCALLTYPE SetPixelConstants(IDirect3DDevice9* dev, UINT at, const float* v, UINT n) {
    const HRESULT hr = o_SetConstants(dev, at, v, n);
    for (UINT i = 0; i < n && at + i < 224; i++) {
        const UINT r = at + i;
        const float* const c = v + 4 * i;
        const bool half = c[0] == 0.5f && c[1] == -0.5f && c[2] > 0.5f && c[2] < 0.51f && c[3] > 0.5f && c[3] < 0.51f;
        DWORD& bits = g_hasOffset[r / 32];
        if (!half && !(bits >> r % 32 & 1)) continue;
        int k = 0;
        while (k < g_offsetCount && g_offsets[k].at != r) k++;
        if (!half) {
            bits &= ~(1u << r % 32);
            g_offsets[k] = g_offsets[--g_offsetCount];
            continue;
        }
        const bool ours = g_scene.on && isOffset(c, float(g_scene.w), float(g_scene.h)); // the fix puts back what it found
        if (k == g_offsetCount) {
            if (ours || k == sizeof g_offsets / sizeof *g_offsets) continue;
            g_offsets[g_offsetCount++].at = r;
            bits |= 1u << r % 32;
        }
        if (ours) continue;
        memcpy(g_offsets[k].v, c, sizeof g_offsets[k].v);
        if (g_scene.on && isOffset(c, float(g_scene.W), float(g_scene.H))) {
            const float to[4] = {0.5f, -0.5f, 0.5f + 0.5f / g_scene.w, 0.5f + 0.5f / g_scene.h};
            o_SetConstants(dev, r, to, 1);
        }
    }
    return hr;
}

// ---- Pictures

void free(Pair& p) {
    p.ours.free();
    frame::drop(p.surface);
    frame::drop(p.game);
    p = {};
}

bool isDepth(D3DFORMAT f) { return f == D3DFORMAT(MAKEFOURCC('I', 'N', 'T', 'Z')); }

Pair* byGame(const IDirect3DSurface9* s) {
    for (int i = 0; i < g_scene.count; i++)
        if (g_scene.pairs[i]->surface == s) return g_scene.pairs[i];
    return nullptr;
}
Pair* byGame(const IDirect3DBaseTexture9* t) {
    for (int i = 0; i < g_scene.count; i++)
        if (g_scene.pairs[i]->game == t) return g_scene.pairs[i];
    return nullptr;
}
Pair* byOurs(const IDirect3DSurface9* s) {
    for (int i = 0; i < g_scene.count; i++)
        if (g_scene.pairs[i]->ours.surface == s) return g_scene.pairs[i];
    return nullptr;
}
Pair* byOurs(const IDirect3DBaseTexture9* t) {
    for (int i = 0; i < g_scene.count; i++)
        if (g_scene.pairs[i]->ours.texture == t) return g_scene.pairs[i];
    return nullptr;
}

// The game's texture that a target belongs to, for the caller to release. Null for the fix's own and the screen.
IDirect3DTexture9* theirs(IDirect3DSurface9* s) {
    IDirect3DTexture9* t = temporal::textureOf(s);
    BYTE is;
    DWORD n = sizeof is;
    if (t && FAILED(t->GetPrivateData(kTheirs, &is, &n))) frame::drop(t);
    return t;
}

// Ours for one of the game's, made if need be. From then on both stand for each other, also where the game has it bound.
// Null: it isn't one the scene is drawn to.
Pair* join(IDirect3DDevice9* dev, IDirect3DSurface9* s) {
    if (Pair* const p = byGame(s)) return p;
    IDirect3DTexture9* t = theirs(s);
    if (!t) return nullptr;
    D3DSURFACE_DESC d;
    s->GetDesc(&d);
    const bool whole = d.Width == g_scene.W && d.Height == g_scene.H, half = d.Width == g_scene.W / 2 && d.Height == g_scene.H / 2;
    if ((!whole && !half) || g_scene.count == sizeof g_scene.pairs / sizeof *g_scene.pairs) {
        frame::drop(t);
        return nullptr;
    }
    const UINT w = whole ? g_scene.w : g_scene.w / 2, h = whole ? g_scene.h : g_scene.h / 2;
    Pair* at = nullptr;
    for (Pair& p : g_pairs)
        if (p.game == t) at = &p;
    if (!at)
        for (Pair& p : g_pairs)
            if (!at || p.used < at->used) at = &p;
    if (at->game != t || at->w != w || at->h != h) {
        free(*at);
        HRESULT hr;
        if (isDepth(d.Format)) {
            hr = frame::raw.CreateTexture(dev, w, h, 1, D3DUSAGE_DEPTHSTENCIL, d.Format, D3DPOOL_DEFAULT, &at->ours.texture, nullptr);
            if (SUCCEEDED(hr)) at->ours.texture->GetSurfaceLevel(0, &at->ours.surface);
        } else hr = at->ours.make(dev, w, h, d.Format);
        g_log("scene: %ux%u in place of %ux%u, format %lu: %08lx", w, h, d.Width, d.Height, DWORD(d.Format), hr);
        if (FAILED(hr)) {
            at->ours = {};
            frame::drop(t);
            return nullptr;
        }
        (at->game = t)->AddRef();
        (at->surface = s)->AddRef();
        at->w = w;
        at->h = h;
        at->format = d.Format;
    }
    frame::drop(t); // the pair holds it
    at->used = g_frame;
    g_scene.pairs[g_scene.count++] = at;
    for (DWORD i = 0; i < 16; i++)
        if (g_bound[i] == at->game) frame::raw.SetTexture(dev, i, at->ours.texture);
    return at;
}

// A view's solid scene is the only one drawn to three targets, and the third is the last to be set.
void begin(IDirect3DDevice9* dev, IDirect3DSurface9* third) {
    IDirect3DTexture9* t = theirs(third);
    if (!t) return;
    frame::drop(t);
    D3DSURFACE_DESC d;
    third->GetDesc(&d);
    g_scene = {true, d.Width, d.Height, of(d.Width), of(d.Height)};
    for (DWORD i = 0; i < 2; i++) {
        IDirect3DSurface9* s = nullptr;
        dev->GetRenderTarget(i, &s);
        if (Pair* const p = s ? join(dev, s) : nullptr) o_SetRenderTarget(dev, i, p->ours.surface);
        frame::drop(s);
    }
    IDirect3DSurface9* z = nullptr;
    dev->GetDepthStencilSurface(&z);
    if (Pair* const p = z ? join(dev, z) : nullptr) o_SetDepth(dev, p->ours.surface);
    frame::drop(z);
    setOffsets(dev, true);
}

// ---- The device's functions

HRESULT STDMETHODCALLTYPE SetRenderTarget(IDirect3DDevice9* dev, DWORD i, IDirect3DSurface9* s) {
    if (i == 2 && s && g_on && !byOurs(s)) {
        if (g_scene.on) finish(dev, false, 0, 0); // the last view had no end
        begin(dev, s);
    }
    if (g_scene.on && s && !byOurs(s)) {
        if (Pair* const p = join(dev, s)) {
            if (i == 0 && p->format == D3DFMT_A16B16G16R16F) g_scene.colour = p;
            s = p->ours.surface;
        } else if (i == 0) {
            // The scene is over once the game draws to something of another size. What the fix draws to in between is its own.
            IDirect3DTexture9 *t = theirs(s), *any = temporal::textureOf(s);
            const bool over = t || !any;
            frame::drop(t);
            frame::drop(any);
            if (over) {
                motion::endScene(dev);
                finish(dev, false, 0, 0); // if that hasn't
            }
        }
    }
    return o_SetRenderTarget(dev, i, s);
}

HRESULT STDMETHODCALLTYPE SetDepth(IDirect3DDevice9* dev, IDirect3DSurface9* s) {
    if (g_scene.on && s && !byOurs(s))
        if (Pair* const p = join(dev, s)) s = p->ours.surface;
    return o_SetDepth(dev, s);
}

RECT smaller(const RECT& r) { return {across(r.left), down(r.top), across(r.right), down(r.bottom)}; }

HRESULT STDMETHODCALLTYPE SetViewport(IDirect3DDevice9* dev, const D3DVIEWPORT9* v) {
    if (!g_scene.on || !v) return o_SetViewport(dev, v);
    const RECT r = smaller({LONG(v->X), LONG(v->Y), LONG(v->X + v->Width), LONG(v->Y + v->Height)});
    const D3DVIEWPORT9 ours = {DWORD(r.left), DWORD(r.top), DWORD(r.right - r.left), DWORD(r.bottom - r.top), v->MinZ, v->MaxZ};
    return o_SetViewport(dev, &ours);
}
HRESULT STDMETHODCALLTYPE GetViewport(IDirect3DDevice9* dev, D3DVIEWPORT9* v) {
    const HRESULT hr = o_GetViewport(dev, v);
    if (!g_scene.on || FAILED(hr)) return hr;
    const LONG right = acrossBack(v->X + v->Width), bottom = downBack(v->Y + v->Height);
    v->X = acrossBack(v->X);
    v->Y = downBack(v->Y);
    v->Width = right - v->X;
    v->Height = bottom - v->Y;
    return hr;
}
HRESULT STDMETHODCALLTYPE SetScissorRect(IDirect3DDevice9* dev, const RECT* r) {
    if (!g_scene.on || !r) return o_SetScissor(dev, r);
    const RECT ours = smaller(*r);
    return o_SetScissor(dev, &ours);
}
HRESULT STDMETHODCALLTYPE GetScissorRect(IDirect3DDevice9* dev, RECT* r) {
    const HRESULT hr = o_GetScissor(dev, r);
    if (g_scene.on && SUCCEEDED(hr)) *r = {acrossBack(r->left), downBack(r->top), acrossBack(r->right), downBack(r->bottom)};
    return hr;
}

HRESULT STDMETHODCALLTYPE StretchRect(IDirect3DDevice9* dev, IDirect3DSurface9* from, const RECT* a, IDirect3DSurface9* to, const RECT* b, D3DTEXTUREFILTERTYPE f) {
    if (!g_scene.on || !from || !to) return o_StretchRect(dev, from, a, to, b, f);
    Pair *const x = byOurs(from) ? nullptr : join(dev, from), *const y = byOurs(to) ? nullptr : join(dev, to);
    RECT fromArea, toArea;
    if (x && a) fromArea = smaller(*a), a = &fromArea;
    if (y && b) toArea = smaller(*b), b = &toArea;
    if (!x != !y && f == D3DTEXF_NONE) f = D3DTEXF_LINEAR;
    return o_StretchRect(dev, x ? x->ours.surface : from, a, y ? y->ours.surface : to, b, f);
}

} // namespace

void attach(IDirect3DDevice9* dev, const Patch& patch, frame::Log log) {
    g_log = log;
    void** const v = *reinterpret_cast<void***>(dev);
    if (g_share == 1 || v[37] == reinterpret_cast<void*>(SetRenderTarget)) return;
    const auto hook = [&](int i, auto& original, auto ours) {
        original = reinterpret_cast<std::remove_reference_t<decltype(original)>>(v[i]);
        patch.vtable(&v[i], reinterpret_cast<void*>(ours));
    };
    hook(34, o_StretchRect, StretchRect);
    hook(37, o_SetRenderTarget, SetRenderTarget);
    hook(39, o_SetDepth, SetDepth);
    hook(47, o_SetViewport, SetViewport);
    hook(48, o_GetViewport, GetViewport);
    hook(75, o_SetScissor, SetScissorRect);
    hook(76, o_GetScissor, GetScissorRect);
    hook(109, o_SetConstants, SetPixelConstants);
    g_attached = true;
}

void want(float share) { g_share = share; }
float share() { return g_share; }
bool on() { return g_on; }
bool inScene() { return g_scene.on; }
UINT of(UINT full) { return g_share == 1 ? full : std::max(2 * lroundf(full * g_share / 2), 2l); } // even, for what is half the size
float bias() { return g_on ? log2f(g_share) : 0; }
float pixels() { return g_scene.on ? float(g_scene.w) * g_scene.h / (float(g_scene.W) * g_scene.H) : 1; }

void frame(bool on) {
    g_scene.on = false; // cut short: nothing was drawn after it
    g_on = on && g_attached && g_share != 1;
    g_frame++;
    for (Pair& p : g_pairs)
        if (p.game && (!g_on || g_frame - p.used > kKeep)) free(p);
}

void created(IDirect3DTexture9* t, DWORD usage) {
    constexpr BYTE yes = 1;
    if (t && usage & (D3DUSAGE_RENDERTARGET | D3DUSAGE_DEPTHSTENCIL)) t->SetPrivateData(kTheirs, &yes, sizeof yes, 0);
}

IDirect3DBaseTexture9* pick(DWORD stage, IDirect3DBaseTexture9* t) {
    if (!g_attached) return t;
    Pair *const ours = g_scene.on && t ? byOurs(t) : nullptr, *const p = g_scene.on && t && !ours ? byGame(t) : nullptr;
    if (stage < 16) g_bound[stage] = ours ? ours->game : t;
    return p ? p->ours.texture : t;
}

IDirect3DTexture9* game(IDirect3DTexture9* t) {
    Pair* const p = g_scene.on && t ? byOurs(t) : nullptr;
    return p ? p->game : t;
}

const void* corners(const void* v, UINT n, UINT stride, BYTE (&room)[kRoom]) {
    if (!g_scene.on || n != 4 || stride < 16 || n * stride > kRoom) return v;
    memcpy(room, v, n * stride);
    const float by[2] = {float(g_scene.W) / g_scene.w, float(g_scene.H) / g_scene.h};
    for (UINT i = 0; i < n; i++) {
        float* const p = reinterpret_cast<float*>(room + i * stride);
        for (int k = 0; k < 2; k++) {
            const float corner = p[k] < 0 ? -1.f : 1.f, off = p[k] - corner;
            if (!(fabsf(off) < 0.01f)) return v;
            p[k] = corner + off * by[k];
        }
    }
    return room;
}

void size(IDirect3DDevice9*, UINT& w, UINT& h) {
    if (!g_scene.on) return;
    w = g_scene.w;
    h = g_scene.h;
}

void viewport(IDirect3DDevice9* dev, D3DVIEWPORT9* v) {
    if (g_attached) o_GetViewport(dev, v);
    else dev->GetViewport(v);
}

void finish(IDirect3DDevice9* dev, bool enlarged, float x, float y) {
    if (!g_scene.on) return;
    motion::putAway(dev);
    D3DVIEWPORT9 view;
    RECT clip;
    dev->GetViewport(&view);
    dev->GetScissorRect(&clip);
    if (!enlarged && g_scene.colour) o_StretchRect(dev, g_scene.colour->ours.surface, nullptr, g_scene.colour->surface, nullptr, D3DTEXF_LINEAR);
    g_counts.scenes++;
    g_counts.plain += !enlarged;
    // Depth first: a target may not be larger than it.
    Pair* distances = nullptr;
    for (int i = 0; i < g_scene.count; i++)
        if (isDepth(g_scene.pairs[i]->format)) distances = g_scene.pairs[i];
    IDirect3DSurface9 *z = nullptr, *rt[4] = {};
    dev->GetDepthStencilSurface(&z);
    for (DWORD i = 0; i < 4; i++) dev->GetRenderTarget(i, &rt[i]);
    if (Pair* const p = z ? byOurs(z) : nullptr) o_SetDepth(dev, p->surface);
    for (DWORD i = 0; i < 4; i++)
        if (Pair* const p = rt[i] ? byOurs(rt[i]) : nullptr) o_SetRenderTarget(dev, i, p->surface);
    frame::drop(z);
    for (auto*& s : rt) frame::drop(s);
    for (DWORD i = 0; i < 16; i++)
        if (g_bound[i] && byGame(g_bound[i])) frame::raw.SetTexture(dev, i, g_bound[i]);
    setOffsets(dev, false);
    const Scene was = g_scene;
    g_scene.on = false;
    dev->SetViewport(&view);
    dev->SetScissorRect(&clip);
    if (!g_depthUp) g_log("scene: its distances %08lx", frame::raw.CreatePixelShader(dev, kDepthUp, &g_depthUp));
    if (distances && was.colour && g_depthUp) frame::pass(dev, was.colour->surface, g_depthUp, {distances->ours.texture}, {x, y, float(was.w), float(was.h)}, true, nullptr, 0, nullptr, 1, distances->surface);
}

Counts counts() { return std::exchange(g_counts, {}); }

void release() {
    g_scene = {};
    g_on = false;
    memset(g_bound, 0, sizeof g_bound);
    for (Pair& p : g_pairs) free(p);
    frame::drop(g_depthUp);
}

} // namespace scaled
