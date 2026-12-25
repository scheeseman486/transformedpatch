#include "particles.h"

#include "contact.h"

#include <emmintrin.h>
#include <math.h>
#include <string.h>
#include <unordered_map>

namespace particles {

namespace {

frame::Log g_log;
bool g_installed, g_on;
Counts g_counts;
Drawing g_drawing;
const Drawing* g_now;

template <class T> T& at(const void* base, UINT offset) { return *reinterpret_cast<T*>(const_cast<BYTE*>(static_cast<const BYTE*>(base)) + offset); }
DWORD frameNumber() { return *reinterpret_cast<const DWORD*>(0xbc0d54); }

// The game writes the points of a frame's particles into one buffer, four for each. Ours is laid out the same. The card is at
// most three frames behind, so with four in turn there is never one it still reads.
constexpr UINT kTurns = 4, kPoint = 12;
IDirect3DVertexBuffer9* g_places[kTurns];
UINT g_room; // in points
UINT g_turn;
DWORD g_frame;

struct Seen { // one set, when its points were last written
    DWORD frame, first; // the first particle's own number
    float age, gone;    // its age; the time since the frame before
    bool placed;
};
std::unordered_map<const void*, Seen> g_seen; // by set, for the time
std::unordered_map<const void*, DWORD> g_placed; // by what the game keeps of its points, the frame

IDirect3DVertexBuffer9* buffer(IDirect3DDevice9* dev) {
    const UINT room = at<UINT>(*reinterpret_cast<BYTE**>(0xe9a3c0), 0xe8);
    if (room != g_room) {
        release();
        g_room = room;
    }
    if (g_frame != frameNumber()) {
        g_frame = frameNumber();
        g_turn = (g_turn + 1) % kTurns;
        if (g_seen.size() > 4096) g_seen.clear();
        if (g_placed.size() > 4096) g_placed.clear();
    }
    IDirect3DVertexBuffer9*& b = g_places[g_turn];
    if (!b && room && room < 1 << 20) {
        const HRESULT hr = dev->CreateVertexBuffer(room * kPoint, D3DUSAGE_DYNAMIC | D3DUSAGE_WRITEONLY, 0, D3DPOOL_DEFAULT, &b, nullptr);
        if (FAILED(hr)) g_log("particles: room for %u points: %08lx", room, hr);
    }
    return b;
}

// points: the first and, at [2], how many the game wrote.
void place(const BYTE* system, const BYTE* set, const BYTE* style, const int* points) {
    IDirect3DDevice9* const dev = *reinterpret_cast<IDirect3DDevice9**>(0xe99054);
    // Each set is there twice: one is drawn while the other is being moved on.
    const BYTE* const s = set + 0x80 + (*reinterpret_cast<const volatile LONG*>(0xbc661c) ^ 1) * 0x60;
    const UINT n = at<UINT>(s, 4), first = points[0], written = points[2];
    const auto list = [&](UINT offset) { return at<const float(*)[4]>(s, offset); };
    const auto ages = list(0x10), where = list(0x14), speed = list(0x18), colour = list(0x1c), tint = list(0x20);
    IDirect3DVertexBuffer9* const b = buffer(dev);
    if (!b || !n || !ages || !where || !speed || !colour || !tint || first + written > g_room) return;

    const DWORD now = frameNumber();
    DWORD number;
    memcpy(&number, &ages[0][3], 4);
    Seen& seen = g_seen[set];
    if (seen.frame != now) {
        seen.gone = seen.frame == now - 1 && seen.first == number ? ages[0][0] - seen.age : at<float>(set, 0x148);
        if (!(seen.gone >= 0 && seen.gone < 0.2f)) seen.gone = 0;
        seen.frame = now;
        seen.first = number;
        seen.age = ages[0][0];
    }
    const float half = seen.gone * contact::back();

    void* to = nullptr;
    if (FAILED(b->Lock(first * kPoint, written * kPoint, &to, D3DLOCK_NOOVERWRITE | D3DLOCK_NOSYSLOCK))) return;
    float* p = static_cast<float*>(to);
    float* const end = p + written * 3;
    // The game leaves out particles that can't be seen. The same sum, the same way, or the points wouldn't be the same ones.
    const __m128 full = _mm_set_ss(255), least = _mm_set_ss(1);
    const __m128 scale = _mm_mul_ss(_mm_load_ss(&at<float>(system, 0x18c)), _mm_load_ss(&at<float>(style, 0x2c)));
    const __m128 more = _mm_add_ss(_mm_load_ss(&at<float>(system, 0x17c)), _mm_load_ss(&at<float>(style, 0x1c)));
    UINT drawn = 0;
    for (UINT i = 0; i < n; i++) {
        const __m128 alpha = _mm_mul_ss(_mm_mul_ss(_mm_load_ss(&colour[i][3]), _mm_load_ss(&tint[i][3])), full);
        if (_mm_comilt_ss(_mm_add_ss(_mm_mul_ss(alpha, scale), more), least)) continue;
        drawn++;
        if (p == end) continue;
        const bool there = ages[i][0] >= half;
        g_counts.unborn += !there;
        // One that wasn't born yet goes behind everything that is drawn.
        const float at[3] = {there ? where[i][0] - speed[i][0] * half : 0, there ? where[i][1] - speed[i][1] * half : -1e7f, there ? where[i][2] - speed[i][2] * half : 0};
        for (int k = 0; k < 4; k++, p += 3) memcpy(p, at, sizeof at);
    }
    b->Unlock();
    g_counts.sets++;
    g_counts.drawn += drawn;
    if (drawn * 4 == written) g_placed[points] = now;
    else g_counts.differs++;
}

int __fastcall fill(BYTE* system, void*, void* renderer, void* buffers, BYTE* set, const BYTE* style, int* points) {
    const int r = reinterpret_cast<int(__thiscall*)(BYTE*, void*, void*, BYTE*, const BYTE*, int*)>(0x527570)(system, renderer, buffers, set, style, points);
    if (g_on && r && points[2] > 0) place(system, set, style, points);
    return r;
}

template <bool kReference> void __fastcall draw(BYTE* system, void*, BYTE* renderer, void* buffers, void* material, int* points) {
    const void* const* const callers = static_cast<const void* const*>(__builtin_frame_address(0)) + 2; // its stack, from our arguments on
    if (g_on) {
        const auto p = g_placed.find(points);
        const DWORD now = frameNumber();
        g_drawing = {kReference ? callers[0x34 / 4] : system, &at<float>(renderer, 0x770), p != g_placed.end() && p->second == now && g_frame == now ? g_places[g_turn] : nullptr};
        g_now = &g_drawing;
    }
    reinterpret_cast<void(__thiscall*)(BYTE*, BYTE*, void*, void*, int*)>(0x526dd0)(system, renderer, buffers, material, points);
    g_now = nullptr;
}

} // namespace

bool install(const motion::Patch& patch, frame::Log log) {
    g_log = log;
    // The first of each is for a system shown through a reference to it, the second for the system itself.
    g_installed = patch.call(0x517ce6, 0x527570, reinterpret_cast<const void*>(fill), "particles' points") && patch.call(0x5280d6, 0x527570, reinterpret_cast<const void*>(fill), "particles' points") &&
                  patch.call(0x517d41, 0x526dd0, reinterpret_cast<const void*>(draw<true>), "drawing particles") && patch.call(0x52812e, 0x526dd0, reinterpret_cast<const void*>(draw<false>), "drawing particles");
    return g_installed;
}

void want(bool on) { g_on = on && g_installed; }
const Drawing* drawing() { return g_now; }

Counts counts() {
    const Counts c = g_counts;
    g_counts = {};
    return c;
}

void release() {
    for (auto*& b : g_places) frame::drop(b);
    g_placed.clear();
    g_room = 0;
}

} // namespace particles
