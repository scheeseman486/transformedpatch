#include "temporal.h"

#include "scaled.h"
#include "shaders.h"
#include "upscale.h"
#include "wheels.h"

#include <math.h>
#include <string.h>

namespace temporal {

namespace {

frame::Log g_log;
bool g_installed, g_on;

DWORD frameNumber() { return *reinterpret_cast<const DWORD*>(0xbc0d54); }

// ---------------------------------------------------------------- the camera

constexpr int kViews = 4;
// Places for the camera, one after the other: 8 for each pixel shown, as AMD and Nvidia have it.
int steps() { return scaled::on() ? int(ceilf(8 / (scaled::share() * scaled::share()) - 0.01f)) : 8; }

float halton(int i, int base) { // evenly spread from the first few on
    float f = 1, r = 0;
    for (; i; i /= base) {
        f /= base;
        r += f * (i % base);
    }
    return r;
}

struct Moved { // the cameras moved in this frame
    float view[16];
    Shift shift;
} g_moved[kViews];
int g_movedCount, g_solid; // g_solid: solid scenes begun in this frame
struct Lens { // their cameras, not moved
    float view[16], projection[16];
} g_lenses[kViews];
DWORD g_frame;

struct History {
    frame::Picture pictures[2]; // the antialiased scene
    frame::Picture light[2];    // its true light, a quarter of the size
    UINT w, h;       // as drawn
    UINT toW, toH;   // as shown: larger while scaled.h is on
    int now;
    const void* scene; // the game's picture. Only compared
    DWORD frame; // when it was last added to
} g_history[kViews];

using SetProjection = void(__cdecl*)(BYTE* renderer, const float* projection);
const auto o_SetProjection = reinterpret_cast<SetProjection>(0x420c80);

// Every pass of a view asks for the same projection. The first is the solid scene's. Only cameras that got their
// antialiasing in the last frame are moved: without it, moving would show.
void __cdecl setProjection(BYTE* renderer, const float* projection) {
    const DWORD* const lens = *static_cast<DWORD* const*>(__builtin_frame_address(0)); // the game's function that called this
    const float* const view = reinterpret_cast<const float*>(renderer + 0x7f0);
    const bool solid = lens[1] == 0x63d368, last = lens[1] == 0x637413;
    if (solid) wheels::sceneStarts(view, projection);
    if (last) {
        wheels::lastStage(view);
        motion::lastStage();
    }
    if (!g_on) return o_SetProjection(renderer, projection);
    const DWORD now = frameNumber();
    if (now != g_frame) {
        g_frame = now;
        g_movedCount = g_solid = 0;
    }
    if (solid && g_solid < kViews) {
        memcpy(g_lenses[g_solid].view, view, sizeof g_lenses[0].view);
        memcpy(g_lenses[g_solid].projection, projection, sizeof g_lenses[0].projection);
        const History& h = g_history[g_solid++];
        if (h.w && h.frame + 1 == now && (h.w != h.toW) == scaled::on() && g_movedCount < kViews) {
            Moved& m = g_moved[g_movedCount++];
            memcpy(m.view, view, sizeof m.view);
            const int i = now % steps() + 1;
            const float x = halton(i, 2) - 0.5f, y = halton(i, 3) - 0.5f;
            // Direct3D 9 has a pixel's middle on its corner, which is somewhere else for larger ones. The second part puts the
            // enlarged scene where the game would have drawn it.
            m.shift = {x * 2 / h.w + (1.f / h.toW - 1.f / h.w), y * 2 / h.h - (1.f / h.toH - 1.f / h.h), x, -y};
        }
    }
    for (int i = 0; i < g_movedCount; i++) {
        if (memcmp(g_moved[i].view, view, sizeof g_moved[i].view)) continue;
        alignas(16) float p[16];
        memcpy(p, projection, sizeof p);
        p[8] += g_moved[i].shift.x * p[11];
        p[9] += g_moved[i].shift.y * p[11];
        return o_SetProjection(renderer, p);
    }
    o_SetProjection(renderer, projection);
}

IDirect3DPixelShader9 *g_shader, *g_light, *g_glow;

// What the upscalers want to know of a camera. The engine's matrices are for points written as rows.
upscale::Camera camera(const Lens& l) {
    const float *v = l.view, *p = l.projection, side = p[11] < 0 ? -1.f : 1.f; // which way along its third axis the camera looks
    const float a = p[10] * side, b = p[14];                                   // depth = a + b / distance
    upscale::Camera c = {};
    for (int i = 0; i < 3; i++) {
        c.right[i] = v[i * 4];
        c.up[i] = v[i * 4 + 1];
        c.ahead[i] = v[i * 4 + 2] * side;
        c.at[i] = -(v[12] * v[i * 4] + v[13] * v[i * 4 + 1] + v[14] * v[i * 4 + 2]);
    }
    c.nearest = -b / a;
    c.farthest = a > 1 ? b / (1 - a) : 1e6f;
    c.fov = 2 * atanf(1 / fabsf(p[5]));
    c.aspect = fabsf(p[5] / p[0]);
    return c;
}

float g_wantBias, g_bias, g_gameBias[16]; // g_bias: what is on now

void setBias(IDirect3DDevice9* dev, DWORD i) {
    const float v = g_gameBias[i] + g_bias;
    DWORD bits;
    memcpy(&bits, &v, sizeof bits);
    frame::raw.SetSamplerState(dev, i, D3DSAMP_MIPMAPLODBIAS, bits);
}

void free(History& h) {
    for (auto& p : h.pictures) p.free();
    for (auto& p : h.light) p.free();
    h = {};
}

} // namespace

void occlusion(IDirect3DDevice9* dev, const Scene& scene, const contact::Quad& q, bool blurred) {
    D3DSURFACE_DESC d;
    if (!g_on || !upscale::active() || scene.view < 0 || scene.view >= kViews || !scene.motion || FAILED(scene.motion->GetLevelDesc(0, &d))) return;
    upscale::occlusion(dev, {scene.view, nullptr, nullptr, scene.motion, scene.depth, d.Width, d.Height, scene.shift, scene.follows, camera(g_lenses[scene.view])}, q, blurred);
}

IDirect3DTexture9* textureOf(IDirect3DSurface9* s) {
    IDirect3DTexture9* t = nullptr;
    if (s && FAILED(s->GetContainer(__uuidof(IDirect3DTexture9), reinterpret_cast<void**>(&t)))) t = nullptr;
    return t;
}

bool install(const motion::Patch& patch, frame::Log log) {
    g_log = log;
    g_installed = patch.call(0x425f82, 0x420c80, reinterpret_cast<const void*>(setProjection), "camera projection");
    return g_installed;
}

void want(bool on) { g_on = on && g_installed; }
bool on() { return g_on; }

Shift shiftOf(const float* view) {
    if (g_on && g_frame == frameNumber())
        for (int i = 0; i < g_movedCount; i++) {
            const float* const m = g_moved[i].view;
            bool same = true;
            for (int r = 0; r < 3; r++)
                for (int k = 0; k < 4; k++) same = same && view[r * 4 + k] == m[k * 4 + r];
            if (same) return g_moved[i].shift;
        }
    return {};
}

void resolve(IDirect3DDevice9* dev, const Scene& scene) {
    if (scene.view < 0 || scene.view >= kViews) return;
    IDirect3DSurface9* target = nullptr;
    dev->GetRenderTarget(0, &target);
    IDirect3DTexture9 *colour = textureOf(target), *distance = scene.depth;
    History& h = g_history[scene.view];
    D3DSURFACE_DESC d = {};
    if (target) target->GetDesc(&d);
    if (upscale::active()) {
        const upscale::Camera eye = camera(g_lenses[scene.view]);
        static bool said;
        if (!said) g_log("upscaler: view %ux%u format %d, near %g, far %g, fov %g, aspect %g, at %g %g %g", d.Width, d.Height, d.Format, eye.nearest, eye.farthest, eye.fov, eye.aspect, eye.at[0], eye.at[1], eye.at[2]);
        said = true;
        IDirect3DTexture9* const whole = scaled::game(colour); // the game's own, which the result goes to
        const float across = float(d.Width), down = float(d.Height);
        const bool done = d.Format == D3DFMT_A16B16G16R16F && upscale::run(dev, {scene.view, colour, whole, scene.motion, distance, d.Width, d.Height, scene.shift, scene.follows, eye});
        if (done) {
            h.w = d.Width;
            h.h = d.Height;
            whole->GetLevelDesc(0, &d);
            h.toW = d.Width;
            h.toH = d.Height;
            h.frame = frameNumber();
        }
        scaled::finish(dev, done, scene.shift.jitterX / across, scene.shift.jitterY / down);
        wheels::blur(dev, whole, done && scaled::on() ? 0 : scene.shift.jitterX, done && scaled::on() ? 0 : scene.shift.jitterY); // the generated picture gets them too
        upscale::finished(dev, whole);
        frame::drop(colour);
        frame::drop(target);
        return;
    }
    if (!g_shader) {
        const HRESULT a = frame::raw.CreatePixelShader(dev, kTemporal, &g_shader), b = frame::raw.CreatePixelShader(dev, kTemporalLight, &g_light),
                      c = frame::raw.CreatePixelShader(dev, kTemporalGlow, &g_glow);
        g_log("antialiasing: %08lx %08lx %08lx", a, b, c);
    }
    if (colour && distance && g_shader && (h.w != d.Width || h.h != d.Height)) {
        free(h);
        bool ok = true;
        for (auto& p : h.pictures) ok = ok && SUCCEEDED(p.make(dev, d.Width, d.Height, D3DFMT_A16B16G16R16F));
        for (auto& p : h.light) ok = ok && SUCCEEDED(p.make(dev, d.Width / 4, d.Height / 4, D3DFMT_A16B16G16R16F));
        g_log("antialiasing: view %d, %ux%u: %s", scene.view, d.Width, d.Height, ok ? "ok" : "FAILED");
        if (ok) h.w = h.toW = d.Width, h.h = h.toH = d.Height;
    }
    if (colour && distance && g_shader && h.w) {
        const DWORD now = frameNumber();
        const float W = float(h.w), H = float(h.h);
        const bool known = scene.follows && h.frame + 1 == now;
        const frame::Picture &from = h.pictures[h.now], &to = h.pictures[1 - h.now];
        const float c[16] = {W, H, 1 / W, 1 / H, scene.shift.jitterX, scene.shift.jitterY, known ? 1.f : 0.f, 0.1f, frame::wants().hdr ? 4.f : 1.f};
        frame::pass(dev, to.surface, g_shader, {colour, scene.motion, distance, from.texture, frame::exposure()}, c, true, nullptr, 1 << 3);
        frame::pass(dev, h.light[1 - h.now].surface, g_light, {colour, scene.motion, h.light[h.now].texture}, c, true, nullptr, 1 | 1 << 2);
        dev->StretchRect(to.surface, nullptr, target, nullptr, D3DTEXF_NONE);
        h.now = 1 - h.now;
        h.frame = now;
        h.scene = colour;
    }
    frame::drop(colour);
    frame::drop(target);
}

void glow(IDirect3DDevice9* dev) {
    IDirect3DBaseTexture9* scene = nullptr;
    IDirect3DSurface9* target = nullptr;
    dev->GetTexture(0, &scene);
    dev->GetRenderTarget(0, &target);
    for (const History& h : g_history) {
        if (!scene || !target || h.scene != scene || h.frame != frameNumber()) continue;
        const float W = float(h.w), H = float(h.h);
        frame::pass(dev, target, g_glow, {static_cast<IDirect3DTexture9*>(scene), h.pictures[h.now].texture, h.light[h.now].texture}, {W, H, 1 / W, 1 / H}, true, nullptr, 3);
        break;
    }
    frame::drop(scene);
    frame::drop(target);
}

void wantMipBias(float bias) { g_wantBias = bias; }

void mipBias(IDirect3DDevice9* dev, bool scene) {
    const float b = scene && g_on && upscale::wanted() != upscale::Method::None ? g_wantBias + scaled::bias() : 0;
    if (b == g_bias) return;
    g_bias = b;
    for (DWORD i = 0; i < 16; i++) setBias(dev, i);
}

bool gameMipBias(IDirect3DDevice9* dev, DWORD sampler, DWORD value) {
    if (sampler >= 16) return false;
    memcpy(&g_gameBias[sampler], &value, sizeof value);
    setBias(dev, sampler);
    return true;
}

void release() {
    g_bias = 0; // a reset puts every sampler back
    memset(g_gameBias, 0, sizeof g_gameBias);
    upscale::release();
    for (History& h : g_history) free(h);
    frame::drop(g_shader);
    frame::drop(g_light);
    frame::drop(g_glow);
    g_movedCount = 0;
}

} // namespace temporal
