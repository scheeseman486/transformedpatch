#include "water.h"

#include "frame.h"
#include "motion.h"

#include <string.h>
#include <algorithm>
#include <vector>

namespace water {

namespace {

constexpr UINT kVertices = 0x8000, kGameStride = 64; // of the one buffer every surface shares

struct Point { float x, y, z; };
Point mix(const Point& a, const Point& b, const Point& c, float u, float v) { // a + u (b - a) + v (c - a)
    return {a.x + u * (b.x - a.x) + v * (c.x - a.x), a.y + u * (b.y - a.y) + v * (c.y - a.y), a.z + u * (b.z - a.z) + v * (c.z - a.z)};
}

struct Patch { int first = -1, squares = 0; }; // its points in Surface::points, a square grid; -1: not drawn
struct Surface {                              // as built for one view
    BYTE* game;
    int view;
    DWORD frame;
    std::vector<Patch> patches;
    std::vector<Point> points;
};
std::vector<Surface> g_surfaces;

struct Run { UINT first, count; };
struct Built { // in the game's buffer now
    BYTE* game;
    UINT first, count;
    std::vector<Run> fresh; // points without a last place
    bool sent;
};
std::vector<Built> g_built;
bool g_restart;     // the game has started its buffer over
Point* g_last;      // last frame's points, in the order of the game's buffer
BYTE* g_own;        // where the game builds: reading back from a Direct3D buffer can be very slow
IDirect3DVertexBuffer9* g_buffer;

DWORD frameNumber() { return *reinterpret_cast<const DWORD*>(0xbc0d54); }
template <class T> T& at(void* base, UINT offset) { return *reinterpret_cast<T*>(static_cast<BYTE*>(base) + offset); }

Surface& surfaceFor(BYTE* game) {
    const DWORD now = frameNumber();
    int view = 0;
    for (const Surface& s : g_surfaces) view += s.game == game && s.frame == now; // built before in this frame, for another player
    Surface* old = nullptr;
    for (Surface& s : g_surfaces) {
        if (s.game == game && s.view == view) return s;
        if (now - s.frame > 60) old = &s;
    }
    if (!old) old = &g_surfaces.emplace_back();
    old->game = game;
    old->view = view;
    old->frame = 0;
    old->patches.clear();
    old->points.clear();
    return *old;
}

// The last places of a patch that had more or fewer squares then: points on the old grid's own triangles.
void resample(const Point* old, int squares, Point* out, int now) {
    const int w = squares + 1;
    for (int y = 0; y <= now; y++)
        for (int x = 0; x <= now; x++) {
            float u = float(x) * squares / now, v = float(y) * squares / now;
            const int i = std::min(int(u), squares - 1), k = std::min(int(v), squares - 1);
            u -= i;
            v -= k;
            const Point &a = old[k * w + i], &b = old[k * w + i + 1], &c = old[(k + 1) * w + i], &d = old[(k + 1) * w + i + 1];
            // The game splits its squares along alternating diagonals.
            if ((i + k) % 2 == 0) *out++ = u >= v ? mix(b, a, d, 1 - u, v) : mix(c, a, d, 1 - v, u);
            else *out++ = u + v <= 1 ? mix(a, b, c, u, v) : mix(d, c, b, 1 - u, 1 - v);
        }
}

using Build = void(__stdcall*)(BYTE*, float*, float*, float, int*, int*, BYTE*, WORD*, DWORD);

void __stdcall build(BYTE* game, float* view, float* planes, float detail, int* vertices, int* indices, BYTE* buffer, WORD* triangles, DWORD finest) {
    const auto original = reinterpret_cast<Build>(0x4689d0);
    if (!g_own) {
        g_own = static_cast<BYTE*>(VirtualAlloc(nullptr, kVertices * (kGameStride + sizeof(Point)), MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE));
        g_last = reinterpret_cast<Point*>(g_own + kVertices * kGameStride);
    }
    const UINT first = *vertices;
    if (!motion::on()) { // nobody asks where it was
        g_built.clear();
        return original(game, view, planes, detail, vertices, indices, buffer, triangles, finest);
    }
    original(game, view, planes, detail, vertices, indices, g_own ? g_own : buffer, triangles, finest);
    const UINT count = *vertices - first;
    if (!g_own || first + count > kVertices) return;
    memcpy(buffer + first * kGameStride, g_own + first * kGameStride, count * kGameStride);
    if (!first) {
        g_built.clear();
        g_restart = true;
    }
    if (!count) return;

    static std::vector<Point> points;
    static std::vector<Patch> patches;
    points.resize(count);
    for (UINT i = 0; i < count; i++) points[i] = at<Point>(g_own, (first + i) * kGameStride);

    Built& b = g_built.emplace_back(Built{game, first, count, {}, false});
    Surface& s = surfaceFor(game);
    const bool usable = s.frame + 1 == frameNumber();
    // The game's list of patches, nearest last. It draws from the end, as many as fit.
    BYTE* const seen = *reinterpret_cast<BYTE**>(0xe9a94c);
    BYTE** const order = *reinterpret_cast<BYTE***>(0xe9a950);
    BYTE* const all = at<BYTE*>(game, 0x5c);
    const int total = at<int>(game, 0x54);
    int end = 0;
    for (int i = 0; i < total; i++) end += seen[i * 0x30 + 12] != 0xff;
    int from = end;
    UINT sum = 0;
    while (from > 0 && sum < count) sum += at<UINT>(order[--from], 0x28);
    patches.assign(total, {});
    if (sum != count) b.fresh.push_back({first, count}); // not as foreseen
    else
        for (UINT k = from, v = 0; k < UINT(end); k++) {
            BYTE* const patch = order[k];
            const UINT id = (at<BYTE*>(patch, 0) - all) / 0x70, n = at<UINT>(patch, 0x28);
            const int squares = at<int>(patch, 0x24);
            const Patch was = usable && id < s.patches.size() ? s.patches[id] : Patch{};
            Point* const out = g_last + first + v;
            if (was.first < 0) b.fresh.push_back({first + v, n});
            else if (was.squares == squares) memcpy(out, &s.points[was.first], n * sizeof(Point));
            else if (UINT(squares + 1) * (squares + 1) == n) resample(&s.points[was.first], was.squares, out, squares);
            else b.fresh.push_back({first + v, n});
            if (id < UINT(total)) patches[id] = {int(v), squares};
            v += n;
        }
    s.frame = frameNumber();
    s.points.swap(points);
    s.patches.swap(patches);
}

Built* builtAt(UINT firstVertex) {
    for (Built& b : g_built)
        if (b.first == firstVertex) return &b;
    return nullptr;
}

} // namespace

bool install(bool (*call)(DWORD at, DWORD from, const void* to, const char* what)) {
    return call(0x469ea2, 0x4689d0, reinterpret_cast<const void*>(build), "water surface");
}

bool drawing(IDirect3DDevice9* dev, UINT* firstVertex) {
    BYTE* const holder = *reinterpret_cast<BYTE**>(0xec0568);
    if (!holder) return false;
    IDirect3DVertexBuffer9* v = nullptr;
    UINT offset = 0, stride = 0;
    dev->GetStreamSource(0, &v, &offset, &stride);
    const bool same = v && v == at<IDirect3DVertexBuffer9*>(holder, 0x18);
    if (v) v->Release();
    if (same && stride) *firstVertex = offset / stride;
    return same && stride;
}

const void* surfaceAt(UINT firstVertex) {
    const Built* b = builtAt(firstVertex);
    return b ? b->game : nullptr;
}

bool selectLast(IDirect3DDevice9* dev, UINT stream, UINT firstVertex, const float (&nowhere)[3]) {
    Built* const b = builtAt(firstVertex);
    if (!b) return false;
    if (!g_buffer && FAILED(dev->CreateVertexBuffer(kVertices * kStride, D3DUSAGE_DYNAMIC | D3DUSAGE_WRITEONLY, 0, D3DPOOL_DEFAULT, &g_buffer, nullptr))) {
        g_buffer = nullptr;
        return false;
    }
    if (!b->sent) {
        for (const Run& r : b->fresh)
            for (UINT i = 0; i < r.count; i++) memcpy(&g_last[r.first + i], nowhere, sizeof(Point));
        void* to = nullptr;
        if (FAILED(g_buffer->Lock(b->first * kStride, b->count * kStride, &to, g_restart ? D3DLOCK_DISCARD : D3DLOCK_NOOVERWRITE))) return false;
        memcpy(to, g_last + b->first, b->count * sizeof(Point));
        g_buffer->Unlock();
        g_restart = false;
        b->sent = true;
    }
    return SUCCEEDED(dev->SetStreamSource(stream, g_buffer, b->first * kStride, kStride));
}

void release() {
    frame::drop(g_buffer);
    for (Built& b : g_built) b.sent = false;
    g_restart = true;
}

} // namespace water
