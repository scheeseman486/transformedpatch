#include "contact.h"

#include "motion.h"
#include "shaders.h"
#include "temporal.h"

#include <algorithm>
#include <math.h>
#include <string.h>
#ifdef TP_RECORD
#include <stdio.h>
#include <vector>
#endif

namespace contact {

namespace {

struct Shading {
    frame::Picture picture; // half the size: how much light occlusion leaves, with and without what moves by itself
    frame::Picture left;    // how much light occlusion leaves of what there would be without what moves by itself
    frame::Picture share;   // the sun's share of the light, and how much of the sun the shadows of those keep away
    frame::Picture solid;   // the scene before flames and the like
    frame::Picture early;   // the distances before water; see KIND 12
    float tint[3];
    bool made, shaded, whole, split; // picture; `share` belongs to this frame; `left` is there; `solid` and g_layer are
} g_shading[2];
int g_now;
frame::Picture g_movers, g_moving, g_mask, g_light, g_raw, g_way, g_off, g_between, g_done, g_far, g_found, g_below, g_ground;
frame::Picture g_layer; // flames and the like, half a frame ago
IDirect3DBaseTexture9* g_scene;  // the game's own, with them, from its composite on
IDirect3DBaseTexture9* g_early; // the distances that the game's occlusion was made from
IDirect3DTexture9* g_motion; // the frame's vectors, once g_moving is made from them. Only good in the same frame
IDirect3DTexture9* g_vectors;  // the same at the end of the scene
float g_toLast[16];          // was.hlsl's, for g_far: the distances then, at half the size
IDirect3DTexture9* g_depth;    // the game's
UINT g_solidW, g_solidH;
float g_view[2];
IDirect3DTexture9 *g_gameMask, *g_ways; // the game's shadow mask while its light is still to come; see KIND 6
bool g_lit;
struct Map { float across[4], down[4], depth[4], top; }; // one of the sun's four, as shadow.hlsl has them
Map g_maps[4];
UINT g_mapCount;
float g_mapHeight = 1, g_mapBias; // of the whole texture; how much nearer to the sun counts as in the way
IDirect3DBaseTexture9* g_shadowMap;
IDirect3DPixelShader9 *g_movingShader, *g_maskShader, *g_sunShader, *g_leftShader, *g_moversShader, *g_occlusion, *g_blur, *g_wayShader, *g_offShader, *g_onShader, *g_foundShader, *g_hidShader, *g_belowShader, *g_groundShader, *g_earlyShader, *g_farShader;
UINT g_w, g_h; // of the scene
IDirect3DBaseTexture9 *g_bloom, *g_grading;
float g_curve[5][4]; // c3 to c7
bool g_seen, g_leaveOut, g_leaveEffects;
int g_alone;
int g_at = 50;

bool fit(IDirect3DDevice9* dev, frame::Picture& p, UINT w, UINT h, D3DFORMAT f) {
    D3DSURFACE_DESC d = {};
    if (p.surface) p.surface->GetDesc(&d);
    if (d.Width == w && d.Height == h && d.Format == f) return true;
    p.free();
    return SUCCEEDED(p.make(dev, w, h, f));
}

IDirect3DPixelShader9* shader(IDirect3DDevice9* dev, IDirect3DPixelShader9*& s, const DWORD* code) {
    if (!s) frame::raw.CreatePixelShader(dev, code, &s);
    return s;
}

#ifdef TP_RECORD
#include "../../tests/fix/upscaler/contact_record.h"
#endif

// The game's own settings of a texture slot, while one of ours is in it.
struct Slot {
    IDirect3DBaseTexture9* texture;
    DWORD states[5];
};
constexpr D3DSAMPLERSTATETYPE kStates[] = {D3DSAMP_MINFILTER, D3DSAMP_MAGFILTER, D3DSAMP_MIPFILTER, D3DSAMP_ADDRESSU, D3DSAMP_ADDRESSV};
constexpr DWORD kPlain[] = {D3DTEXF_POINT, D3DTEXF_POINT, D3DTEXF_NONE, D3DTADDRESS_CLAMP, D3DTADDRESS_CLAMP};
Slot lend(IDirect3DDevice9* dev, DWORD n, IDirect3DTexture9* ours) {
    Slot s = {};
    dev->GetTexture(n, &s.texture);
    for (int i = 0; i < 5; i++) {
        dev->GetSamplerState(n, kStates[i], &s.states[i]);
        frame::raw.SetSamplerState(dev, n, kStates[i], kPlain[i]);
    }
    frame::raw.SetTexture(dev, n, ours);
    return s;
}
void giveBack(IDirect3DDevice9* dev, DWORD n, Slot& s) {
    frame::raw.SetTexture(dev, n, s.texture);
    for (int i = 0; i < 5; i++) frame::raw.SetSamplerState(dev, n, kStates[i], s.states[i]);
    frame::drop(s.texture);
}
Slot g_slot;
constexpr DWORD kMarked = 5, kMaskAt = 3; // shadow.hlsl's texture; where every shader with the sun in it has the mask

} // namespace

bool maskStarts(IDirect3DDevice9* dev) {
    IDirect3DTexture9* const marks = motion::shadowMarks();
    if (!marks) return false;
    if (!g_gameMask) {
        IDirect3DSurface9* target = nullptr;
        dev->GetRenderTarget(0, &target);
        g_gameMask = temporal::textureOf(target);
        frame::drop(target);
        if (!g_gameMask) return false;
    }
    if (g_mapCount < 4) { // a map has a draw of its own and one that fades it into the next. Only the second brings its middle and reach
        float c[11][4]; // from c13
        dev->GetPixelShaderConstantF(13, c[0], 11);
        const auto dot = [&](const float* a) { return a[0] * c[10][0] + a[1] * c[10][1] + a[2] * c[10][2] + a[3]; };
        const auto fine = [](const Map& a) { return a.across[0] * a.across[0] + a.across[1] * a.across[1] + a.across[2] * a.across[2]; };
        Map m;
        memcpy(m.across, c[3], 48);
        const float wide = sqrtf(fine(m)) * 2 * c[1][2]; // 1 if the reach is this map's
        bool had = fabsf(wide - 1) > 0.05f;
        for (UINT k = 0; k < g_mapCount; k++) had |= !memcmp(g_maps[k].across, m.across, sizeof m.across);
        if (!had) {
            g_mapBias = c[0][0] + c[0][1];
            g_mapHeight = 1 / std::max(roundf(c[2][0] / c[2][1]), 1.f);
            m.top = floorf(dot(m.down) / g_mapHeight) * g_mapHeight;
            UINT i = g_mapCount++;
            for (; i && fine(g_maps[i - 1]) < fine(m); i--) g_maps[i] = g_maps[i - 1];
            g_maps[i] = m;
            if (!g_shadowMap) dev->GetTexture(2, &g_shadowMap);
        }
    }
    g_slot = lend(dev, kMarked, marks);
    const BOOL on = 1;
    dev->SetPixelShaderConstantB(14, &on, 1);
    return true;
}
void maskEnds(IDirect3DDevice9* dev) {
    giveBack(dev, kMarked, g_slot);
    const BOOL off = 0;
    dev->SetPixelShaderConstantB(14, &off, 1);
}

// The sun's light without the shadows of moving things: the game's own draw with those left out, less the same with no sun at all.
void light(IDirect3DDevice9* dev, const Quad& q) {
    if (!g_gameMask) return;
    IDirect3DBaseTexture9* mask = nullptr;
    dev->GetTexture(kMaskAt, &mask);
    const bool is = mask == g_gameMask;
    frame::drop(mask);
    if (!is) return;
    IDirect3DSurface9* target = nullptr;
    D3DSURFACE_DESC d = {};
    dev->GetRenderTarget(0, &target);
    if (target) target->GetDesc(&d);
    if (d.Width && fit(dev, g_mask, d.Width, d.Height, D3DFMT_A8R8G8B8) && fit(dev, g_light, d.Width, d.Height, D3DFMT_A16B16G16R16F) && shader(dev, g_maskShader, kContactMask)) {
        frame::pass(dev, g_mask.surface, g_maskShader, {g_gameMask}, {}, true);
        D3DVIEWPORT9 view;
        dev->GetViewport(&view);
        constexpr D3DRENDERSTATETYPE kBlend[] = {D3DRS_ALPHABLENDENABLE, D3DRS_SRCBLEND, D3DRS_DESTBLEND, D3DRS_BLENDOP, D3DRS_SEPARATEALPHABLENDENABLE};
        constexpr DWORD kLess[] = {1, D3DBLEND_ONE, D3DBLEND_ONE, D3DBLENDOP_REVSUBTRACT, 0};
        DWORD was[5];
        for (int i = 0; i < 5; i++) dev->GetRenderState(kBlend[i], &was[i]);
        const auto draw = [&] { return SUCCEEDED(frame::raw.DrawIndexedUP(dev, D3DPT_TRIANGLELIST, q.lo, q.n, q.prims, q.corners, q.format, q.points, q.stride)); };
        dev->SetRenderTarget(0, g_light.surface);
        dev->SetRenderState(D3DRS_ALPHABLENDENABLE, 0);
        Slot s = lend(dev, kMaskAt, g_mask.texture);
        g_lit = draw();
        frame::raw.SetTexture(dev, kMaskAt, nullptr); // reads as 0
        for (int i = 0; i < 5; i++) dev->SetRenderState(kBlend[i], kLess[i]);
        g_lit = draw() && g_lit;
        giveBack(dev, kMaskAt, s);
        for (int i = 0; i < 5; i++) dev->SetRenderState(kBlend[i], was[i]);
        dev->SetRenderTarget(0, target);
        dev->SetViewport(&view);
    }
    frame::drop(target);
    frame::drop(g_gameMask); // only the first: the rest of the frame has no more of the sun
}

void occlusion(IDirect3DDevice9* dev, const Quad& q, IDirect3DTexture9* depth, IDirect3DTexture9* motion, UINT w, UINT h, const float (&toLast)[16], const float (*ways)[3][4], UINT count, bool blurred) {
    if (g_leaveOut) return;
    IDirect3DSurface9* target = nullptr;
    D3DSURFACE_DESC d = {};
    dev->GetRenderTarget(0, &target);
    if (target) target->GetDesc(&d);
    Shading& s = g_shading[g_now];
    if (d.Width && fit(dev, g_movers, d.Width, d.Height, D3DFMT_G16R16F) && fit(dev, g_raw, d.Width, d.Height, D3DFMT_G16R16F) && fit(dev, s.picture, d.Width, d.Height, D3DFMT_G16R16F) &&
        fit(dev, g_way, (w + 7) / 8, (h + 7) / 8, D3DFMT_G16R16F) && shader(dev, g_moversShader, kMovers) && shader(dev, g_occlusion, kContact) && shader(dev, g_blur, kContactBlur) && shader(dev, g_wayShader, kContactWay)) {
        g_w = w;
        g_h = h;
        frame::pass(dev, g_movers.surface, g_moversShader, {depth, motion}, toLast, true);
        const float apart = 16 * h / 720.f; // pixels: shading reaches some 40 at 720 lines
        const bool shadows = g_lit && count && fit(dev, g_moving, d.Width, d.Height, D3DFMT_G16R16F) && shader(dev, g_movingShader, kContactMoving) && (g_ways || SUCCEEDED(dev->CreateTexture(motion::kMovers, 3, 1, D3DUSAGE_DYNAMIC, D3DFMT_A32B32G32R32F, D3DPOOL_DEFAULT, &g_ways, nullptr)));
        if (shadows) {
            D3DLOCKED_RECT r;
            if (SUCCEEDED(g_ways->LockRect(0, &r, nullptr, D3DLOCK_DISCARD))) {
                for (UINT i = 0; i < count; i++)
                    for (int k = 0; k < 3; k++) memcpy(static_cast<BYTE*>(r.pBits) + k * r.Pitch + i * 16, ways[i][k], 16);
                g_ways->UnlockRect(0);
            }
            const float c[16] = {toLast[12], toLast[13], toLast[14], toLast[15]};
            frame::pass(dev, g_moving.surface, g_movingShader, {g_movers.texture, depth, g_mask.texture, g_ways}, c, true);
            g_motion = motion;
        }
        frame::pass(dev, g_way.surface, g_wayShader, {shadows ? g_moving.texture : g_movers.texture}, {apart / w, apart / h, 0, 1 / (h / 360.f * h / 360.f)}, true);

        // The rest is the game's own draw once more.
        IDirect3DBaseTexture9* distances = nullptr;
        dev->GetTexture(2, &distances);
        Slot third = lend(dev, 3, g_movers.texture);
        dev->SetRenderTarget(0, blurred ? g_raw.surface : s.picture.surface);
        frame::raw.SetPixelShader(dev, g_occlusion);
        const HRESULT hr = frame::raw.DrawIndexedUP(dev, D3DPT_TRIANGLELIST, q.lo, q.n, q.prims, q.corners, q.format, q.points, q.stride);
        frame::rebindPixelShader(dev);
        dev->SetRenderTarget(0, target);
        giveBack(dev, 3, third);
        s.made = SUCCEEDED(hr) && distances && distances->GetType() == D3DRTYPE_TEXTURE;
        if (blurred && s.made) frame::pass(dev, s.picture.surface, g_blur, {g_raw.texture, static_cast<IDirect3DTexture9*>(distances)}, {1.f / d.Width, 1.f / d.Height}, true);
        frame::drop(g_early);
        g_early = distances;
    }
    frame::drop(target);
}

void combined(IDirect3DDevice9* dev) {
    Shading& s = g_shading[g_now];
    if (!s.made) return;
    float c[4] = {};
    dev->GetPixelShaderConstantF(9, c, 1);
    memcpy(s.tint, c, sizeof s.tint);
    IDirect3DBaseTexture9* scene = nullptr;
    D3DSURFACE_DESC d = {};
    dev->GetTexture(0, &scene);
    if (g_lit && g_motion && scene && scene->GetType() == D3DRTYPE_TEXTURE) {
        g_light.surface->GetDesc(&d);
        if (fit(dev, s.share, d.Width, d.Height, D3DFMT_A16B16G16R16) && shader(dev, g_sunShader, kContactSun)) {
            frame::pass(dev, s.share.surface, g_sunShader, {scene, g_light.texture, g_moving.texture, g_motion, g_mask.texture, g_movers.texture}, {0.5f / d.Width, 0.5f / d.Height}, true, nullptr, 3);
            s.shaded = true;
        }
    }
    frame::drop(scene);
}

void solid(IDirect3DTexture9* depth, IDirect3DTexture9* motion, UINT w, UINT h, const float (&toLast)[16], const float (&view)[2]) {
    g_depth = depth;
    g_vectors = motion;
    g_solidW = w;
    g_solidH = h;
    memcpy(g_toLast, toLast, sizeof g_toLast);
    memcpy(g_view, view, sizeof g_view);
}
static void cover(IDirect3DDevice9* dev) { // which ground can still be seen
    Shading& s = g_shading[g_now];
    const UINT w = g_solidW, h = g_solidH;
    if (!g_depth || !s.made || !g_early || !fit(dev, s.left, w, h, D3DFMT_A2R10G10B10) || !shader(dev, g_leftShader, kContactLeft)) return;
    D3DSURFACE_DESC d;
    s.picture.surface->GetDesc(&d);
    float maps[4][16] = {}; // c4 to c19
    for (UINT i = 0; i < g_mapCount; i++) {
        memcpy(maps[0] + i * 12, g_maps[i].across, 48);
        maps[3][i] = g_maps[i].top;
    }
    const bool shaded = g_mapCount && g_shadowMap && motion::shadowMarks();
    D3DSURFACE_DESC map = {};
    if (shaded) motion::shadowMarks()->GetLevelDesc(0, &map);
    const float rest[4] = {g_view[0], g_view[1], 1 / g_mapHeight, g_mapBias};
    memcpy(maps[3] + 4, rest, sizeof rest);
    frame::pass(dev, s.left.surface, g_leftShader, {g_depth, g_early, s.picture.texture, shaded ? g_shadowMap : nullptr, shaded ? motion::shadowMarks() : nullptr},
                {s.tint[0], s.tint[1], s.tint[2], shaded ? 1.f / map.Width : 0, g_toLast[12], g_toLast[13], 1.f / d.Width, 1.f / d.Height}, true, nullptr, 1 << 2, maps, 4);
    if (fit(dev, g_far, (w + 1) / 2, (h + 1) / 2, D3DFMT_R32F) && shader(dev, g_farShader, kCopy)) frame::pass(dev, g_far.surface, g_farShader, {g_depth}, {}, true);
    else g_vectors = nullptr;
    D3DSURFACE_DESC e;
    static_cast<IDirect3DTexture9*>(g_early)->GetLevelDesc(0, &e);
    if (g_vectors && shader(dev, g_earlyShader, kContactEarly) && fit(dev, s.early, e.Width, e.Height, D3DFMT_R32F)) {
        frame::pass(dev, s.early.surface, g_earlyShader, {g_early, s.shaded ? s.share.texture : nullptr}, {1.f / e.Width, 1.f / e.Height}, true);
    }
    else g_vectors = nullptr;
    s.whole = true;
}

void smoothed(IDirect3DDevice9* dev, IDirect3DTexture9* scene) {
    D3DSURFACE_DESC d;
    IDirect3DSurface9* from = nullptr;
    Shading& s = g_shading[g_now];
    s.split = false;
    if (g_leaveEffects || FAILED(scene->GetSurfaceLevel(0, &from))) return;
    from->GetDesc(&d);
    s.split = fit(dev, s.solid, d.Width, d.Height, D3DFMT_A16B16G16R16F) && fit(dev, g_layer, d.Width, d.Height, D3DFMT_A16B16G16R16F) &&
              SUCCEEDED(dev->StretchRect(from, nullptr, s.solid.surface, nullptr, D3DTEXF_NONE)) && SUCCEEDED(dev->ColorFill(g_layer.surface, nullptr, 0xff000000));
    frame::drop(from);
}

IDirect3DSurface9* layer() { return g_shading[g_now].split && !g_scene ? g_layer.surface : nullptr; }

void composite(IDirect3DDevice9* dev, float nits) {
    frame::drop(g_scene);
    dev->GetTexture(0, &g_scene);
    float c[12][4], hdr[2][4]; // from c37; c216
    frame::drop(g_bloom);
    frame::drop(g_grading);
    dev->GetTexture(1, &g_bloom);
    dev->GetTexture(3, &g_grading);
    dev->GetPixelShaderConstantF(37, c[0], 12);
    dev->GetPixelShaderConstantF(216, hdr[0], 2);
    const float *const mid = c[0], *const bloom = c[1], *const ab = c[6], never = 1e9f;
    const float now[5][4] = {{ab[0], ab[1], mid[0], mid[1]}, {mid[2], mid[3], 0.001f + c[7][2], c[8][3]}, {bloom[0], bloom[1], bloom[2], c[11][2]},
                             {nits ? hdr[0][0] : never, nits ? hdr[0][1] : never, nits ? hdr[0][2] : 1, c[5][3]}, {hdr[1][0], hdr[1][1], hdr[1][2], nits}};
    memcpy(g_curve, now, sizeof g_curve);
    g_seen = g_bloom && g_grading && g_scene;
    cover(dev);
}

const Pictures* off(IDirect3DDevice9* dev, IDirect3DTexture9* screen, UINT w, UINT h) {
    bool ok = shader(dev, g_offShader, kContactOff) && shader(dev, g_belowShader, kContactBelow) && shader(dev, g_foundShader, kContactFound) && shader(dev, g_hidShader, kContactHid) && shader(dev, g_onShader, kContactOn) && fit(dev, g_found, w, h, D3DFMT_A16B16G16R16F) && fit(dev, g_below, (w + 3) / 4, (h + 3) / 4, D3DFMT_A16B16G16R16F) && shader(dev, g_groundShader, kContactGround) && fit(dev, g_ground, w, h, D3DFMT_A16B16G16R16F);
    for (frame::Picture* p : {&g_off, &g_between, &g_done}) ok = ok && fit(dev, *p, w, h, D3DFMT_A2R10G10B10);
    if (!ok) return nullptr;
    const Shading& s = g_shading[g_now];
    float c[16] = {g_seen ? 1.f : 0.f, s.split ? 1.f : 0.f, 0, 0, 0, 0, 0, 0, 0, 0, s.whole ? 1.f : 0.f};
    memcpy(c + 12, g_curve[0], sizeof g_curve[0]);
    frame::pass(dev, g_off.surface, g_offShader, {screen, s.whole ? s.left.texture : nullptr, g_scene, s.split ? s.solid.texture : nullptr, s.shaded ? s.share.texture : nullptr, nullptr, g_bloom, g_grading}, c, false, nullptr, 7 << 1 | 3 << 6, reinterpret_cast<const float(*)[16]>(g_curve[1]));
    static Pictures p;
    p = {g_off.texture, g_between.texture};
    return &p;
}

IDirect3DTexture9* on(IDirect3DDevice9* dev) {
    const Shading &s = g_shading[g_now], &was = g_shading[1 - g_now];
    const bool both = s.split && was.split && s.whole && was.whole && g_vectors;
    float c[16] = {g_seen ? 1.f : 0.f, s.split ? 1.f : 0.f, float(g_alone), both ? 1.f : 0.f, 0, 0, 0, 0, g_w ? 1.f / g_w : 0, g_h ? 1.f / g_h : 0, s.whole ? 1.f : 0.f, was.whole ? 1.f : 0.f};
    memcpy(c + 12, g_curve[0], sizeof g_curve[0]);
    float more[2][16]; // c4 to c11
    memcpy(more[0], g_curve[1], sizeof more[0]);
    memcpy(more[1], g_toLast, sizeof more[1]);
    const struct {
        IDirect3DSurface9* to;
        IDirect3DPixelShader9* shader;
        IDirect3DBaseTexture9* last;
    } passes[] = {{g_below.surface, g_belowShader, g_early}, {g_ground.surface, g_groundShader, g_below.texture}, {g_found.surface, g_foundShader, g_ground.texture}, {g_ground.surface, g_hidShader, g_found.texture}, {g_done.surface, g_onShader, both ? g_ground.texture : g_found.texture}};
    const auto run = [&](const auto& p) {
        const bool ground = p.shader == g_groundShader;
        if (both || p.to == g_found.surface || p.shader == g_onShader) frame::pass(dev, p.to, p.shader,
                    {g_between.texture, ground ? s.early.texture : nullptr, ground ? was.early.texture : nullptr, s.left.texture, was.left.texture, g_way.texture, g_bloom, g_grading, s.split ? g_layer.texture : nullptr, s.split ? s.solid.texture : nullptr,
                     both ? was.solid.texture : nullptr, both ? g_vectors : nullptr, both ? g_far.texture : nullptr, both && s.shaded ? s.share.texture : nullptr, both && was.shaded ? was.share.texture : nullptr,
                     p.last}, c, false, nullptr, 255 << 3 | 3 << 13 | (p.last == g_below.texture ? 1 << 15 : 0), more, 2);
    };
    for (const auto& p : passes) run(p);
#ifdef TP_RECORD
    IDirect3DTexture9* const steps[] = {g_off.texture, g_between.texture, g_done.texture};
    memcpy(g_steps, steps, sizeof steps);
    runVariants(dev, run, passes);
#endif
    return g_done.texture;
}

void next([[maybe_unused]] IDirect3DDevice9* dev) {
#ifdef TP_RECORD
    keepForTests(dev);
#endif
    g_now = 1 - g_now;
    g_shading[g_now].made = g_shading[g_now].shaded = g_shading[g_now].whole = g_shading[g_now].split = g_lit = g_seen = false;
    g_motion = g_vectors = g_depth = nullptr;
    g_mapCount = 0;
    frame::drop(g_shadowMap);
    frame::drop(g_scene);
    frame::drop(g_gameMask);
    frame::drop(g_early);
}

float back() { return (g_at < 0 ? g_now * 100 : g_at) / 100.f; }
void effectsAt(int hundredths, int alone) {
    g_at = hundredths;
    g_alone = alone;
}

void leaveOut(bool shading, bool effects) {
    g_leaveOut = shading;
    g_leaveEffects = effects;
}

void release() {
    frame::drop(g_bloom);
    frame::drop(g_grading);
    frame::drop(g_gameMask);
    frame::drop(g_ways);
    frame::drop(g_early);
    frame::drop(g_scene);
    frame::drop(g_shadowMap);
    g_mapCount = 0;
    g_vectors = g_depth = nullptr;
    g_seen = g_lit = false;
    for (Shading& s : g_shading) {
        s.picture.free();
        s.left.free();
        s.solid.free();
        s.share.free();
        s.early.free();
        s.made = s.shaded = s.whole = s.split = false;
    }
    for (frame::Picture* p : {&g_movers, &g_moving, &g_mask, &g_light, &g_layer, &g_raw, &g_way, &g_off, &g_between, &g_done, &g_far, &g_found, &g_below, &g_ground}) p->free();
    for (auto* s : {&g_movingShader, &g_maskShader, &g_sunShader, &g_leftShader, &g_moversShader, &g_occlusion, &g_blur, &g_wayShader, &g_offShader, &g_onShader, &g_foundShader, &g_hidShader, &g_belowShader, &g_groundShader, &g_earlyShader, &g_farShader}) frame::drop(*s);
}

} // namespace contact
