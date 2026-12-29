#include "wheels.h"

#include "frame.h"
#include "motion.h"
#include "scaled.h"
#include "shaders.h"
#include "temporal.h"

#include <algorithm>
#include <math.h>
#include <string.h>
#include <utility>

namespace wheels {

namespace {

constexpr float kPi = 3.14159265f;
// How long a wheel is blurred for, in seconds: each way from where it is, less and less. Two spokes of five are 72 degrees apart,
// and a wheel with five seems to turn backwards from 36 degrees a frame on. At 60 frames per second it is blurred over 72 by then.
constexpr float kTime = 1 / 30.f;

frame::Log g_log;
bool g_installed, g_on;
Counts g_counts;

template <class T> T& at(const void* base, UINT offset) { return *reinterpret_cast<T*>(const_cast<BYTE*>(static_cast<const BYTE*>(base)) + offset); }
DWORD frameNumber() { return *reinterpret_cast<const DWORD*>(0xbc0d54); }

// ---------------------------------------------------------------- the game's cars, on the game's thread

// The game moves its cars on one thread while another draws them as they were a frame ago. So the places of their wheels are written
// down here, and what is drawn is looked up among the last few. The drawing thread never touches the game's own cars.
constexpr int kWheels = 10, kCars = 16, kPlaces = 4;

struct Place {
    float axle[3], up[3], at[3];
    float rate;  // radians a second
    bool turned; // is it anywhere else than where it started? Then parts of the axle that don't turn can be told apart
};
struct Wheel {
    const BYTE* node; // what it hangs on in the car's model
    float radius;     // as the car's own numbers have it
    float rate;
    Place places[kPlaces];
    UINT count;
};
struct Racer {
    const BYTE* racer;
    DWORD frame; // when the game last moved it
    UINT life;   // one more after it stood still: there may be another race since, with another car in the same place in memory
    bool rolls;  // it was a car then, and not a boat or a plane
    const void* tread; // the material of its treads, if it has any
    float slides;      // how fast their picture goes along them, in its own heights a second
    Wheel wheels[kWheels];
} g_moved[kCars];
SRWLOCK g_lock = SRWLOCK_INIT; // for g_moved

const BYTE* g_rolled; // the car whose wheels were turned since this was last looked at

void __fastcall turnWheels(BYTE* car, void*, float time) {
    reinterpret_cast<void(__thiscall*)(BYTE*, float)>(0x7b6e00)(car, time);
    g_rolled = car;
}

const BYTE* nodeOf(const BYTE* car, int i) { return at<const BYTE*>(car, 0x284 + i * 0x470); }

// The game moves on one racer: what drives, and then what is to be seen of it. What was to be seen until now is what will be drawn.
void __fastcall moveRacer(BYTE* racer, void*, float time) {
    const BYTE* const car = racer + 0x40;
    Racer *r = nullptr, *room = nullptr;
    for (Racer& o : g_moved) {
        if (o.racer == racer) r = &o;
        if (!room || !o.racer || (room->racer && o.frame < room->frame)) room = &o;
    }
    if (r && r->rolls) {
        AcquireSRWLockExclusive(&g_lock);
        for (int i = 0; i < kWheels; i++) {
            Wheel& w = r->wheels[i];
            if (!w.node || nodeOf(car, i) != w.node) continue;
            Place& p = w.places[w.count++ % kPlaces];
            memcpy(p.axle, w.node + 0x100, sizeof p.axle);
            memcpy(p.up, w.node + 0x110, sizeof p.up);
            memcpy(p.at, w.node + 0x130, sizeof p.at);
            p.rate = w.rate;
            p.turned = at<float>(w.node, 0xd4) < 0.98f; // its own matrix, on the car
        }
        ReleaseSRWLockExclusive(&g_lock);
    }

    g_rolled = nullptr;
    reinterpret_cast<void(__thiscall*)(BYTE*, float)>(0x6bfc30)(racer, time);

    const BYTE* const body = at<const BYTE*>(car, 0x38);
    AcquireSRWLockExclusive(&g_lock);
    if (!r) {
        r = room;
        memset(r, 0, sizeof *r);
        r->racer = racer;
    }
    if (frameNumber() - r->frame > 30) r->life++;
    r->frame = frameNumber();
    r->rolls = g_rolled == car && body && !at<int>(car, 4);
    r->tread = nullptr;
    if (r->rolls) {
        if (const BYTE* const first = at<const BYTE*>(body, 0x2f4)) { // as 0x7b7220 has it
            r->tread = at<const void*>(car, 0x301c);
            r->slides = *reinterpret_cast<const float*>(0xb8d530) * at<float>(first, 0x6c);
        }
        const BYTE* const numbers = at<const BYTE*>(body, 0x320);
        for (int i = 0; i < kWheels; i++) {
            const int which = reinterpret_cast<const int*>(0xb8d4b8)[i * 2]; // of the four it really drives on
            const BYTE *const node = nodeOf(car, i), *const wheel = which >= 0 && which < 4 ? at<const BYTE*>(body, 0x2f4 + which * 4) : nullptr;
            Wheel& w = r->wheels[i];
            if (!node || !wheel) w = {};
            else if (w.node != node) w = {node};
            if (!w.node) continue;
            w.radius = numbers ? at<float>(numbers, 0xe8 + which * 0x90) : 0.3f;
            w.rate = at<float>(wheel, 0xc);
        }
    }
    ReleaseSRWLockExclusive(&g_lock);
}

// ---------------------------------------------------------------- what is known of them, on the drawing thread, as all that follows

constexpr int kParts = 128, kRings = 40, kSectors = 32, kSides = 16;
constexpr float kRing = 0.025f;

struct Shape { // how far along the axle it goes, by how far from it
    float from[kRings], to[kRings], radius; // radius 0: not known
    void clear() {
        for (float& f : from) f = 1e9f;
        for (float& t : to) t = -1e9f;
        radius = 0;
    }
    void add(const Shape& s, float off) {
        for (int i = 0; i < kRings; i++) {
            from[i] = std::min(from[i], s.from[i] + off);
            to[i] = std::max(to[i], s.to[i] + off);
        }
        radius = std::max(radius, s.radius);
    }
    // Where its sides are between two distances from the axle, in radii. False if it has no points there.
    bool sides(float a, float b, float& low, float& high) const {
        low = 1e9f;
        high = -1e9f;
        for (int i = int(a * radius / kRing); i <= int(b * radius / kRing) && i < kRings; i++) {
            low = std::min(low, from[i]);
            high = std::max(high, to[i]);
        }
        return high > low;
    }
};

struct ModelPart { // whether this command of this model draws a wheel
    const void* model;
    DWORD command;
    int wheel;    // or -1
    DWORD looked; // how often, in vain
    DWORD last;   // when
    UINT life;    // the car's, when this was last sure to be the same
    Points points;
    Shape shape;
};
struct Car {
    const BYTE* racer;
    const void* entity; // what the renderer calls it. Found out from its first wheel that is drawn
    const void* before; // and what it was in its last life
    UINT life;
    ModelPart parts[kParts];
    int partCount;
} g_cars[kCars];
Racer g_racers[kCars]; // a copy for the view being drawn
int g_strangers;       // cars without an entity yet
DWORD g_frame = 1;
int g_measured; // in this frame

void forgetParts(Car& c) {
    memset(c.parts, 0, sizeof c.parts);
    c.partCount = 0;
}

void forget(Car& c, const BYTE* racer) {
    memset(&c, 0, sizeof c);
    c.racer = racer;
}

void lookAtRacers() {
    AcquireSRWLockShared(&g_lock);
    memcpy(g_racers, g_moved, sizeof g_racers);
    ReleaseSRWLockShared(&g_lock);
    g_strangers = 0;
    for (int i = 0; i < kCars; i++) {
        Car& c = g_cars[i];
        if (c.racer != g_racers[i].racer) forget(c, g_racers[i].racer);
        else if (c.life != g_racers[i].life && c.entity) c.before = std::exchange(c.entity, nullptr);
        c.life = g_racers[i].life;
        g_strangers += g_racers[i].rolls && !c.entity;
    }
}

bool close(const float* a, const float* b, float most) { return fabsf(a[0] - b[0]) < most && fabsf(a[1] - b[1]) < most && fabsf(a[2] - b[2]) < most; }

const Place* placeOf(const Wheel& w, const float* world) {
    for (UINT i = 0; i < kPlaces && i < w.count; i++)
        if (close(world + 12, w.places[i].at, 0.001f) && close(world, w.places[i].axle, 0.001f)) return &w.places[i];
    return nullptr;
}
const Place* lastOf(const Wheel& w) { return w.count ? &w.places[(w.count - 1) % kPlaces] : nullptr; }

int carOf(const Part& p) {
    for (int i = 0; i < kCars; i++)
        if (g_cars[i].entity == p.entity) return i;
    if (!g_strangers) return -1;
    for (int i = 0; i < kCars; i++) {
        if (!g_racers[i].rolls || g_cars[i].entity) continue;
        for (const Wheel& w : g_racers[i].wheels) {
            const Place* const last = lastOf(w);
            if (last && !close(p.world + 12, last->at, 8)) break; // of another car
            if (!placeOf(w, p.world)) continue;
            if (g_cars[i].before != p.entity) forgetParts(g_cars[i]);
            g_cars[i].entity = p.entity;
            g_strangers--;
            return i;
        }
    }
    return -1;
}

// How large it is, from its points: nothing else in the game tells.
void measure(IDirect3DDevice9* dev, const Part& p, Shape& shape) {
    IDirect3DVertexDeclaration9* layout = nullptr;
    IDirect3DVertexBuffer9* points = nullptr;
    UINT start = 0, each = 0, n = 0;
    int offset = -1;
    D3DVERTEXELEMENT9 e[MAXD3DDECLLENGTH + 1];
    D3DVERTEXBUFFER_DESC d;
    if (SUCCEEDED(dev->GetVertexDeclaration(&layout)) && layout && SUCCEEDED(layout->GetDeclaration(e, &n)))
        for (UINT i = 0; i + 1 < n; i++)
            if (e[i].Usage == D3DDECLUSAGE_POSITION && !e[i].UsageIndex && !e[i].Stream && e[i].Type == D3DDECLTYPE_FLOAT3) offset = e[i].Offset;
    dev->GetStreamSource(0, &points, &start, &each);
    const Points& q = p.points;
    const ULONGLONG from = start + ULONGLONG(q.base + q.first) * each;
    const float *const w = p.world, wide = sqrtf(w[0] * w[0] + w[1] * w[1] + w[2] * w[2]), high = sqrtf(w[4] * w[4] + w[5] * w[5] + w[6] * w[6]);
    IDirect3DIndexBuffer9* order = nullptr;
    dev->GetIndices(&order);
    D3DINDEXBUFFER_DESC id;
    BYTE *all = nullptr, *corners = nullptr;
    shape.clear();
    const bool list = q.type == D3DPT_TRIANGLELIST;
    const UINT used = list ? q.prims * 3 : q.prims + 2;
    if (offset >= 0 && points && order && each && q.count && q.count < 20000 && q.prims < 40000 && (list || q.type == D3DPT_TRIANGLESTRIP) &&
        SUCCEEDED(points->GetDesc(&d)) && d.Pool == D3DPOOL_MANAGED && from + ULONGLONG(q.count) * each <= d.Size && // others may not be read
        SUCCEEDED(order->GetDesc(&id)) && id.Pool == D3DPOOL_MANAGED && (ULONGLONG(q.start) + used) * (id.Format == D3DFMT_INDEX32 ? 4 : 2) <= id.Size &&
        SUCCEEDED(points->Lock(0, 0, reinterpret_cast<void**>(&all), D3DLOCK_READONLY))) {
        if (SUCCEEDED(order->Lock(0, 0, reinterpret_cast<void**>(&corners), D3DLOCK_READONLY))) {
            static float low[kRings][kSectors], top[kRings][kSectors];
            for (auto& r : low) for (float& v : r) v = 1e9f;
            for (auto& r : top) for (float& v : r) v = -1e9f;
            for (UINT i = 0; i < q.prims; i++) {
                float v[3][3];
                bool good = true;
                for (UINT k = 0; k < 3; k++) {
                    const UINT at = q.start + (list ? i * 3 : i) + k, c = id.Format == D3DFMT_INDEX32 ? reinterpret_cast<const DWORD*>(corners)[at] : reinterpret_cast<const WORD*>(corners)[at];
                    good = good && c >= q.first && c - q.first < q.count;
                    if (!good) break;
                    memcpy(v[k], all + from + (c - q.first) * each + offset, sizeof v[k]);
                    v[k][0] *= wide, v[k][1] *= high, v[k][2] *= high;
                    good = fabsf(v[k][0]) < 5 && fabsf(v[k][1]) < 5 && fabsf(v[k][2]) < 5;
                }
                if (!good) continue;
                float longest = 0;
                for (int k = 0; k < 3; k++) {
                    const float *a = v[k], *b = v[(k + 1) % 3];
                    longest = std::max(longest, sqrtf((a[0] - b[0]) * (a[0] - b[0]) + (a[1] - b[1]) * (a[1] - b[1]) + (a[2] - b[2]) * (a[2] - b[2])));
                    shape.radius = std::max(shape.radius, sqrtf(a[1] * a[1] + a[2] * a[2]));
                }
                const int steps = std::clamp(int(longest / (kRing / 2)) + 1, 1, 48);
                for (int s = 0; s <= steps; s++)
                    for (int t = 0; s + t <= steps; t++) {
                        const float f = float(s) / steps, g = float(t) / steps, h = 1 - f - g;
                        const float x = v[0][0] * h + v[1][0] * f + v[2][0] * g, y = v[0][1] * h + v[1][1] * f + v[2][1] * g, z = v[0][2] * h + v[1][2] * f + v[2][2] * g;
                        const float round = y / (fabsf(y) + fabsf(z) + 1e-9f); // -1 to 1 on either side
                        const int ring = std::min(int(sqrtf(y * y + z * z) / kRing), kRings - 1), sector = std::min(int((round + 1) * (kSectors / 4)), kSectors / 2 - 1) + (z < 0 ? kSectors / 2 : 0);
                        low[ring][sector] = std::min(low[ring][sector], x);
                        top[ring][sector] = std::max(top[ring][sector], x);
                    }
            }
            // As far as an eighth of the way round it goes, so that it is the spokes that count, and not a bolt.
            for (int i = 0; i < kRings; i++) {
                std::sort(low[i], low[i] + kSectors);
                std::sort(top[i], top[i] + kSectors, [](float a, float b) { return a > b; });
                const int filled = int(std::count_if(low[i], low[i] + kSectors, [](float v) { return v < 1e8f; }));
                if (!filled) continue;
                shape.from[i] = low[i][std::min(4, filled - 1)];
                shape.to[i] = top[i][std::min(4, filled - 1)];
            }
            order->Unlock();
        }
        points->Unlock();
    }
    frame::drop(order);
    if (!shape.radius) g_counts.unmeasured++;
    frame::drop(points);
    frame::drop(layout);
}

// Which of its wheels this is, or null.
const ModelPart* wheelPart(IDirect3DDevice9* dev, int car, const Part& p) {
    Car& c = g_cars[car];
    const Racer& r = g_racers[car];
    if (c.partCount > kParts * 3 / 4) forgetParts(c);
    ModelPart* m = nullptr;
    for (UINT i = (reinterpret_cast<DWORD>(p.model) >> 4) * 31 + p.command / 4;; i++) {
        m = &c.parts[i % kParts];
        if (!m->model || (m->model == p.model && m->command == p.command)) break;
    }
    if (!m->model) {
        c.partCount++;
        *m = {p.model, p.command, -1, 0, 0, c.life, p.points};
    }
    if (m->life != c.life) {
        if (memcmp(&m->points, &p.points, sizeof p.points)) *m = {p.model, p.command, -1, 0, 0, 0, p.points};
        m->life = c.life;
    }
    if (m->wheel >= 0) {
        const Place* const last = lastOf(r.wheels[m->wheel]);
        if (last && close(p.world + 12, last->at, 8)) return m;
        m->wheel = -1; // something else is where it was
        m->looked = 0;
    }
    if (m->last == g_frame || (m->looked > 3 && (g_frame + p.command / 4) % 64)) return nullptr;
    m->last = g_frame;
    for (int i = 0; i < kWheels; i++) {
        const Place* const at = placeOf(r.wheels[i], p.world);
        if (!at) continue;
        if (!at->turned) return nullptr;
        if (!close(p.world + 4, at->up, 0.001f)) continue;
        if (g_measured == 6) return nullptr; // the rest in the next frames: a race starts with a hundred of them
        g_measured++;
        measure(dev, p, m->shape);
        m->wheel = i;
        return m;
    }
    m->looked++;
    return nullptr;
}

// ---------------------------------------------------------------- treads

constexpr int kPictures = 3, kSteps = 64; // colour, normals, shine: all that slides
struct Tread {
    IDirect3DTexture9 *game[kPictures], *ours[kPictures];
    UINT w[kPictures], h[kPictures];
    DWORD bright[kPictures]; // read as sRGB
    int wanted, made;        // how far they are to be blurred, and are, in steps up to a link each way. 0: not at all
    DWORD seen;
    bool failed;
} g_treads[kCars];
const Tread* g_lent; // its pictures are in the place of the game's

void forget(Tread& t) {
    for (int i = 0; i < kPictures; i++) {
        frame::drop(t.game[i]);
        frame::drop(t.ours[i]);
    }
    t = {};
}

// Those that are there are from the frame before, when it may have been a little faster or slower.
void lend(IDirect3DDevice9* dev, int car) {
    Tread& t = g_treads[car];
    t.wanted = int(std::min(fabsf(g_racers[car].slides) * kTime, 1.f) * kSteps + 0.5f);
    t.seen = g_frame;
    if (t.wanted < 2) return;
    for (int i = 0; i < kPictures; i++) {
        IDirect3DBaseTexture9* now = nullptr;
        dev->GetTexture(i, &now);
        if (now == t.game[i]) {
            frame::drop(now);
            continue;
        }
        forget(t); // another car's
        t.seen = g_frame;
        for (int k = 0; k < kPictures; k++) {
            D3DSURFACE_DESC d;
            IDirect3DBaseTexture9* own = nullptr;
            dev->GetTexture(k, &own);
            if (!own || own->GetType() != D3DRTYPE_TEXTURE) t.failed = true;
            else {
                t.game[k] = static_cast<IDirect3DTexture9*>(std::exchange(own, nullptr));
                if (FAILED(t.game[k]->GetLevelDesc(0, &d)) || d.Usage) t.failed = true;
                t.w[k] = d.Width;
                t.h[k] = d.Height;
                dev->GetSamplerState(k, D3DSAMP_SRGBTEXTURE, &t.bright[k]);
            }
            frame::drop(own);
        }
        frame::drop(now);
        return;
    }
    if (!t.made || t.failed) return;
    for (int i = 0; i < kPictures; i++) frame::raw.SetTexture(dev, i, t.ours[i]);
    g_lent = &t;
}

IDirect3DPixelShader9 *g_link, *g_links;
frame::Picture g_between;

bool makeTread(IDirect3DDevice9* dev, Tread& t) {
    if (!g_link && FAILED(frame::raw.CreatePixelShader(dev, kTreadShort, &g_link))) return false;
    if (!g_links && FAILED(frame::raw.CreatePixelShader(dev, kTreadLong, &g_links))) return false;
    for (int i = 0; i < kPictures; i++)
        if (!t.ours[i] && FAILED(frame::raw.CreateTexture(dev, t.w[i], t.h[i], 0, D3DUSAGE_RENDERTARGET | D3DUSAGE_AUTOGENMIPMAP, D3DFMT_A8R8G8B8, D3DPOOL_DEFAULT, &t.ours[i], nullptr))) return false;
    return true;
}

void blurTreads(IDirect3DDevice9* dev) {
    for (Tread& t : g_treads) {
        if (t.seen != g_frame || t.wanted < 2 || t.wanted == t.made || t.failed || !t.game[0]) continue;
        t.failed = !makeTread(dev, t);
        frame::Ours ours(dev);
        for (int i = 0; i < kPictures && ours && !t.failed; i++) {
            D3DSURFACE_DESC d = {};
            if (g_between.surface) g_between.surface->GetDesc(&d);
            if (d.Width != t.w[i] || d.Height != t.h[i]) {
                g_between.free();
                t.failed = FAILED(g_between.make(dev, t.w[i], t.h[i], D3DFMT_A16B16G16R16F));
            }
            IDirect3DSurface9* to = nullptr;
            t.failed = t.failed || FAILED(t.ours[i]->GetSurfaceLevel(0, &to));
            if (t.failed) break;
            const float how[4] = {float(t.wanted) / kSteps};
            const RECT all = {0, 0, LONG(t.w[i]), LONG(t.h[i])};
            for (int last = 0; last < 2; last++) {
                ours.from(0, nullptr, true);
                ours.to(last ? to : g_between.surface);
                ours.from(0, last ? g_between.texture : t.game[i], true);
                frame::raw.SetSamplerState(dev, 0, D3DSAMP_ADDRESSV, D3DTADDRESS_WRAP);
                frame::raw.SetSamplerState(dev, 0, D3DSAMP_SRGBTEXTURE, last ? 0 : t.bright[i]); // light is averaged, not its code
                dev->SetRenderState(D3DRS_SRGBWRITEENABLE, last && t.bright[i]);
                frame::raw.SetPixelShader(dev, last ? g_links : g_link);
                dev->SetPixelShaderConstantF(0, how, 1);
                ours.draw(all, t.w[i], t.h[i]);
            }
            to->Release();
        }
        if (t.failed || !ours) {
            g_log("wheels: no blur for treads");
            t.failed = true;
            continue;
        }
        if (!t.made) g_log("wheels: treads, pictures of %ux%u", t.w[0], t.h[0]);
        t.made = t.wanted;
    }
}

// ---------------------------------------------------------------- the wheels of a view

struct Seen { // a part of a wheel, to be drawn once more
    int car, wheel;
    float world[16], arc; // arc: how far it is blurred each way
    float usual;          // the radius by the car's own numbers
    Shape shape;
    Points points;
    UINT start, each;
    IDirect3DVertexBuffer9* vertices;
    IDirect3DIndexBuffer9* indices;
    IDirect3DVertexDeclaration9* layout;
};
constexpr int kSeen = 160, kBlurred = 48;
struct View {
    float view[16], projection[16];
    Seen seen[kSeen];
    int count;
    IDirect3DTexture9* depth;
} g_views[4];
int g_viewCount, g_now = -1, g_next = -1; // being drawn; to be blurred

void clear(View& v) {
    for (int i = 0; i < v.count; i++) {
        frame::drop(v.seen[i].vertices);
        frame::drop(v.seen[i].indices);
        frame::drop(v.seen[i].layout);
    }
    v.count = 0;
    frame::drop(v.depth);
}

IDirect3DPixelShader9 *g_alone, *g_short, *g_long, *g_gaps;
IDirect3DVertexShader9* g_place;
struct Room {
    UINT w, h;
    frame::Picture half, alone; // the short blur; how far away the wheels are, and which it is
    IDirect3DSurface9* depth;
    bool ready;
} g_rooms[4]; // by size: in split-screen the views may differ

struct Vec { float x, y, z; };
Vec operator+(const Vec& a, const Vec& b) { return {a.x + b.x, a.y + b.y, a.z + b.z}; }
Vec operator-(const Vec& a, const Vec& b) { return {a.x - b.x, a.y - b.y, a.z - b.z}; }
Vec operator*(const Vec& a, float b) { return {a.x * b, a.y * b, a.z * b}; }
float dot(const Vec& a, const Vec& b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
Vec cross(const Vec& a, const Vec& b) { return {a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x}; }
float length(const Vec& a) { return sqrtf(dot(a, a)); }

struct Placed { // a wheel from the camera: right, up, ahead
    int car, wheel;
    Vec middle, axle;
    float usual, arc;
    bool turned; // the axle was, to point to the camera's side
    Shape shape;
    RECT part;
    float from, to; // along the axle
    float side[kSides]; // see wheels.hlsl
};

Room* roomFor(IDirect3DDevice9* dev, UINT w, UINT h) {
    Room* r = nullptr;
    for (Room& o : g_rooms)
        if (!r && (!o.w || (o.w == w && o.h == h))) r = &o;
    if (!r || r->w) return r && r->ready ? r : nullptr;
    r->w = w;
    r->h = h;
    const HRESULT a = r->half.make(dev, w, h, D3DFMT_A16B16G16R16F), b = r->alone.make(dev, w, h, D3DFMT_G16R16F), c = dev->CreateDepthStencilSurface(w, h, D3DFMT_D24X8, D3DMULTISAMPLE_NONE, 0, TRUE, &r->depth, nullptr);
    r->ready = SUCCEEDED(a) && SUCCEEDED(b) && SUCCEEDED(c);
    g_log("wheels: %ux%u: %08lx %08lx %08lx", w, h, a, b, c);
    return r->ready ? r : nullptr;
}

bool shaders(IDirect3DDevice9* dev) {
    static bool tried;
    if (!g_place && !tried) {
        const HRESULT a = frame::raw.CreateVertexShader(dev, kWheelVertex, &g_place), b = frame::raw.CreatePixelShader(dev, kWheelAlone, &g_alone),
                      c = frame::raw.CreatePixelShader(dev, kWheelShort, &g_short), d = frame::raw.CreatePixelShader(dev, kWheelLong, &g_long), e = frame::raw.CreatePixelShader(dev, kWheelGaps, &g_gaps);
        g_log("wheels: %08lx %08lx %08lx %08lx %08lx", a, b, c, d, e);
        tried = FAILED(a) || FAILED(b) || FAILED(c) || FAILED(d) || FAILED(e);
    }
    return g_place && g_alone && g_short && g_long && g_gaps;
}

} // namespace

bool install(const motion::Patch& patch, void (*log)(const char*, ...)) {
    g_log = log;
    g_installed = patch.call(0x75d475, 0x6bfc30, reinterpret_cast<const void*>(moveRacer), "wheels") &&
                  patch.call(0x6bfddd, 0x7b6e00, reinterpret_cast<const void*>(turnWheels), "wheels 2");
    g_on = g_installed;
    return g_installed;
}

bool on() { return g_on; }
void want(bool on) { g_on = on && g_installed; }

void nextFrame() {
    g_frame++;
    g_measured = 0;
    g_viewCount = 0;
    g_now = g_next = -1;
    for (View& v : g_views) clear(v);
    for (Tread& t : g_treads)
        if (t.game[0] && g_frame - t.seen > 300) forget(t); // its race may be over
}

void sceneStarts(const float* view, const float* projection) {
    g_now = g_next = -1;
    if (!g_on || g_viewCount == sizeof g_views / sizeof *g_views) return;
    g_now = g_viewCount++;
    View& v = g_views[g_now];
    memcpy(v.view, view, sizeof v.view);
    memcpy(v.projection, projection, sizeof v.projection);
    lookAtRacers();
}

void lastStage(const float* view) {
    g_next = -1;
    for (int i = 0; i < g_viewCount; i++)
        if (!memcmp(g_views[i].view, view, sizeof g_views[i].view)) g_next = i;
}

void drawn(IDirect3DDevice9* dev, const Part& p) {
    if (g_now < 0) return;
    const int car = carOf(p);
    if (car < 0 || !g_racers[car].rolls) return;
    if (p.material && p.material == g_racers[car].tread) return lend(dev, car);
    const ModelPart* const m = wheelPart(dev, car, p);
    if (!m) return;
    const Wheel& w = g_racers[car].wheels[m->wheel];
    const Place *const exactly = placeOf(w, p.world), *const place = exactly ? exactly : lastOf(w);
    const float arc = std::min(fabsf(place->rate) * kTime, kPi);
    if (!(arc > 0.03f)) return;
    View& v = g_views[g_now];
    if (v.count == kSeen) return;
    if (!v.depth) {
        IDirect3DSurface9* depth = nullptr;
        dev->GetDepthStencilSurface(&depth);
        if (IDirect3DTexture9* const t = temporal::textureOf(depth)) {
            v.depth = scaled::game(t); // its full size, if the scene is drawn smaller for now
            v.depth->AddRef();
            t->Release();
        }
        frame::drop(depth);
    }
    Seen& s = v.seen[v.count++];
    s = {car, m->wheel, {}, arc, w.radius, m->shape, p.points};
    memcpy(s.world, p.world, sizeof s.world);
    dev->GetStreamSource(0, &s.vertices, &s.start, &s.each);
    dev->GetIndices(&s.indices);
    dev->GetVertexDeclaration(&s.layout);
    g_counts.seen++;
}

void afterDraw(IDirect3DDevice9* dev) {
    if (!g_lent) return;
    for (int i = 0; i < kPictures; i++) frame::raw.SetTexture(dev, i, g_lent->game[i]);
    g_lent = nullptr;
}

void blur(IDirect3DDevice9* dev, IDirect3DTexture9* scene, float x, float y) {
    blurTreads(dev);
    if (g_next < 0 || !scene) return;
    View& v = g_views[g_next];
    g_next = -1;
    D3DSURFACE_DESC d;
    if (!v.count || !v.depth || FAILED(scene->GetLevelDesc(0, &d)) || !d.Width || !shaders(dev)) return;
    const float W = float(d.Width), H = float(d.Height), *const e = v.view, *const l = v.projection;
    const float side = l[11] < 0 ? -1.f : 1.f; // which way along its third axis the camera looks
    const auto turned = [&](const float* r) { return Vec{r[0] * e[0] + r[1] * e[4] + r[2] * e[8], r[0] * e[1] + r[1] * e[5] + r[2] * e[9], (r[0] * e[2] + r[1] * e[6] + r[2] * e[10]) * side}; };
    const Vec eye = {e[12], e[13], e[14] * side};
    const float lens[4] = {l[0] / 2, l[5] / -2, l[10] * side, l[14]};
    const float zero[2] = {0.5f + l[8] * side / 2 + 0.5f / W, 0.5f - l[9] * side / 2 + 0.5f / H}; // a pixel's middle is on its corner

    static Placed all[kBlurred];
    static int of[kSeen]; // which of them each part belongs to
    int n = 0;
    for (int i = 0; i < v.count; i++) {
        const Seen& s = v.seen[i];
        of[i] = -1;
        const Vec across = turned(s.world), at = turned(s.world + 12) + eye;
        const float wide = length(across);
        if (!(wide > 1e-3f)) continue;
        const Vec axle = across * (1 / wide);
        // A rim and its tyre may be two parts, and some cars have two wheels in one place.
        for (int k = 0; k < n && of[i] < 0; k++) {
            const Vec off = at - all[k].middle;
            const float along = dot(off, all[k].axle), same = dot(axle, all[k].axle);
            if (all[k].car != s.car || fabsf(same) < 0.99f || length(off - all[k].axle * along) > 0.03f || fabsf(along) > s.usual) continue;
            of[i] = k;
            if (same > 0) all[k].shape.add(s.shape, along);
            else {
                Shape back = s.shape;
                for (int j = 0; j < kRings; j++) back.from[j] = -s.shape.to[j], back.to[j] = -s.shape.from[j];
                all[k].shape.add(back, along);
            }
        }
        if (of[i] >= 0 || n == kBlurred) continue;
        of[i] = n;
        all[n++] = {s.car, s.wheel, at, axle, s.usual, s.arc, false, s.shape};
    }

    int count = 0; // of those worth it
    for (int i = 0; i < n; i++) {
        Placed& p = all[i];
        p.part = {};
        float& R = p.shape.radius;
        const bool known = p.shape.sides(0, 1, p.from, p.to) && R > p.usual * 0.15f && R < p.usual * 2; // a tank has small ones at both ends
        if (!known) { // not measured, or not as the car says
            R = p.usual;
            p.from = R * -0.5f;
            p.to = R * 0.5f;
            for (float& a : p.side) a = R * 0.35f;
        } else {
            float low, high;
            if (p.shape.sides(0.7f, 1, low, high)) p.from = low, p.to = high; // the tyre's: an axle may stick out
        }
        if (dot(p.axle, p.middle) > 0) {
            p.axle = p.axle * -1;
            p.from = -std::exchange(p.to, -p.from);
            p.turned = true;
        }
        if (known) {
            bool have[kSides];
            for (int k = 0; k < kSides; k++) {
                float low, high;
                const float at = (k + 0.5f) / kSides;
                have[k] = p.shape.sides(at, at, low, high);
                if (have[k]) p.side[k] = p.turned ? -low : high;
            }
            for (int k = 0; k < kSides; k++) { // nothing there: as on both sides of it
                if (have[k]) continue;
                int a = k, b = k;
                while (a >= 0 && !have[a]) a--;
                while (b < kSides && !have[b]) b++;
                p.side[k] = a < 0 ? b == kSides ? p.to : p.side[b] : b == kSides ? p.side[a] : p.side[a] + (p.side[b] - p.side[a]) * (k - a) / (b - a);
            }
        }
        R *= 1.01f;
        // Eight corners around each end hold it.
        const Vec a = cross(p.axle, fabsf(p.axle.y) < 0.9f ? Vec{0, 1, 0} : Vec{1, 0, 0}), u = a * (R * 1.09f / length(a)), t = cross(p.axle, u);
        float left = 1e9f, top = 1e9f, right = -1e9f, bottom = -1e9f, nearest = 1e9f;
        for (int k = 0; k < 16; k++) {
            const float r = k % 8 * kPi / 4;
            const Vec q = p.middle + p.axle * (k < 8 ? p.from : p.to) + u * cosf(r) + t * sinf(r);
            nearest = std::min(nearest, q.z);
            const float qx = (zero[0] + lens[0] * q.x / q.z) * W, qy = (zero[1] + lens[1] * q.y / q.z) * H;
            left = std::min(left, qx), right = std::max(right, qx), top = std::min(top, qy), bottom = std::max(bottom, qy);
        }
        if (nearest < 0.05f) continue; // the camera is in it
        const RECT at = {LONG(std::max(floorf(left) - 2, 0.f)), LONG(std::max(floorf(top) - 2, 0.f)), LONG(std::min(ceilf(right) + 2, W)), LONG(std::min(ceilf(bottom) + 2, H))};
        const float size = R * fabsf(lens[1]) * H / p.middle.z; // its radius in pixels
        if (at.right <= at.left || at.bottom <= at.top || size < 2 || size * p.arc < 1) continue; // nothing to be seen of it
        p.part = at;
        count++;
    }
    Room* const room = count ? roomFor(dev, d.Width, d.Height) : nullptr;
    IDirect3DSurface9* to = nullptr;
    if (!room || FAILED(scene->GetSurfaceLevel(0, &to))) return;

    if (frame::Ours ours{dev}) {
        D3DRECT clear[kBlurred];
        int k = 0;
        for (int i = 0; i < n; i++)
            if (const RECT& r = all[i].part; r.right) clear[k++] = {r.left, r.top, r.right, r.bottom};
        // The wheels by themselves.
        ours.to(room->alone.surface, room->depth);
        dev->Clear(k, clear, D3DCLEAR_TARGET | D3DCLEAR_ZBUFFER, 0, 1, 0);
        dev->SetRenderState(D3DRS_ZFUNC, D3DCMP_LESSEQUAL);
        frame::raw.SetVertexShader(dev, g_place);
        frame::raw.SetPixelShader(dev, g_alone);
        for (int i = 0; i < v.count; i++) {
            const Seen& s = v.seen[i];
            if (of[i] < 0 || !all[of[i]].part.right) continue;
            const float *const w = s.world, number[4] = {float(of[i] + 1), 1.5f / (scaled::on() ? scaled::share() : 1), 3 / H}; // the distances of a smaller scene are coarser
            float whole[4][4]; // to the camera, and into the picture
            for (int r = 0; r < 4; r++) {
                float c[4] = {};
                for (int j = 0; j < 4; j++)
                    for (int o = 0; o < 4; o++) c[j] += (o < 3 ? w[r * 4 + o] : r == 3) * e[o * 4 + j];
                for (int j = 0; j < 4; j++) whole[r][j] = c[0] * l[j] + c[1] * l[4 + j] + c[2] * l[8 + j] + c[3] * l[12 + j];
            }
            dev->SetVertexShaderConstantF(0, whole[0], 4);
            dev->SetPixelShaderConstantF(0, number, 1);
            dev->SetVertexDeclaration(s.layout);
            dev->SetStreamSource(0, s.vertices, s.start, s.each);
            dev->SetIndices(s.indices);
            frame::raw.DrawIndexed(dev, s.points.type, s.points.base, s.points.first, s.points.count, s.points.start, s.points.prims);
        }
        frame::raw.SetVertexShader(dev, nullptr);
        // Farther ones first, so that nearer ones are on top.
        static int order[kBlurred];
        for (int i = 0; i < n; i++) order[i] = i;
        std::sort(order, order + n, [](int a, int b) { return all[a].middle.z > all[b].middle.z; });
        // Those that overlap one after the other, since they share the picture in between.
        static int turn[kBlurred];
        int turns = 0;
        for (int i = 0; i < n; i++) {
            const RECT& r = all[order[i]].part;
            turn[i] = 0;
            for (int j = 0; j < i && r.right; j++)
                if (const RECT& o = all[order[j]].part; o.right > r.left && o.left < r.right && o.bottom > r.top && o.top < r.bottom) turn[i] = std::max(turn[i], turn[j] + 1);
            if (r.right) turns = std::max(turns, turn[i] + 1);
        }
        const auto draw = [&](int i) {
            const Placed& p = all[order[i]];
            const float R = p.shape.radius, size = R * fabsf(lens[1]) * H / p.middle.z;
            const float places = std::clamp(ceilf(size * p.arc / 8 / 2.5f), 4.f, 32.f); // no farther than 2.5 pixels from one to the next
            float c[10][4] = {{p.middle.x, p.middle.y, p.middle.z, R}, {p.axle.x, p.axle.y, p.axle.z, *std::max_element(p.side, p.side + kSides)}, {p.from, p.to, 1 / W, 1 / H},
                              {lens[0], lens[1], lens[2], lens[3]}, {zero[0], zero[1], x / W, y / H}, {float(order[i] + 1), p.arc, places, *std::min_element(p.side, p.side + kSides)}};
            memcpy(c[6], p.side, sizeof p.side);
            dev->SetPixelShaderConstantF(0, c[0], 10);
            ours.draw(p.part, d.Width, d.Height);
        };
        for (int step = 0; step < turns * 2; step++) {
            const bool last = step & 1;
            ours.from(0, nullptr, true);
            ours.to(last ? to : room->half.surface);
            if (!last) {
                k = 0;
                for (int i = 0; i < n; i++)
                    if (const RECT& r = all[order[i]].part; r.right && turn[i] == step / 2) clear[k++] = {r.left, r.top, r.right, r.bottom};
                dev->Clear(k, clear, D3DCLEAR_TARGET, 0, 1, 0);
            }
            ours.from(0, last ? room->half.texture : scene, true);
            ours.from(1, v.depth, false);
            ours.from(2, room->alone.texture, false);
            frame::raw.SetPixelShader(dev, last ? g_long : g_short);
            const struct { D3DRENDERSTATETYPE s; DWORD v; } rs[] = {
                {D3DRS_ALPHABLENDENABLE, DWORD(last)}, {D3DRS_SEPARATEALPHABLENDENABLE, 0}, {D3DRS_BLENDOP, D3DBLENDOP_ADD}, {D3DRS_SRCBLEND, D3DBLEND_SRCALPHA}, {D3DRS_DESTBLEND, D3DBLEND_INVSRCALPHA},
                {D3DRS_COLORWRITEENABLE, last ? 7u : 15u}}; // the scene keeps its own alpha
            for (auto& s : rs) dev->SetRenderState(s.s, s.v);
            for (int i = 0; i < n; i++)
                if (all[order[i]].part.right && turn[i] == step / 2) draw(i);
        }
        // Then into the scene's distances, for what is drawn after this.
        IDirect3DSurface9* depth = nullptr;
        D3DSURFACE_DESC z;
        if (SUCCEEDED(v.depth->GetLevelDesc(0, &z)) && z.Width == d.Width && z.Height == d.Height && z.Usage & D3DUSAGE_DEPTHSTENCIL && SUCCEEDED(v.depth->GetSurfaceLevel(0, &depth))) {
            ours.from(0, nullptr, false);
            ours.from(1, nullptr, false);
            ours.to(to, depth);
            ours.from(2, room->alone.texture, false);
            frame::raw.SetPixelShader(dev, g_gaps);
            for (auto [s, v] : {std::pair{D3DRS_COLORWRITEENABLE, 0ul}, {D3DRS_ALPHABLENDENABLE, 0ul}, {D3DRS_ZFUNC, DWORD(D3DCMP_LESSEQUAL)}}) dev->SetRenderState(s, v);
            for (int i = 0; i < n; i++)
                if (all[order[i]].part.right) draw(i);
        }
        frame::drop(depth);
        g_counts.blurred += count;
    }
    to->Release();
}

Counts counts() { return std::exchange(g_counts, {}); }

void release() {
    for (View& v : g_views) clear(v);
    g_now = g_next = -1;
    for (Room& r : g_rooms) {
        r.half.free();
        r.alone.free();
        frame::drop(r.depth);
        r = {};
    }
    for (Tread& t : g_treads) forget(t);
    g_between.free();
    frame::drop(g_link);
    frame::drop(g_links);
    frame::drop(g_place);
    frame::drop(g_alone);
    frame::drop(g_short);
    frame::drop(g_long);
    frame::drop(g_gaps);
}

} // namespace wheels
