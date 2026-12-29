#include "motion.h"

#include "motion_shaders.h"
#include "overlay.h"
#include "particles.h"
#include "scaled.h"
#include "slots.h"
#include "temporal.h"
#include "water.h"
#include "wheels.h"

#include <math.h>
#include <string.h>
#include <type_traits>
#include <unordered_map>
#include <vector>

namespace motion {

namespace {

frame::Log g_log;
bool g_installed, g_on;
Counts g_counts;

template <class T> T& at(void* base, UINT offset) { return *reinterpret_cast<T*>(static_cast<BYTE*>(base) + offset); }
DWORD frameNumber() { return *reinterpret_cast<const DWORD*>(0xbc0d54); }

// ---------------------------------------------------------------- the game's shaders and ours

template <class S> struct Shader { // by content, so that a track loaded again finds its own
    S* ours[4];                    // see VertexUse and PixelUse
    bool tried[4];
};
enum VertexUse { Solid, Animated, Moved, Placed }; // Moved: something drawn after antialiasing. Placed: the same with other places
enum PixelUse { Forward, GBuffer, SeeThrough, Layer }; // the second target, the fourth, the second for blended models, and its colour there
using Vertex = Shader<IDirect3DVertexShader9>;
using Pixel = Shader<IDirect3DPixelShader9>;
std::unordered_map<DWORD, Vertex> g_vertexByHash; // addresses of entries stay good
std::unordered_map<DWORD, Pixel> g_pixelByHash;
Slots<Vertex, 14> g_vertex;
Slots<Pixel, 14> g_pixel;
SRWLOCK g_lock = SRWLOCK_INIT;

HRESULT make(IDirect3DDevice9* dev, const std::vector<uint32_t>& code, IDirect3DVertexShader9** out) {
    return frame::raw.CreateVertexShader(dev, reinterpret_cast<const DWORD*>(code.data()), out);
}
HRESULT make(IDirect3DDevice9* dev, const std::vector<uint32_t>& code, IDirect3DPixelShader9** out) {
    return frame::raw.CreatePixelShader(dev, reinterpret_cast<const DWORD*>(code.data()), out);
}

template <class S, class Rewrite> S* ours(IDirect3DDevice9* dev, Shader<S>* entry, S* game, int which, Rewrite rewrite) {
    if (!entry) return nullptr;
    if (!entry->tried[which]) {
        entry->tried[which] = true;
        UINT n = 0;
        game->GetFunction(nullptr, &n);
        std::vector<uint32_t> code(n / 4 + 1), now;
        HRESULT hr = game->GetFunction(code.data(), &n);
        const bool done = SUCCEEDED(hr) && rewrite(code.data(), now);
        if (done) hr = make(dev, now, &entry->ours[which]);
        if (!done || FAILED(hr)) {
            g_log("motion: a %s shader of %u bytes stays as it is (%08lx)", std::is_same_v<S, IDirect3DVertexShader9> ? "vertex" : "pixel", n, hr);
            entry->ours[which] = nullptr;
        }
    }
    return entry->ours[which];
}

// ---------------------------------------------------------------- last frame's matrices

struct Matrix { float m[12]; }; // as the shaders want it: three rows

Matrix rows(const float* world) { // from the game's
    Matrix r;
    for (int i = 0; i < 3; i++)
        for (int k = 0; k < 4; k++) r.m[i * 4 + k] = world[k * 4 + i];
    return r;
}
Matrix times(const Matrix& a, const Matrix& b) { // first b, then a
    Matrix r;
    for (int i = 0; i < 3; i++)
        for (int k = 0; k < 4; k++)
            r.m[i * 4 + k] = a.m[i * 4] * b.m[k] + a.m[i * 4 + 1] * b.m[4 + k] + a.m[i * 4 + 2] * b.m[8 + k] + (k == 3 ? a.m[i * 4 + 3] : 0);
    return r;
}
bool inverse(const Matrix& a, Matrix& r) {
    const float* m = a.m;
    const float x = m[5] * m[10] - m[6] * m[9], y = m[6] * m[8] - m[4] * m[10], z = m[4] * m[9] - m[5] * m[8], d = m[0] * x + m[1] * y + m[2] * z;
    if (!(fabsf(d) > 1e-20f)) return false;
    const float k = 1 / d;
    const float q[9] = {x * k, (m[2] * m[9] - m[1] * m[10]) * k, (m[1] * m[6] - m[2] * m[5]) * k,
                        y * k, (m[0] * m[10] - m[2] * m[8]) * k, (m[2] * m[4] - m[0] * m[6]) * k,
                        z * k, (m[1] * m[8] - m[0] * m[9]) * k, (m[0] * m[5] - m[1] * m[4]) * k};
    for (int i = 0; i < 3; i++) {
        for (int c = 0; c < 3; c++) r.m[i * 4 + c] = q[i * 3 + c];
        r.m[i * 4 + 3] = -(q[i * 3] * m[3] + q[i * 3 + 1] * m[7] + q[i * 3 + 2] * m[11]);
    }
    return true;
}

// Turned by more than 30 degrees. In one frame only wheels and the like do that, and their surface can't be followed from
// one picture to the next: what is seen of it now was out of sight then.
bool spun(const Matrix& now, const Matrix& last) {
    float same = 0, a = 0, b = 0;
    for (int i = 0; i < 12; i++) {
        if (i % 4 == 3) continue;
        same += now.m[i] * last.m[i];
        a += now.m[i] * now.m[i];
        b += last.m[i] * last.m[i];
    }
    return same < sqrtf(a * b) * (1 + 2 * 0.866f) / 3; // the trace of the turn between them
}

struct Key { // the entity itself has model 0
    DWORD entity, model, command, copy, view;
    bool operator==(const Key& o) const { return !memcmp(this, &o, sizeof o); }
};
struct Past {
    Key key;
    DWORD frame, before; // when `now` was drawn, and the time before that
    Matrix now, last;
};
constexpr UINT kPasts = 1 << 14, kReach = 24;
Past* g_pasts; // only last frame's matter, so older ones make room by themselves

// Remembers where something is, and gives what was remembered. Null if there's no room.
Past* remember(const Key& key, const Matrix& world) {
    const DWORD now = frameNumber();
    DWORD h = 2166136261u;
    for (DWORD v : {key.entity >> 4, key.model >> 4, key.command, key.copy, key.view}) h = (h ^ v) * 16777619u;
    h ^= h >> 15;
    Past* room = nullptr;
    for (UINT i = 0; i < kReach; i++) {
        Past& p = g_pasts[(h + i) % kPasts];
        if (p.key == key) {
            if (p.frame == now) return &p;
            p.last = p.now;
            p.before = p.frame;
            p.frame = now;
            p.now = world;
            return &p;
        }
        if (!room && now - p.frame > 1) room = &p;
    }
    if (!room) {
        g_counts.full++;
        return nullptr;
    }
    room->key = key;
    room->frame = now;
    room->before = 0;
    room->now = world;
    return room;
}

// ---------------------------------------------------------------- views

struct View {
    DWORD frame, before;
    float now[15][4], last[15][4]; // c131 to c145: the camera
    float nowhere[12];             // a matrix that puts everything behind last frame's camera
    temporal::Shift shift;         // of the camera in this frame. The matrices above are without it
    DWORD smoothed;                // the frame its antialiasing was last done in
} g_views[4];
int g_view = -1; // the one being drawn

// ---------------------------------------------------------------- the picture

struct Target {
    IDirect3DTexture9* texture;
    IDirect3DSurface9* surface;
    UINT w, h;
} g_targets[4]; // by size: in split-screen every player's view may have its own
Target* g_target;

enum class Scene : BYTE { None, Solid, Forward } g_scene;
bool g_sceneKnown;
bool g_wantMarks, g_shadows, g_marking; // the shadow map: to be marked, being drawn, its colour is open for writing
IDirect3DTexture9* g_marks;
IDirect3DSurface9* g_rt[4]; // what the game has set. Only compared
int g_slot;                 // where ours is bound now: 3, 1, or 0 for nowhere
IDirect3DSurface9* g_waiting; // the game's target from the start of a view's last stage until it is antialiased. Only compared
IDirect3DSurface9* g_smoothed; // the same once it is. Drawn on until the game moves on
IDirect3DTexture9* g_depth; // the distances of the view being drawn
IDirect3DSurface9* g_slotHas; // the picture that is in it. Only compared
DWORD g_slotMask;           // that slot's write mask as the game left it
constexpr D3DRENDERSTATETYPE kMask[4] = {D3DRS_COLORWRITEENABLE, D3DRS_COLORWRITEENABLE1, D3DRS_COLORWRITEENABLE2, D3DRS_COLORWRITEENABLE3};

HRESULT(STDMETHODCALLTYPE* o_SetRenderTarget)(IDirect3DDevice9*, DWORD, IDirect3DSurface9*);

void unbind(IDirect3DDevice9* dev) {
    if (!g_slot) return;
    o_SetRenderTarget(dev, g_slot, nullptr);
    dev->SetRenderState(kMask[g_slot], g_slotMask);
    g_slot = 0;
    g_slotHas = nullptr;
}

void bind(IDirect3DDevice9* dev, int slot, IDirect3DSurface9* what) {
    if (g_slot == slot && g_slotHas == what) return;
    unbind(dev);
    if (FAILED(o_SetRenderTarget(dev, slot, what))) return;
    dev->GetRenderState(kMask[slot], &g_slotMask);
    g_slot = slot;
    g_slotHas = what;
}

HRESULT(STDMETHODCALLTYPE* o_DrawPrimitive)(IDirect3DDevice9*, D3DPRIMITIVETYPE, UINT, UINT);
HRESULT STDMETHODCALLTYPE DrawPrimitive(IDirect3DDevice9* dev, D3DPRIMITIVETYPE t, UINT first, UINT n) {
    Draw vectors(dev);
    const HRESULT hr = o_DrawPrimitive(dev, t, first, n);
    if (vectors.again()) o_DrawPrimitive(dev, t, first, n);
    return hr;
}
HRESULT STDMETHODCALLTYPE DrawUP(IDirect3DDevice9* dev, D3DPRIMITIVETYPE t, UINT n, const void* v, UINT stride) {
    Draw vectors(dev);
    const HRESULT hr = frame::raw.DrawUP(dev, t, n, v, stride);
    if (vectors.again()) frame::raw.DrawUP(dev, t, n, v, stride);
    return hr;
}

void smooth(IDirect3DDevice9* dev);
// A view without a single particle is antialiased when the game is done with its picture.
void endOfScene(IDirect3DDevice9* dev) {
    if (g_waiting && g_waiting == g_rt[0]) smooth(dev);
}

HRESULT(STDMETHODCALLTYPE* o_StretchRect)(IDirect3DDevice9*, IDirect3DSurface9*, const RECT*, IDirect3DSurface9*, const RECT*, D3DTEXTUREFILTERTYPE);
HRESULT STDMETHODCALLTYPE StretchRect(IDirect3DDevice9* dev, IDirect3DSurface9* from, const RECT* a, IDirect3DSurface9* to, const RECT* b, D3DTEXTUREFILTERTYPE f) {
    if (from == g_waiting) endOfScene(dev);
    return o_StretchRect(dev, from, a, to, b, f);
}

HRESULT STDMETHODCALLTYPE SetRenderTarget(IDirect3DDevice9* dev, DWORD i, IDirect3DSurface9* s) {
    if (i == 0 && s != g_rt[0]) {
        endOfScene(dev);
        DWORD colour = 0;
        if (g_marking) dev->GetRenderState(D3DRS_COLORWRITEENABLE, &colour);
        if (colour == D3DCOLORWRITEENABLE_ALPHA) dev->SetRenderState(D3DRS_COLORWRITEENABLE, 0); // or the game has set its own by now, as in the menus
        g_marking = false;
    }
    for (const Target& t : g_targets)
        if (s && (s == t.surface || (i && s == g_slotHas))) s = nullptr; // someone puts back what they found. Ours comes back by itself
    if (g_slot && (i == 0 || i == 2 || int(i) == g_slot)) unbind(dev);
    const HRESULT hr = o_SetRenderTarget(dev, i, s);
    if (i < 4 && SUCCEEDED(hr) && g_rt[i] != s) {
        g_rt[i] = s;
        g_sceneKnown = false;
        if (i == 2 && !s) g_scene = Scene::None; // the end of a view's solid scene
    }
    return hr;
}

Target* targetFor(IDirect3DDevice9* dev, UINT w, UINT h) {
    for (Target& t : g_targets) {
        if (t.surface && t.w == w && t.h == h) return &t;
        if (t.texture) continue;
        const HRESULT hr = frame::raw.CreateTexture(dev, w, h, 1, D3DUSAGE_RENDERTARGET, D3DFMT_G16R16F, D3DPOOL_DEFAULT, &t.texture, nullptr);
        g_log("motion: %ux%u picture %08lx", w, h, hr);
        if (FAILED(hr)) return nullptr;
        t.texture->GetSurfaceLevel(0, &t.surface);
        t.w = w;
        t.h = h;
        return &t;
    }
    return nullptr;
}

// Which part of the frame the game is in, from its targets. The solid scene is the only one with a third.
void lookAtTargets(IDirect3DDevice9* dev) {
    const Scene was = g_scene;
    g_scene = Scene::None;
    g_shadows = false;
    D3DSURFACE_DESC d;
    if (!g_rt[0] || FAILED(g_rt[0]->GetDesc(&d))) return;
    if (g_wantMarks && d.Width >= 1024 && d.Height >= 2 * d.Width && d.Format == D3DFMT_A8R8G8B8 && !g_rt[1]) {
        frame::drop(g_marks);
        g_marks = temporal::textureOf(g_rt[0]);
        g_shadows = g_marks;
        static bool said;
        if (!said) g_log("motion: marks in the shadow map: %s", g_marks ? "ok" : "not possible");
        said = true;
        return;
    }
    if (g_rt[2]) {
        if (was == Scene::Solid && g_target && g_target->w == d.Width && g_target->h == d.Height) {
            g_scene = was;
            return;
        }
        g_target = targetFor(dev, d.Width, d.Height);
        if (!g_target) return;
        g_scene = Scene::Solid;
        g_view = -1; // see startView
    } else if (g_target && d.Format == D3DFMT_A16B16G16R16F && ((d.Width == g_target->w && d.Height == g_target->h) || g_rt[0] == g_smoothed)) g_scene = Scene::Forward; // or enlarged (scaled.h)
}

void findScene(IDirect3DDevice9* dev) {
    g_sceneKnown = true;
    lookAtTargets(dev);
    const bool late = g_scene == Scene::Forward && g_rt[0] == g_smoothed && g_view >= 0 && g_views[g_view].smoothed == frameNumber();
    temporal::mipBias(dev, g_scene != Scene::None && !late);
}

// ---------------------------------------------------------------- what the game's model function is drawing

struct Batch {
    BYTE* const* entities;
    UINT count;
    BYTE* one; // a single entity, drawn by itself
} g_batch;
struct {
    BYTE *model, *context;
    bool skinned, instanced;
    IDirect3DVertexBuffer9* lastVertices;
    UINT stride;
} g_model;
bool g_in;
const float* g_world; // the matrix the game has just set
struct Copy { WORD entity, number; };
std::vector<Copy> g_copies; // what each record is a copy of, during one of the two repeat commands
struct Written { DWORD frame, before; }; // when an animated mesh's vertices were
std::unordered_map<DWORD, Written> g_written;

using Command = void(__thiscall*)(void* model, void* renderer, BYTE* context);
Command o_Draw, o_Repeat, o_RepeatOne, o_Vertices;

BYTE* entityOf(const float* world, WORD& number) {
    BYTE* const records = at<BYTE*>(g_model.context, 0xe8);
    const UINT i = (reinterpret_cast<const BYTE*>(world) - 0x90 - records) / 0x110;
    Copy c = {WORD(i), 0};
    if (records != at<BYTE*>(g_model.context, 0xc8)) c = i < g_copies.size() ? g_copies[i] : Copy{0xffff, 0};
    number = c.number;
    return g_batch.one ? g_batch.one : g_batch.entities && c.entity < g_batch.count ? g_batch.entities[c.entity] : nullptr;
}

const float* lastWorld(const float* world) {
    const View& v = g_views[g_view];
    WORD number;
    BYTE* const entity = entityOf(world, number);
    if (!entity) return v.nowhere;
    const DWORD command = at<BYTE*>(g_model.context, 0xd0) - at<BYTE*>(g_model.context, 0xcc);
    const DWORD now = frameNumber(), e = reinterpret_cast<DWORD>(entity);
    Past* const part = remember({e, reinterpret_cast<DWORD>(g_model.model), command, number, DWORD(g_view)}, rows(world));
    static Matrix guess;
    if (v.before != v.frame - 1) return (guess = rows(world)).m; // a new view has nothing to compare with: no motion at all
    if (g_model.skinned && !g_model.lastVertices) {
        g_counts.none++;
        return v.nowhere;
    }
    if (part && part->before == now - 1) {
        (memcmp(&part->last, &part->now, sizeof part->now) ? g_counts.moved : g_counts.still)++;
        if (!spun(part->now, part->last)) return part->last.m;
        guess = part->now; // it goes with its axle
        for (int i = 3; i < 12; i += 4) guess.m[i] = part->last.m[i];
        return guess.m;
    }
    // Not drawn last frame: another level of detail, or a part that was out of sight. It moved with its entity.
    Past* const whole = remember({e, 0, 0, 0, DWORD(g_view)}, rows(reinterpret_cast<const float*>(entity + 0x30)));
    if (!part || !whole || whole->before != now - 1) {
        g_counts.none++;
        return v.nowhere;
    }
    g_counts.byEntity++;
    Matrix back;
    if (!memcmp(&whole->last, &whole->now, sizeof back)) return part->now.m;
    if (!inverse(whole->now, back)) return v.nowhere;
    guess = times(whole->last, times(back, part->now));
    return guess.m;
}

// ---------------------------------------------------------------- what moves, in the shadow map

// The game keeps a colour target under its shadow map and never writes to it. Casters that stand still now leave their opacity
// in its alpha, which is over a half; those that move leave their number, out of 255. See shadow.hlsl.
constexpr DWORD kShadows = 8; // in place of a view
struct { DWORD frame; UINT count; BYTE* of[kMovers]; Matrix back[kMovers]; } g_movers; // back: from where it is to where it was

int moverNumber() { // of what is being drawn, or 0
    WORD number;
    BYTE* const entity = g_in && g_world ? entityOf(g_world, number) : nullptr;
    if (!entity) return 0;
    const DWORD now = frameNumber();
    if (g_movers.frame != now) g_movers.count = 0;
    g_movers.frame = now;
    for (UINT i = 0; i < g_movers.count; i++)
        if (g_movers.of[i] == entity) return i + 1;
    const Past* const p = remember({reinterpret_cast<DWORD>(entity), 0, 0, 0, kShadows}, rows(reinterpret_cast<const float*>(entity + 0x30)));
    if (!p || p->before != now - 1 || g_movers.count == kMovers) return 0;
    float turned = 0, went = 0;
    for (int i = 0; i < 12; i++) (i % 4 == 3 ? went : turned) += fabsf(p->now.m[i] - p->last.m[i]);
    Matrix back;
    if ((turned < 0.001f && went < 0.005f) || !inverse(p->now, back)) return 0;
    g_movers.of[g_movers.count] = entity;
    g_movers.back[g_movers.count] = times(p->last, back);
    return ++g_movers.count;
}

constexpr D3DRENDERSTATETYPE kMarkStates[] = {D3DRS_ALPHABLENDENABLE, D3DRS_SRCBLEND, D3DRS_DESTBLEND, D3DRS_BLENDOP, D3DRS_SEPARATEALPHABLENDENABLE};
constexpr DWORD kMarkValues[] = {1, D3DBLEND_BLENDFACTOR, D3DBLEND_ZERO, D3DBLENDOP_ADD, 0};
DWORD g_markGame[5];
bool g_markOurs;

void mark(IDirect3DDevice9* dev) {
    DWORD colour = 0;
    dev->GetRenderState(D3DRS_COLORWRITEENABLE, &colour);
    if (colour && !(g_marking && colour == D3DCOLORWRITEENABLE_ALPHA)) return; // the game writes there itself
    if (!colour) dev->SetRenderState(D3DRS_COLORWRITEENABLE, D3DCOLORWRITEENABLE_ALPHA);
    g_marking = true;
    const int n = moverNumber();
    if (!n) return;
    for (int i = 0; i < 5; i++) {
        dev->GetRenderState(kMarkStates[i], &g_markGame[i]);
        dev->SetRenderState(kMarkStates[i], kMarkValues[i]);
    }
    dev->SetRenderState(D3DRS_BLENDFACTOR, DWORD(n) << 24);
    g_markOurs = true;
}

// The camera of a new view, and of the same view one frame ago.
void startView(IDirect3DDevice9* dev) {
    float c[15][4];
    dev->GetVertexShaderConstantF(131, c[0], 15);
    D3DVIEWPORT9 p;
    scaled::viewport(dev, &p);
    const DWORD now = frameNumber();
    const temporal::Shift shift = temporal::shiftOf(c[0]);
    for (int k = 0; k < 4; k++) { // the four rows of the view-projection
        c[7][k] -= shift.x * c[10][k];
        c[8][k] -= shift.y * c[10][k];
    }
    if (g_scene == Scene::Solid) {
        static DWORD frame;
        static int next;
        if (frame != now) next = 0;
        frame = now;
        g_view = next++ % 4;
        View& v = g_views[g_view];
        memcpy(v.last, v.now, sizeof v.last);
        memcpy(v.now, c, sizeof c);
        v.before = v.frame;
        v.frame = now;
        v.shift = shift;
        if (temporal::on()) {
            frame::drop(g_depth);
            IDirect3DSurface9* depth = nullptr;
            dev->GetDepthStencilSurface(&depth);
            g_depth = temporal::textureOf(depth);
            frame::drop(depth);
        }
        const float* w = v.last[10]; // of the view-projection's four, the one that gives the distance
        const float k = -(fabsf(w[3]) + 1000) / (w[0] * w[0] + w[1] * w[1] + w[2] * w[2]);
        for (int i = 0; i < 3; i++) v.nowhere[i * 4 + 3] = w[i] * k;
        g_counts.views++;
        const RECT all = {LONG(p.X), LONG(p.Y), LONG(p.X + p.Width), LONG(p.Y + p.Height)};
        dev->ColorFill(g_target->surface, &all, 0);
    } else {
        g_view = -1;
        for (int i = 0; i < 4 && g_view < 0; i++)
            if (g_views[i].frame == now && !memcmp(g_views[i].now[7], c[7], 64)) g_view = i;
        if (g_view < 0) {
            g_counts.otherCamera++;
            return;
        }
    }
    const View& v = g_views[g_view];
    const float(*last)[4] = v.before == v.frame - 1 ? v.last : v.now;
    dev->SetVertexShaderConstantF(kLastView, last[0], 3);
    dev->SetVertexShaderConstantF(kLastViewProjection, last[7], 4);
    dev->SetVertexShaderConstantF(kLastTime, last[14], 1);
    // The middle moves with the camera, so that what is measured from a pixel is measured from where it would have been.
    const float half[4] = {p.Width / 2.f, p.Height / -2.f, p.X + (1 + shift.x) * p.Width / 2.f, p.Y + (1 - shift.y) * p.Height / 2.f};
    dev->SetPixelShaderConstantF(kToPixels, half, 1);
}

// ---- The game's commands. Each gets the model, the renderer and what is being drawn.


void __fastcall drawCommand(void* model, void*, void* renderer, BYTE* context) {
    if (!g_on) {
        if (!g_rt[2] || !wheels::on()) return o_Draw(model, renderer, context);
        g_model = {static_cast<BYTE*>(model), context};
        g_world = nullptr;
        g_in = true;
        o_Draw(model, renderer, context);
        g_in = false;
        return;
    }
    if (!g_sceneKnown) findScene(*reinterpret_cast<IDirect3DDevice9**>(0xe99054));
    if (g_shadows) {
        g_model = {static_cast<BYTE*>(model), context};
        g_world = nullptr;
        g_in = true;
        o_Draw(model, renderer, context);
        g_in = false;
        return;
    }
    if (g_scene == Scene::None) return o_Draw(model, renderer, context);
    BYTE* const command = at<BYTE*>(context, 0xd0);
    BYTE* const item = at<BYTE*>(at<BYTE*>(model, 0xc), 0x28) + at<WORD>(command, 4) * 56;
    g_model = {static_cast<BYTE*>(model), context, at<DWORD>(item, 0x34) || at<DWORD>(item, 0x2c), at<WORD>(item, 2) != 0};
    if (g_model.skinned) {
        // Animated on the processor, into one of two buffers in turn. The other still holds last frame's.
        const auto w = g_written.find(at<DWORD>(context, 0x108));
        const DWORD now = frameNumber();
        BYTE** const pair = at<BYTE**>(context, 0x10c);
        BYTE* const buffer = pair && pair != at<BYTE**>(context, 0x108) ? *pair : nullptr;
        if (buffer && w != g_written.end() && w->second.frame == now && w->second.before == now - 1) {
            g_model.lastVertices = at<IDirect3DVertexBuffer9*>(buffer, 0x18);
            g_model.stride = at<DWORD>(at<BYTE*>(buffer, 0x14), 0x10);
        }
        g_counts.skinned++;
        if (!g_model.lastVertices) g_counts.skinnedNone++;
    }
    g_world = nullptr;
    if (g_model.instanced) g_counts.instanced++; // many at once from a buffer of matrices. Not seen in use, and not handled
    g_in = true;
    o_Draw(model, renderer, context);
    g_in = false;
}

void __fastcall repeatCommand(void* model, void*, void* renderer, BYTE* context) {
    if (g_on && (g_shadows || g_scene != Scene::None)) {
        BYTE *const command = at<BYTE*>(context, 0xd0), *const records = at<BYTE*>(context, 0xc8);
        const UINT copies = at<WORD>(command, 4), n = at<DWORD>(context, 0xc4);
        g_copies.clear();
        for (UINT i = 0; i < n; i++)
            if (at<DWORD>(command, 8) & at<DWORD>(records, i * 0x110 + 0x80))
                for (UINT k = 0; k < copies; k++) g_copies.push_back({WORD(i), WORD(k)});
    }
    o_Repeat(model, renderer, context);
}
void __fastcall repeatOneCommand(void* model, void*, void* renderer, BYTE* context) {
    if (g_on && (g_shadows || g_scene != Scene::None)) {
        g_copies.clear();
        for (UINT k = 0, n = at<WORD>(at<BYTE*>(context, 0xd0), 4); k < n; k++) g_copies.push_back({0, WORD(k)});
    }
    o_RepeatOne(model, renderer, context);
}
void __fastcall verticesCommand(void* model, void*, void* renderer, BYTE* context) {
    o_Vertices(model, renderer, context);
    if (!g_on || !at<DWORD>(context, 0x104)) return; // written already, for the shadows for example
    const DWORD last = g_written[at<DWORD>(context, 0x10c)].frame;
    g_written[at<DWORD>(context, 0x108)] = {frameNumber(), last};
}

// kList: where the caller has its list of entities.
template <int kList> void __fastcall drawMany(void* model, void*, void* renderer, UINT n, BYTE* records, UINT pass) {
    const DWORD callers = *static_cast<const DWORD*>(__builtin_frame_address(0));
    g_batch = {*reinterpret_cast<BYTE* const**>(callers - kList), n, nullptr};
    if (g_on && !g_sceneKnown) findScene(*reinterpret_cast<IDirect3DDevice9**>(0xe99054));
    reinterpret_cast<void(__thiscall*)(void*, void*, UINT, BYTE*, UINT)>(0x426840)(model, renderer, n, records, pass);
    // After the first draw, when the view is known: where every entity is, for those that change their model next frame.
    if (g_on && g_scene != Scene::None && g_view >= 0)
        for (UINT i = 0; i < n; i++) remember({reinterpret_cast<DWORD>(g_batch.entities[i]), 0, 0, 0, DWORD(g_view)}, rows(reinterpret_cast<const float*>(records + i * 0x110)));
    g_batch = {};
}
void __fastcall drawOne(void* model, void*, void* renderer, BYTE* matrix, UINT pass, UINT mask, UINT more) {
    g_batch = {nullptr, 0, matrix - 0x30};
    if (g_on && !g_sceneKnown) findScene(*reinterpret_cast<IDirect3DDevice9**>(0xe99054));
    reinterpret_cast<void(__thiscall*)(void*, void*, BYTE*, UINT, UINT, UINT)>(0x421e10)(model, renderer, matrix, pass, mask, more);
    if (g_on && g_scene != Scene::None && g_view >= 0) remember({reinterpret_cast<DWORD>(matrix - 0x30), 0, 0, 0, DWORD(g_view)}, rows(reinterpret_cast<const float*>(matrix)));
    g_batch = {};
}
void __fastcall setWorld(void* constants, void*, const float* world) {
    reinterpret_cast<void(__thiscall*)(void*, const float*)>(0x4214d0)(constants, world);
    if (g_in) g_world = world;
}

// ---------------------------------------------------------------- drawing

IDirect3DVertexShader9* g_vertexOurs; // selected in place of the game's
IDirect3DPixelShader9* g_pixelOurs;
UINT g_vertexTimes, g_pixelTimes; // the game's counts when they were
IDirect3DVertexDeclaration9* g_layoutGame; // while ours is selected for a draw

void select(IDirect3DDevice9* dev, IDirect3DVertexShader9* vs, IDirect3DPixelShader9* ps) { // null: the game's
    const frame::Bound& game = frame::bound;
    if (g_vertexTimes != game.vertexTimes) g_vertexOurs = nullptr;
    if (g_pixelTimes != game.pixelTimes) g_pixelOurs = nullptr;
    if (vs != g_vertexOurs) frame::raw.SetVertexShader(dev, vs ? vs : game.vertex);
    if (ps != g_pixelOurs) {
        if (ps) frame::raw.SetPixelShader(dev, ps);
        else frame::rebindPixelShader(dev);
    }
    g_vertexOurs = vs;
    g_pixelOurs = ps;
    g_vertexTimes = game.vertexTimes;
    g_pixelTimes = game.pixelTimes;
}

void mask(IDirect3DDevice9* dev, DWORD now) {
    DWORD was = 0;
    dev->GetRenderState(kMask[g_slot], &was);
    if (was != now) dev->SetRenderState(kMask[g_slot], now);
}

// A vertex layout with last frame's place added, from a stream of its own.
constexpr UINT kStream = 4;
struct Layout {
    IDirect3DVertexDeclaration9* game;
    bool water; // last frame's places come from water.h, else from the mesh's other buffer, which is laid out like the first
    IDirect3DVertexDeclaration9* ours;
} g_layouts[64];
UINT g_layoutCount;
IDirect3DVertexDeclaration9* layout(IDirect3DDevice9* dev, IDirect3DVertexDeclaration9* game, bool water) {
    for (UINT i = 0; i < g_layoutCount; i++)
        if (g_layouts[i].game == game && g_layouts[i].water == water) return g_layouts[i].ours;
    if (g_layoutCount == sizeof g_layouts / sizeof *g_layouts) return nullptr;
    D3DVERTEXELEMENT9 e[MAXD3DDECLLENGTH + 2];
    UINT n = 0;
    IDirect3DVertexDeclaration9* made = nullptr;
    if (SUCCEEDED(game->GetDeclaration(e, &n)) && n && n < MAXD3DDECLLENGTH) {
        for (UINT i = 0; i + 1 < n; i++) {
            if (e[i].Usage != D3DDECLUSAGE_POSITION || e[i].UsageIndex || e[i].Stream) continue;
            const D3DVERTEXELEMENT9 end = e[n - 1];
            e[n - 1] = {WORD(kStream), water ? WORD(0) : e[i].Offset, water ? BYTE(D3DDECLTYPE_FLOAT3) : e[i].Type, D3DDECLMETHOD_DEFAULT, D3DDECLUSAGE_POSITION, 1};
            e[n] = end;
            dev->CreateVertexDeclaration(e, &made);
            break;
        }
    }
    game->AddRef(); // so that its address stays its own
    g_layouts[g_layoutCount++] = {game, water, made};
    return made;
}

bool plainBlend(IDirect3DDevice9* dev) { // where alpha 1 means: replace
    DWORD from = 0, over = 0, how = 0;
    dev->GetRenderState(D3DRS_SRCBLEND, &from);
    dev->GetRenderState(D3DRS_DESTBLEND, &over);
    dev->GetRenderState(D3DRS_BLENDOP, &how);
    return how == D3DBLENDOP_ADD && (from == D3DBLEND_SRCALPHA || from == D3DBLEND_ONE) && (over == D3DBLEND_INVSRCALPHA || over == D3DBLEND_ZERO);
}

const uint32_t* g_filter; // for the shadows on water

// Has the game's shaders replaced by ours, with this matrix for last frame. False, and nothing changed, if there are none.
bool replaceShaders(IDirect3DDevice9* dev, PixelUse use, bool lastVertices, const float* last) {
    IDirect3DVertexShader9* const vs = ours(dev, g_vertex.find(frame::bound.vertex), frame::bound.vertex, lastVertices ? Animated : Solid,
                                            [&](const uint32_t* c, auto& out) { return rewriteVertex(c, lastVertices, out); });
    IDirect3DPixelShader9* const ps = ours(dev, g_pixel.find(frame::bound.pixel), frame::bound.pixel, use,
                                           [&](const uint32_t* c, auto& out) {
                                               if (!rewritePixel(c, use == GBuffer ? 3 : 1, use == SeeThrough, out)) return false;
                                               if (g_filter) rewriteShadow(c, g_filter, out);
                                               return true;
                                           });
    if (!vs || !ps) {
        g_counts.refused++;
        return false;
    }
    dev->SetVertexShaderConstantF(kLastWorld, last, 3);
    select(dev, vs, ps);
    return true;
}

// The game draws water twice, first its colour and then only its depth. Lava is drawn once, with the solid scene.
constexpr struct { D3DRENDERSTATETYPE state; DWORD value; } kWaterBlend[] = {
    {D3DRS_ALPHABLENDENABLE, 1}, {D3DRS_SRCBLEND, D3DBLEND_SRCALPHA}, {D3DRS_DESTBLEND, D3DBLEND_INVSRCALPHA}, {D3DRS_BLENDOP, D3DBLENDOP_ADD}, {D3DRS_SEPARATEALPHABLENDENABLE, 0}};
DWORD g_blendGame[sizeof kWaterBlend / sizeof *kWaterBlend];
bool g_blendOurs;
bool g_repeats; // the draw going on is to be done again, for the layer

bool startWater(IDirect3DDevice9* dev) {
    UINT first = 0;
    DWORD colour = 0;
    if (!water::drawing(dev, &first)) return false;
    dev->GetRenderState(D3DRS_COLORWRITEENABLE, &colour);
    const void* const surface = water::surfaceAt(first);
    const bool solid = g_scene == Scene::Solid;
    const int slot = solid ? 3 : 1;
    if (!colour || !surface) return false;
    if (solid ? g_view < 0 : g_slot != slot) startView(dev);
    if (g_view < 0) return false;
    bind(dev, slot, g_target->surface);
    if (g_slot != slot) return false;

    const View& v = g_views[g_view];
    Matrix now;
    dev->GetVertexShaderConstantF(128, now.m, 3);
    const Past* const past = remember({reinterpret_cast<DWORD>(surface), 1, 0, 0, DWORD(g_view)}, now);
    const bool known = past && past->before == frameNumber() - 1;
    const Matrix last = known ? past->last : now;
    // Points without a last place go behind last frame's camera. They pass through the surface's matrix first.
    Matrix back;
    float nowhere[3] = {};
    if (!inverse(last, back)) return false;
    for (int i = 0; i < 3; i++)
        for (int k = 0; k < 4; k++) nowhere[i] += back.m[i * 4 + k] * (k < 3 ? v.nowhere[k * 4 + 3] : 1);

    IDirect3DVertexDeclaration9* wider = nullptr;
    if (SUCCEEDED(dev->GetVertexDeclaration(&g_layoutGame)) && g_layoutGame) wider = layout(dev, g_layoutGame, true);
    if (!wider || !water::selectLast(dev, kStream, first, nowhere) || !replaceShaders(dev, solid ? GBuffer : Forward, true, last.m)) {
        frame::drop(g_layoutGame);
        dev->SetStreamSource(kStream, nullptr, 0, 0);
        return false;
    }
    dev->SetVertexDeclaration(wider);
    mask(dev, 15);
    g_counts.water++;
    if (solid) return true;
    for (size_t i = 0; i < sizeof kWaterBlend / sizeof *kWaterBlend; i++) {
        dev->GetRenderState(kWaterBlend[i].state, &g_blendGame[i]);
        dev->SetRenderState(kWaterBlend[i].state, kWaterBlend[i].value);
    }
    g_blendOurs = true;
    return true;
}

// Antialiasing and the blur of wheels, before the first particle of a view. Everything solid, water and see-through models are drawn by then.
void smooth(IDirect3DDevice9* dev) {
    g_waiting = nullptr; // first, as this sets targets itself
    const bool resolves = g_on && temporal::on();
    temporal::Shift shift = {};
    if (resolves && g_view >= 0) {
        View& v = g_views[g_view];
        shift = v.shift;
        v.smoothed = frameNumber();
        temporal::resolve(dev, {g_view, v.before == v.frame - 1, g_target->texture, g_depth, v.shift});
    }
    if (wheels::on()) {
        IDirect3DTexture9* scene = temporal::textureOf(g_rt[0]);
        wheels::blur(dev, scene, shift.jitterX, shift.jitterY); // unless that is done (temporal.cpp)
        frame::drop(scene);
    }
    if (!resolves) return;
    g_smoothed = g_rt[0]; // the game's own, if this one was drawn smaller
    if (g_sceneKnown) temporal::mipBias(dev, false);
    else findScene(dev);
}

// What comes after that is drawn as if the camera had never moved.
void drawLate(IDirect3DDevice9* dev) {
    const temporal::Shift s = g_views[g_view].shift;
    IDirect3DVertexShader9* const vs = ours(dev, g_vertex.find(frame::bound.vertex), frame::bound.vertex, Moved,
                                            [](const uint32_t* c, auto& out) { return rewriteShift(c, out); });
    const float back[4] = {-s.x, -s.y};
    if (vs) dev->SetVertexShaderConstantF(kShift, back, 1);
    if (IDirect3DSurface9* const layer = contact::layer()) {
        bind(dev, 1, layer);
        if (g_slot) mask(dev, 0);
        g_repeats = g_slot;
    }
    select(dev, vs, nullptr);
    g_counts.late++;
}

// ---- The same once more for a generated picture: as it was half a frame ago, into a layer of its own.

float g_gameLow[8][4], g_gameHigh[18][4]; // c0 and c128 on, as the game set them
bool g_lowOurs, g_highOurs;
constexpr D3DRENDERSTATETYPE kLayerStates[] = {D3DRS_COLORWRITEENABLE, D3DRS_ZWRITEENABLE, D3DRS_ALPHABLENDENABLE, D3DRS_SRCBLEND, D3DRS_DESTBLEND, D3DRS_BLENDOP,
                                               D3DRS_SEPARATEALPHABLENDENABLE, D3DRS_SRCBLENDALPHA, D3DRS_DESTBLENDALPHA, D3DRS_BLENDOPALPHA};
DWORD g_layerGame[sizeof kLayerStates / sizeof *kLayerStates];
bool g_layerOurs;

struct Rows { float m[4][4]; };
Rows times(const float (*camera)[4], const Matrix& world, int n) { // n rows of the camera's
    Rows r = {};
    for (int i = 0; i < n; i++)
        for (int k = 0; k < 4; k++) r.m[i][k] = camera[i][0] * world.m[k] + camera[i][1] * world.m[4 + k] + camera[i][2] * world.m[8 + k] + (k == 3 ? camera[i][3] : 0);
    return r;
}
bool alike(const float (*a)[4], const float (*b)[4], int n) {
    for (int i = 0; i < n; i++) {
        float most = 1e-3f, off = 0;
        for (int k = 0; k < 4; k++) most = fmaxf(most, fabsf(a[i][k])), off = fmaxf(off, fabsf(a[i][k] - b[i][k]));
        if (off > most * 1e-3f) return false;
    }
    return true;
}

// The camera, and the matrix of what is drawn, half the way back to last frame's. The places in the picture that come of it are
// halfway too. With this frame's jitter, as the distances it is compared with have that.
void setHalfway(IDirect3DDevice9* dev, const particles::Drawing* of) {
    const View& v = g_views[g_view];
    const bool follows = v.before == v.frame - 1;
    const float(*const now)[4] = v.now, (*const last)[4] = follows ? v.last : v.now;
    const auto shifted = [&](float (*m)[4]) {
        for (int k = 0; k < 4; k++) {
            m[0][k] += v.shift.x * m[3][k];
            m[1][k] += v.shift.y * m[3][k];
        }
    };
    dev->GetVertexShaderConstantF(128, g_gameHigh[0], 18);
    float high[18][4];
    memcpy(high, g_gameHigh, sizeof high);
    const auto middle = [back = contact::back()](float* to, const float* a, const float* b, int n) {
        for (int i = 0; i < n; i++) to[i] = a[i] + (b[i] - a[i]) * back;
    };
    middle(high[3], now[0], last[0], 12);   // c131: the view
    middle(high[10], now[7], last[7], 16);  // c138: the view-projection
    middle(high[17], now[14], last[14], 4); // c145: the camera's place, and the time
    shifted(&high[10]);
    if (of) {
        const Matrix world = rows(of->world);
        const Past* const p = remember({reinterpret_cast<DWORD>(of->where), 2, 0, 0, DWORD(g_view)}, world);
        const Matrix was = p && follows && p->before == v.frame - 1 ? p->last : world;
        Rows place = times(now + 7, world, 4), view = times(now, world, 3);
        shifted(place.m);
        dev->GetVertexShaderConstantF(0, g_gameLow[0], 8);
        if (!alike(g_gameLow + 4, place.m, 4) || !alike(g_gameLow, view.m, 3)) { // not this camera, or not this matrix
            g_counts.notHalfway++;
            return;
        }
        const Rows a = times(now + 7, world, 4), b = times(last + 7, was, 4), c = times(last, was, 3);
        float low[8][4];
        memcpy(low, g_gameLow, sizeof low);
        middle(low[0], view.m[0], c.m[0], 12);
        middle(low[4], a.m[0], b.m[0], 16);
        shifted(&low[4]);
        middle(high[0], world.m, was.m, 12);
        dev->SetVertexShaderConstantF(0, low[0], 8);
        g_lowOurs = true;
    } else {
        float game[4][4];
        memcpy(game, now[7], sizeof game);
        shifted(game);
        if (!alike(g_gameHigh + 10, game, 4)) {
            g_counts.notHalfway++;
            return;
        }
        if (g_in && g_world) {
            const float* const was = lastWorld(g_world);
            if (was != v.nowhere) middle(high[0], rows(g_world).m, was, 12);
        }
    }
    dev->SetVertexShaderConstantF(128, high[0], 18);
    g_highOurs = true;
}

bool startLayer(IDirect3DDevice9* dev) {
    for (size_t i = 0; i < sizeof kLayerStates / sizeof *kLayerStates; i++) dev->GetRenderState(kLayerStates[i], &g_layerGame[i]);
    const auto [colour, depth, blends, from, over, how, apart, alphaFrom, alphaOver, alphaHow] = g_layerGame;
    if (!colour) return false;
    IDirect3DPixelShader9* const ps = ours(dev, g_pixel.find(frame::bound.pixel), frame::bound.pixel, Layer, [](const uint32_t* c, auto& out) { return rewriteLayer(c, out); });
    if (!ps) {
        g_counts.notLayered++;
        return false;
    }
    const particles::Drawing* const of = particles::drawing();
    IDirect3DVertexShader9* vs = nullptr;
    if (of && of->places) {
        IDirect3DVertexDeclaration9* wider = nullptr;
        vs = ours(dev, g_vertex.find(frame::bound.vertex), frame::bound.vertex, Placed, [](const uint32_t* c, auto& out) { return rewriteShift(c, out, true); });
        IDirect3DVertexBuffer9* points = nullptr; // the game's own, which may not be read from its start
        UINT start = 0, each = 0;
        dev->GetStreamSource(0, &points, &start, &each);
        frame::drop(points);
        if (vs && each && SUCCEEDED(dev->GetVertexDeclaration(&g_layoutGame)) && g_layoutGame) wider = layout(dev, g_layoutGame, true);
        if (wider) {
            dev->SetStreamSource(kStream, of->places, start / each * 12, 12);
            static bool said;
            if (!said) g_log("particles: read from %u, %u bytes each", start, each);
            said = said || start;
            dev->SetVertexDeclaration(wider);
        } else {
            vs = nullptr;
            frame::drop(g_layoutGame);
        }
    }
    if (of) (vs ? g_counts.placed : g_counts.notPlaced)++;
    if (!vs) vs = ours(dev, g_vertex.find(frame::bound.vertex), frame::bound.vertex, Moved, [](const uint32_t* c, auto& out) { return rewriteShift(c, out); });
    select(dev, vs, ps);
    setHalfway(dev, of);

    // Its light as the game blends it, over what is in the layer so far. Alpha: what still shows through of all that is behind.
    const DWORD now[] = {0, 0, 1, blends ? from : D3DBLEND_ONE, blends ? over : D3DBLEND_ZERO, blends ? how : D3DBLENDOP_ADD, 1, D3DBLEND_ZERO, blends ? overlay::through(over) : D3DBLEND_ZERO, D3DBLENDOP_ADD};
    for (size_t i = 0; i < sizeof now / sizeof *now; i++)
        if (now[i] != g_layerGame[i]) dev->SetRenderState(kLayerStates[i], now[i]);
    mask(dev, 15);
    g_counts.layered++;
    return g_layerOurs = true;
}

void endLayer(IDirect3DDevice9* dev) {
    for (size_t i = 0; i < sizeof kLayerStates / sizeof *kLayerStates; i++) dev->SetRenderState(kLayerStates[i], g_layerGame[i]);
    if (g_slot) mask(dev, 0);
    if (g_lowOurs) dev->SetVertexShaderConstantF(0, g_gameLow[0], 8);
    if (g_highOurs) dev->SetVertexShaderConstantF(128, g_gameHigh[0], 18);
    g_lowOurs = g_highOurs = g_layerOurs = false;
}

bool seeThrough(IDirect3DDevice9* dev) {
    DWORD blends = 0, colour = 0; // water also has a draw that only sets distances, before the sky
    dev->GetRenderState(D3DRS_ALPHABLENDENABLE, &blends);
    dev->GetRenderState(D3DRS_COLORWRITEENABLE, &colour);
    return blends && colour;
}

// For wheels.h, with motion vectors or without.
void lookForWheel(IDirect3DDevice9* dev, const wheels::Points& points) {
    if (!g_in || !g_world || !g_rt[2]) return;
    BYTE* const context = g_model.context;
    if (!g_batch.one && at<BYTE*>(context, 0xe8) != at<BYTE*>(context, 0xc8)) return; // one of many copies
    WORD number;
    if (const void* const entity = entityOf(g_world, number)) wheels::drawn(dev, {entity, g_model.model, at<void*>(context, 0xf0), DWORD(at<BYTE*>(context, 0xd0) - at<BYTE*>(context, 0xcc)), g_world, points});
}

// All there is to do without motion vectors.
void startPlain(IDirect3DDevice9* dev) {
    UINT first;
    if (!g_in && g_waiting && g_waiting == g_rt[0] && seeThrough(dev) && !water::drawing(dev, &first)) smooth(dev);
}

void start(IDirect3DDevice9* dev) {
    if (!g_sceneKnown) findScene(dev);
    if (g_shadows) return mark(dev);
    bool solid = g_scene == Scene::Solid;
    DWORD depth = 0, blended = 0;
    if (g_in) {
        dev->GetRenderState(D3DRS_ZWRITEENABLE, &depth);
        dev->GetRenderState(D3DRS_ALPHABLENDENABLE, &blended);
    }
    if (!g_in) {
        if (!g_sceneKnown) findScene(dev);
        if (g_scene != Scene::None && startWater(dev)) return;
        solid = g_scene == Scene::Solid;
        if ((temporal::on() || wheels::on()) && g_scene == Scene::Forward && g_view >= 0) {
            if (g_waiting && seeThrough(dev)) endOfScene(dev);
            if (g_rt[0] == g_smoothed && g_views[g_view].smoothed == frameNumber()) return drawLate(dev);
        }
        if (g_slot) mask(dev, 0); // particles leave the motion of what is behind them
        return select(dev, nullptr, nullptr);
    }
    if (!solid && g_smoothed && g_rt[0] == g_smoothed && g_view >= 0 && g_views[g_view].smoothed == frameNumber()) return drawLate(dev);
    const int slot = solid ? 3 : 1;
    if (solid ? g_view < 0 : g_slot != slot) startView(dev);
    if (g_view < 0) return select(dev, nullptr, nullptr);
    bind(dev, slot, g_target->surface);
    if (!g_slot) return select(dev, nullptr, nullptr);
    g_counts.draws++;

    // In the solid scene, a blended one is a mark on a surface, and the surface's motion stays.
    if (!g_world || g_model.instanced || (solid ? blended || !depth : blended && !plainBlend(dev))) {
        g_counts.masked++;
        mask(dev, 0);
        return select(dev, nullptr, nullptr);
    }
    const PixelUse use = solid ? GBuffer : blended && !depth ? SeeThrough : Forward;
    const float* last = lastWorld(g_world);
    IDirect3DVertexDeclaration9* wider = nullptr;
    if (g_model.lastVertices) {
        if (SUCCEEDED(dev->GetVertexDeclaration(&g_layoutGame)) && g_layoutGame) wider = layout(dev, g_layoutGame, false);
        if (!wider) last = g_views[g_view].nowhere;
    }
    const bool done = replaceShaders(dev, use, wider != nullptr, last);
    mask(dev, done ? 15 : 0);
    if (!done) select(dev, nullptr, nullptr);
    if (done && wider) {
        dev->SetStreamSource(kStream, g_model.lastVertices, 0, g_model.stride);
        dev->SetVertexDeclaration(wider);
    } else frame::drop(g_layoutGame);
}

} // namespace

Draw::Draw(IDirect3DDevice9* d, const wheels::Points* points) : dev(d) {
    if (wheels::on()) {
        if (points) lookForWheel(dev, *points);
        if (!g_on) startPlain(dev);
    }
    if (!g_on) return;
    start(dev);
    if (g_rt[0] && g_rt[0] == frame::backBuffer()) overlay::start(dev);
}

bool Draw::again() {
    if (!g_repeats) return false;
    g_repeats = false;
    return startLayer(dev);
}

Draw::~Draw() { // the game keeps track of layouts itself, and sets one only when it changes
    wheels::afterDraw(dev);
    overlay::end(dev);
    g_repeats = false;
    if (g_layerOurs) endLayer(dev);
    if (g_markOurs) {
        for (int i = 0; i < 5; i++) dev->SetRenderState(kMarkStates[i], g_markGame[i]);
        g_markOurs = false;
        return;
    }
    if (!g_layoutGame) return;
    dev->SetVertexDeclaration(g_layoutGame);
    dev->SetStreamSource(kStream, nullptr, 0, 0);
    frame::drop(g_layoutGame);
    if (!g_blendOurs) return;
    for (size_t i = 0; i < sizeof kWaterBlend / sizeof *kWaterBlend; i++) dev->SetRenderState(kWaterBlend[i].state, g_blendGame[i]);
    g_blendOurs = false;
}

void putAway(IDirect3DDevice9* dev) {
    if (!g_on) return;
    unbind(dev);
    select(dev, nullptr, nullptr);
}

void created(IDirect3DVertexShader9* s, DWORD hash) {
    if (!g_installed) return;
    AcquireSRWLockExclusive(&g_lock);
    if (!g_vertex.keep(s, &g_vertexByHash[hash]) && g_log) g_log("motion: too many vertex shaders");
    ReleaseSRWLockExclusive(&g_lock);
}
void created(IDirect3DPixelShader9* s, DWORD hash) {
    if (!g_installed) return;
    AcquireSRWLockExclusive(&g_lock);
    if (!g_pixel.keep(s, &g_pixelByHash[hash]) && g_log) g_log("motion: too many pixel shaders");
    ReleaseSRWLockExclusive(&g_lock);
}

bool install(const Patch& patch, frame::Log log) {
    g_log = log;
    g_pasts = static_cast<Past*>(VirtualAlloc(nullptr, kPasts * sizeof(Past), MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE));
    if (!g_pasts) return false;
    // The commands a model is made of (0xbc1360): draw, repeat, repeat one, choose the buffer for animated vertices.
    const struct { DWORD number, was; void* to; Command* original; } commands[] = {
        {1, 0x424550, reinterpret_cast<void*>(drawCommand), &o_Draw}, {6, 0x422e10, reinterpret_cast<void*>(repeatCommand), &o_Repeat},
        {16, 0x4230d0, reinterpret_cast<void*>(repeatOneCommand), &o_RepeatOne}, {13, 0x4242c0, reinterpret_cast<void*>(verticesCommand), &o_Vertices}};
    bool ok = true;
    for (auto& c : commands) {
        *c.original = reinterpret_cast<Command>(c.was);
        ok = ok && patch.poke(0xbc1360 + c.number * 4, &c.to, &c.was, 4, "model command");
    }
    ok = ok && patch.call(0x6442e9, 0x426840, reinterpret_cast<void*>(drawMany<0x20>), "drawing many entities") &&
         patch.call(0x63d642, 0x426840, reinterpret_cast<void*>(drawMany<0x20>), "drawing many entities") &&
         patch.call(0x638376, 0x426840, reinterpret_cast<void*>(drawMany<0x34>), "drawing shadows") &&
         patch.call(0x6385a6, 0x426840, reinterpret_cast<void*>(drawMany<0x34>), "drawing shadows") &&
         patch.call(0x6369e3, 0x421e10, reinterpret_cast<void*>(drawOne), "drawing one entity") &&
         patch.call(0x428940, 0x4214d0, reinterpret_cast<void*>(setWorld), "world matrix") &&
         patch.call(0x428a34, 0x4214d0, reinterpret_cast<void*>(setWorld), "world matrix") && water::install(patch.call);
    g_installed = ok;
    log("motion vectors: %s", ok ? "ok" : "INCOMPLETE");
    return ok;
}

void attach(IDirect3DDevice9* dev, void (*patch)(void** at, void* to)) {
    void** v = *reinterpret_cast<void***>(dev);
    if (!g_installed || v[37] == reinterpret_cast<void*>(SetRenderTarget)) return;
    o_SetRenderTarget = reinterpret_cast<decltype(o_SetRenderTarget)>(v[37]);
    patch(&v[37], reinterpret_cast<void*>(SetRenderTarget));
    o_StretchRect = reinterpret_cast<decltype(o_StretchRect)>(v[34]);
    patch(&v[34], reinterpret_cast<void*>(StretchRect));
    o_DrawPrimitive = reinterpret_cast<decltype(o_DrawPrimitive)>(v[81]);
    patch(&v[81], reinterpret_cast<void*>(DrawPrimitive));
    patch(&v[83], reinterpret_cast<void*>(DrawUP));
}

void endScene(IDirect3DDevice9* dev) { endOfScene(dev); }

void lastStage() {
    if (g_on ? g_view < 0 : !wheels::on()) return;
    g_waiting = g_rt[0];
    g_smoothed = nullptr;
}

void occlusion(IDirect3DDevice9* dev, const contact::Quad& q, bool blurred) {
    if (!g_on || g_view < 0 || !g_target || g_views[g_view].frame != frameNumber()) return;
    const View& v = g_views[g_view];
    temporal::occlusion(dev, {g_view, v.before == v.frame - 1, g_target->texture, g_depth, v.shift}, q, blurred);
}

void markShadows(bool on) { g_wantMarks = on; }
void filterShadows(const uint32_t* filter) { g_filter = filter; }
IDirect3DTexture9* shadowMarks() { return g_on && g_wantMarks ? g_marks : nullptr; }
UINT movers(const float (**back)[12]) {
    *back = &g_movers.back[0].m;
    return g_movers.frame == frameNumber() ? g_movers.count : 0;
}

void want(bool on) { g_on = on && g_installed; }
bool on() { return g_on; }
IDirect3DTexture9* picture() { return g_on && g_target ? g_target->texture : nullptr; }

Counts counts() {
    const Counts c = g_counts;
    g_counts = {};
    return c;
}

void release() {
    water::release();
    wheels::release();
    particles::release();
    temporal::release();
    g_slot = 0; // a reset unbinds everything
    g_slotHas = nullptr;
    g_waiting = g_smoothed = nullptr;
    frame::drop(g_depth);
    frame::drop(g_marks);
    g_shadows = g_marking = false;
    g_scene = Scene::None;
    g_sceneKnown = false;
    g_target = nullptr;
    g_view = -1;
    for (auto& s : g_rt) s = nullptr;
    for (Target& t : g_targets) {
        frame::drop(t.surface);
        frame::drop(t.texture);
        t = {};
    }
}

} // namespace motion
