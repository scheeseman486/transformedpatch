#pragma once
// What the fix (32-bit, in the game) and the helper (64-bit) say to each other. AMD's and Nvidia's upscalers exist only as
// 64-bit libraries, so the helper runs them, on pictures both processes share in the graphics card's memory.
//
// Only fixed-size members, and 8-byte ones on multiples of 8: both sides must see the same layout.
//
// One timeline semaphore keeps the order. Job n (from 1): the game's queue puts the pictures in and signals 3n - 2; the
// helper's waits for that, works and signals 3n - 1; the game's waits for that, takes the result and signals 3n. The
// processors never wait for each other, only the graphics card's queues do.
#include <stdint.h>

namespace helper {

constexpr uint32_t kVersion = 10;
constexpr int kViews = 4, kJobs = 16; // jobs kept at a time; more than can be on their way

constexpr uint64_t given(uint64_t job) { return job * 3 - 2; }
constexpr uint64_t worked(uint64_t job) { return job * 3 - 1; }
constexpr uint64_t taken(uint64_t job) { return job * 3; }

enum class Vendor : uint32_t { Copy, Fsr, Dlss, None }; // Copy: for tests, hands back what it gets
enum class State : uint32_t { Starting, Ready, Failed };
enum class Work : uint32_t { Upscale, Generate };

enum Slot : uint32_t { Colour, Depth, Motion, Exposure, Result, Screen, Between, Was };
// Was: the depth with every point as far away as it was a frame ago. Screen: the finished picture, without the interface.
constexpr int kSlots = 8;

struct Picture {
    uint64_t handle; // 0: not used
    uint32_t format, w, h, usage; // as Vulkan has them
};

struct Job {
    Work work;
    int32_t view; // which of the frame's, for its history
    uint32_t w, h;   // what is drawn, at the pictures' upper left
    uint32_t toW, toH;
    float jitterX, jitterY; // how far the picture is moved: pixels, right and down
    float ms;               // since the last frame
    float nearest, farthest, fov, aspect; // of the camera; fov is vertical, in radians
    uint32_t pad;
    uint32_t reset;          // nothing to follow: a cut, or the first frame
    uint32_t debug;          // the vendor's own debug picture
    float right[3], up[3], ahead[3], at[3]; // the camera
    uint64_t frame;
};

struct Shared {
    uint32_t version, size; // of this structure
    Vendor vendor, generator; // of the antialiasing, and of the pictures in between
    State state;
    uint32_t hdr;       // the finished picture is HDR10
    uint32_t preset; // DLSS's model, as its library counts them. 0: its own choice
    uint32_t fsr, newest; // which FSR is wanted, 3 or 4, and the newest that AMD's library has for this card (0: not known yet)
    uint32_t w, h;     // of the scene as it's drawn: the largest
    uint32_t upW, upH; // and as it comes out of the antialiasing
    uint32_t toW, toH; // of the finished picture
    float nits;           // the screen's brightest
    uint8_t card[16];   // the graphics card's UUID
    uint64_t semaphore, wake, parent; // handles, in the helper's process
    Picture pictures[kSlots];
    uint64_t asked; // the last job written to `jobs`
    uint64_t failed; // the last job that didn't work. Its result is what was there before
    uint32_t generates, upscales; // what the helper can do, once it's ready
    float cost[2];       // of the last finished job of each kind on the graphics card, ms
    uint32_t failing, worked; // antialiasing jobs that failed, one after another up to now, and all that didn't
    char name[64];       // of what does the work, with its version
    char message[256]; // why it failed
    wchar_t folder[260]; // where the vendor's files are
    Job jobs[kJobs];
#ifdef TP_TIMES // tests only: when each job began and ended on the card and when the pictures were given back, by its own clock
    uint64_t ticks[kJobs][3];
#endif
};
static_assert(sizeof(Picture) == 24 && sizeof(Job) == 120 && sizeof(Shared) % 8 == 0);

} // namespace helper
