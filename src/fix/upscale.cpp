#include "upscale.h"
#include "overlay.h"
#ifdef TP_UPSCALERS

#include "motion.h"
#include "scaled.h"
#include "shaders.h"
#include "upscaler/link.h"
#include "upscaler/vk.h"

#include <algorithm>
#include <math.h>
#include <stdarg.h>
#include <string.h>
#include <utility>

namespace upscale {

// DXVK's way in to the Vulkan underneath. Not in the nameless namespace: the compiler would conclude that nothing
// implements these, and drop the calls.
struct VulkanTexture : IUnknown {
    virtual HRESULT WINAPI GetVulkanImageInfo(VkImage*, VkImageLayout*, VkImageCreateInfo*) = 0;
};
struct VulkanDevice : IUnknown {
    virtual void WINAPI GetVulkanHandles(VkInstance*, VkPhysicalDevice*, VkDevice*) = 0;
    virtual void WINAPI GetSubmissionQueue(VkQueue*, uint32_t*, uint32_t*) = 0;
    virtual void WINAPI TransitionTextureLayout(VulkanTexture*, const VkImageSubresourceRange*, VkImageLayout, VkImageLayout) = 0;
    virtual void WINAPI FlushRenderingCommands() = 0;
    virtual void WINAPI LockSubmissionQueue() = 0;
    virtual void WINAPI ReleaseSubmissionQueue() = 0;
};
namespace {

constexpr GUID kDevice = {0x2eaa4b89, 0x0107, 0x4bdb, {0x87, 0xf7, 0x0f, 0x54, 0x1c, 0x49, 0x3c, 0xe0}};
constexpr GUID kTexture = {0xd56344f5, 0x8d35, 0x46fd, {0x80, 0x6d, 0x94, 0xc3, 0x51, 0xb4, 0x72, 0xc1}};

constexpr int kAtOnce = 4;         // frames on their way
constexpr DWORD kPatience = 4000; // ms for one job. The first one of a view also sets up the upscaler

frame::Log g_log;
wchar_t g_folder[MAX_PATH];
Method g_want, g_wantBetween;
bool g_gaveUp; // until something else is asked for
char g_why[320];
void giveUp(const char* f, ...) {
    va_list a;
    va_start(a, f);
    vsnprintf(g_why, sizeof g_why, f, a);
    va_end(a);
    g_gaveUp = true;
}
frame::Picture g_depth, g_was;
IDirect3DPixelShader9 *g_copy, *g_wasShader;

// One helper, and all that is shared with it. Never freed while the watcher may still use it.
struct Link {
    helper::Shared* s;
    HANDLE process, wake;
    vk::Device d;
    VkSemaphore order;
    vk::Image pictures[helper::kSlots];
    VkCommandPool pool;
    VkCommandBuffer in[kAtOnce], out[kAtOnce];
    uint64_t job;
    struct { uint64_t job; IDirect3DTexture9* pictures[helper::kSlots + 1]; } held[kAtOnce]; // the game's and the fix's that a job copies
    DWORD frames[helper::kViews]; // when a view was last done, by the count below
    SRWLOCK lock; // for `lost` and the asking
    bool lost, quit, told;
    enum class Result { Unknown, Works, Fails } result; // as the log has it
    HANDLE watcher;
}* g_link;
DWORD g_frame;
ULONGLONG g_last;
float g_ms = 16.7f;
int g_preset, g_fsr = 3;
bool g_debug;
void (*g_note)(Trial, const char*);
void note(const Link& l, Trial t) {
    if (g_note && g_want != Method::None) g_note(t, __atomic_load_n(&l.s->state, __ATOMIC_ACQUIRE) == helper::State::Ready ? l.s->name : "");
}

uint64_t reached(const Link& l) {
    uint64_t v = 0;
    l.d.vkGetSemaphoreCounterValue(l.d.device, l.order, &v);
    return v;
}

bool cardLost(const Link& l) {
    uint64_t v;
    return l.d.vkGetSemaphoreCounterValue(l.d.device, l.order, &v) != VK_SUCCESS;
}

// For the log: how far the jobs are (link.h has the order), and whether the graphics card is still there for the game.
void tell(const Link& l, const char* when) {
    uint64_t v = 0;
    const VkResult r = l.d.vkGetSemaphoreCounterValue(l.d.device, l.order, &v);
    g_log("upscaler: %s: %u jobs given, %u finished, order at %u, %s; the game's graphics card is %s (%d)", when, unsigned(l.job), unsigned(v / 3), unsigned(v),
          !v ? "nothing given yet" : v % 3 == 1 ? "the helper's turn" : v % 3 == 2 ? "the game's turn" : "all taken back", r ? "LOST" : "there", r);
}
// The game has 2 or 4 GB for everything, and sizes like 4K take much of it.
void tellRoom(const char* when) {
    uint64_t room = 0, largest = 0;
    MEMORY_BASIC_INFORMATION m;
    for (const char* at = nullptr; VirtualQuery(at, &m, sizeof m); at = static_cast<const char*>(m.BaseAddress) + m.RegionSize) {
        if (m.State == MEM_FREE) room += m.RegionSize, largest = std::max<uint64_t>(largest, m.RegionSize);
        if (uintptr_t(m.BaseAddress) + m.RegionSize < uintptr_t(at)) break; // around the end
    }
    g_log("upscaler: %s: %u MB of address space free in the game, the largest piece %u MB", when, unsigned(room >> 20), unsigned(largest >> 20));
}

// DXVK doesn't know of our copies. A picture freed before the card has made them would take its memory away under them, so
// each job holds its own until then.
void hold(Link& l, uint64_t job, IDirect3DTexture9* t) {
    auto& h = l.held[job % kAtOnce];
    h.job = job;
    for (auto*& p : h.pictures)
        if (t && !p) {
            (p = t)->AddRef();
            return;
        }
}
void letGo(Link& l, uint64_t done) { // of the jobs up to this one
    for (auto& h : l.held)
        if (h.job && h.job <= done) {
            for (auto*& p : h.pictures) frame::drop(p);
            h.job = 0;
        }
}
// Until the card is done with all it was given, or two seconds: then it's lost.
void waitForAll(Link& l) {
    if (l.job) {
        const uint64_t last = helper::taken(l.job);
        const VkSemaphoreWaitInfo w = {VK_STRUCTURE_TYPE_SEMAPHORE_WAIT_INFO, nullptr, 0, 1, &l.order, &last};
        l.d.vkWaitSemaphores(l.d.device, &w, 2'000'000'000);
    }
    letGo(l, l.job);
}

// The card waits for the helper at every job, so should the helper end or hang, someone has to say "done" in its place.
DWORD WINAPI watch(void* p) {
    Link& l = *static_cast<Link*>(p);
    uint64_t stuck = 0;
    DWORD since = 0, told = 0;
    bool hung = false;
    for (;;) {
        bool gone = WaitForSingleObject(l.process, 250) == WAIT_OBJECT_0;
        const uint64_t now = reached(l);
        // Lost while it had a job, or before it ever finished some: taken as its doing.
        if (!hung && l.job && (stuck % 3 == 1 || l.result != Link::Result::Works) && cardLost(l)) {
            hung = true;
            tell(l, "the graphics card stopped");
            note(l, Trial::Hung);
        }
        const bool working = now && now % 3 == 1; // a job was given and isn't done
        if (!working || now != stuck) since = told = GetTickCount();
        stuck = now;
        if (!gone && working && GetTickCount() - told > 1000) {
            told = GetTickCount();
            tell(l, "waiting for the helper");
        }
        if (!gone && working && GetTickCount() - since > kPatience) {
            tell(l, "ending the helper, as its job takes over 4 s");
            tellRoom("then");
            if (!hung && l.result != Link::Result::Works) hung = true, note(l, Trial::Hung); // later on it may just be slow, as after sleep
            TerminateProcess(l.process, 5);
            WaitForSingleObject(l.process, 2000);
            gone = true;
        }
        if (!gone) continue;
        tell(l, "the helper is gone");
        AcquireSRWLockExclusive(&l.lock);
        l.lost = true;
        const uint64_t last = l.job;
        ReleaseSRWLockExclusive(&l.lock);
        for (uint64_t at; (at = reached(l)) < helper::worked(last) && last && !cardLost(l); Sleep(5)) // a lost card counts no further
            if (at % 3 == 1) {
                Sleep(30); // what it handed to the card before it ended may still come through
                if (reached(l) != at) continue;
                const VkSemaphoreSignalInfo i = {VK_STRUCTURE_TYPE_SEMAPHORE_SIGNAL_INFO, nullptr, l.order, at + 1};
                const VkResult r = l.d.vkSignalSemaphore(l.d.device, &i);
                if (r) g_log("upscaler: its job can't be called done (%d)", r);
            }
        tell(l, cardLost(l) ? "nothing more to wait for" : "its jobs were called done");
        return 0;
    }
}

bool failed(const char* what, int r = 0) {
    g_log("upscaler: %s (%d)", what, r);
    giveUp("%s (%d)", what, r);
    return false;
}

helper::Vendor vendorOf(Method m) {
    return m == Method::Dlss ? helper::Vendor::Dlss : m == Method::Fsr ? helper::Vendor::Fsr : m == Method::Copy ? helper::Vendor::Copy : helper::Vendor::None;
}

// AMD's want the distances of a frame ago (was.hlsl), the others today's.
bool wantsWas() { return g_want == Method::Fsr || g_wantBetween == Method::Fsr; }
bool wantsDepth() {
#ifdef TP_RECORD // the tests look at both
    return true;
#endif
    return !((g_want == Method::Fsr || g_want == Method::None) && (g_wantBetween == Method::Fsr || g_wantBetween == Method::None));
}

bool start(IDirect3DDevice9* dev, UINT w, UINT h, UINT toW, UINT toH, const Output& o) {
    VulkanDevice* v = nullptr;
    if (FAILED(dev->QueryInterface(kDevice, reinterpret_cast<void**>(&v))) || !v) return failed("needs DXVK");
    Link& l = *(g_link = new Link{});
    uint32_t index;
    v->GetVulkanHandles(&l.d.instance, &l.d.physical, &l.d.device);
    v->GetSubmissionQueue(&l.d.queue, &index, &l.d.family);
    v->Release();
    if (!l.d.load()) return failed("Vulkan lacks a function");

    static int count;
    char name[64];
    snprintf(name, sizeof name, "TransformedPatch.%lu.%d", GetCurrentProcessId(), ++count);
    const HANDLE map = CreateFileMappingA(INVALID_HANDLE_VALUE, nullptr, PAGE_READWRITE, 0, sizeof(helper::Shared), name);
    l.s = map ? static_cast<helper::Shared*>(MapViewOfFile(map, FILE_MAP_ALL_ACCESS, 0, 0, sizeof(helper::Shared))) : nullptr;
    if (!l.s) return failed("no shared memory", GetLastError());
    helper::Shared& s = *l.s;
    s.version = helper::kVersion;
    s.size = sizeof s;
    s.preset = uint32_t(g_preset);
    s.fsr = uint32_t(g_fsr);
    s.vendor = vendorOf(g_want);
    s.generator = vendorOf(g_wantBetween);
    s.w = w;
    s.h = h;
    s.upW = toW;
    s.upH = toH;
    s.toW = o.w;
    s.toH = o.h;
    s.hdr = o.hdr;
    s.nits = o.nits;
    wcsncpy(s.folder, g_folder, 259);
    VkPhysicalDeviceIDProperties id = {VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_ID_PROPERTIES};
    VkPhysicalDeviceProperties2 card = {VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_PROPERTIES_2, &id};
    l.d.vkGetPhysicalDeviceProperties2(l.d.physical, &card);
    memcpy(s.card, id.deviceUUID, sizeof s.card);

    HANDLE handles[helper::kSlots] = {}, order = nullptr;
    VkResult r = l.d.timeline(&l.order, vk::Share::Export, &order);
    constexpr VkImageUsageFlags kUse = VK_IMAGE_USAGE_TRANSFER_SRC_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT | VK_IMAGE_USAGE_SAMPLED_BIT;
    const struct { helper::Slot slot; VkFormat format; VkImageUsageFlags usage; } pictures[] = {
        {helper::Colour, VK_FORMAT_R16G16B16A16_SFLOAT, kUse}, {helper::Motion, VK_FORMAT_R16G16_SFLOAT, kUse},
        {helper::Result, VK_FORMAT_R16G16B16A16_SFLOAT, kUse | VK_IMAGE_USAGE_STORAGE_BIT}};
    for (const auto& p : pictures) {
        const bool up = p.slot == helper::Result;
        if (!r) r = l.d.make(l.pictures[p.slot], p.format, up ? toW : w, up ? toH : h, p.usage, vk::Share::Export, &handles[p.slot]);
        s.pictures[p.slot] = {0, uint32_t(p.format), up ? toW : w, up ? toH : h, p.usage};
    }
    for (helper::Slot i : {helper::Screen, helper::Between}) {
        if (g_wantBetween == Method::None) break;
        const VkFormat f = VK_FORMAT_A2B10G10R10_UNORM_PACK32; // contact.cpp's
        const VkImageUsageFlags u = kUse | VK_IMAGE_USAGE_STORAGE_BIT;
        if (!r) r = l.d.make(l.pictures[i], f, o.w, o.h, u, vk::Share::Export, &handles[i]);
        s.pictures[i] = {0, uint32_t(f), o.w, o.h, u};
    }
    for (helper::Slot i : {helper::Depth, helper::Was}) {
        if (i == helper::Depth ? !wantsDepth() : !wantsWas()) continue;
        if (!r) r = l.d.make(l.pictures[i], VK_FORMAT_R32_SFLOAT, w, h, kUse, vk::Share::Export, &handles[i]);
        s.pictures[i] = {0, uint32_t(VK_FORMAT_R32_SFLOAT), w, h, kUse};
    }
    const VkCommandPoolCreateInfo pc = {VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO, nullptr, VK_COMMAND_POOL_CREATE_RESET_COMMAND_BUFFER_BIT, l.d.family};
    if (!r) r = l.d.vkCreateCommandPool(l.d.device, &pc, nullptr, &l.pool);
    const VkCommandBufferAllocateInfo ca = {VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO, nullptr, l.pool, VK_COMMAND_BUFFER_LEVEL_PRIMARY, kAtOnce};
    if (!r) r = l.d.vkAllocateCommandBuffers(l.d.device, &ca, l.in);
    if (!r) r = l.d.vkAllocateCommandBuffers(l.d.device, &ca, l.out);
    l.wake = CreateEventW(nullptr, FALSE, FALSE, nullptr);

    STARTUPINFOW si = {};
    si.cb = sizeof si;
    PROCESS_INFORMATION pi = {};
    wchar_t exe[MAX_PATH + 32], line[MAX_PATH + 128];
    _snwprintf(exe, MAX_PATH + 32, L"%ls\\TransformedUpscaler.exe", g_folder);
    _snwprintf(line, MAX_PATH + 128, L"\"%ls\" %hs", exe, name);
    bool ok = !r && l.wake;
    if (!ok) failed("the graphics card can't share pictures between programs", r);
    if (ok && !CreateProcessW(exe, line, nullptr, nullptr, FALSE, CREATE_SUSPENDED, nullptr, g_folder, &si, &pi)) ok = failed("TransformedUpscaler.exe doesn't start", GetLastError());
    const HANDLE me = GetCurrentProcess();
    const auto give = [&](HANDLE h, uint64_t& to) {
        HANDLE there = nullptr;
        ok = ok && DuplicateHandle(me, h, pi.hProcess, &there, 0, FALSE, DUPLICATE_SAME_ACCESS);
        to = reinterpret_cast<uintptr_t>(there);
    };
    if (ok) {
        give(order, s.semaphore);
        give(l.wake, s.wake);
        give(me, s.parent);
        for (int i = 0; i < helper::kSlots; i++)
            if (handles[i]) give(handles[i], s.pictures[i].handle);
        if (!ok) failed("the helper can't be given the pictures", GetLastError());
    }
    for (HANDLE i : handles)
        if (i) CloseHandle(i);
    if (order) CloseHandle(order);
    l.process = pi.hProcess;
    if (!ok) {
        if (pi.hProcess) TerminateProcess(pi.hProcess, 6);
        return false;
    }
    // Whatever happens to the game, the helper ends with it: the system closes this handle, and with it the group.
    static const HANDLE group = CreateJobObjectW(nullptr, nullptr);
    JOBOBJECT_EXTENDED_LIMIT_INFORMATION limit = {};
    limit.BasicLimitInformation.LimitFlags = JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE;
    if (!group || !SetInformationJobObject(group, JobObjectExtendedLimitInformation, &limit, sizeof limit) || !AssignProcessToJobObject(group, pi.hProcess))
        g_log("upscaler: not tied to the game (%lu)", GetLastError()); // it still looks for itself
    l.watcher = CreateThread(nullptr, 64 << 10, watch, &l, STACK_SIZE_PARAM_IS_A_RESERVATION, nullptr);
    note(l, Trial::Starting); // making its parts already gives the card work
    ResumeThread(pi.hThread);
    CloseHandle(pi.hThread);
    g_log("upscaler: starting, %ux%u to %ux%u", w, h, toW, toH);
    tellRoom("started");
    return true;
}

// The helper ends, and everything shared goes once the card is done with it.
void stop() {
    Link* const l = g_link;
    g_link = nullptr;
    if (!l) return;
    if (l->process) TerminateProcess(l->process, 0); // the watcher sees to what it leaves undone
    if (l->watcher) {
        WaitForSingleObject(l->watcher, 10000);
        CloseHandle(l->watcher);
    }
    waitForAll(*l);
    if (l->lost) tell(*l, "stopped");
    if (l->process) CloseHandle(l->process);
    if (l->wake) CloseHandle(l->wake);
    if (l->d.vkDestroyImage) {
        for (auto& i : l->pictures) l->d.free(i);
        if (l->pool) l->d.vkDestroyCommandPool(l->d.device, l->pool, nullptr);
        if (l->order) l->d.vkDestroySemaphore(l->d.device, l->order, nullptr);
    }
    if (l->s) UnmapViewOfFile(l->s);
    delete l;
}

struct Theirs { // one of the game's or the fix's pictures, as Vulkan has it
    VkImage image;
    VkImageLayout layout;
    bool find(IDirect3DTexture9* t) {
        VulkanTexture* v = nullptr;
        if (!t || FAILED(t->QueryInterface(kTexture, reinterpret_cast<void**>(&v))) || !v) return false;
        VkImageCreateInfo i = {VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO};
        const HRESULT r = v->GetVulkanImageInfo(&image, &layout, &i);
        v->Release();
        return SUCCEEDED(r) && image;
    }
};

void copy(const vk::Device& d, VkCommandBuffer c, VkImage from, VkImage to, UINT w, UINT h) {
    const VkImageCopy r = {{VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1}, {}, {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1}, {}, {w, h, 1}};
    d.vkCmdCopyImage(c, from, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, to, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &r);
}

struct Pair {
    IDirect3DTexture9* game; // null: left out
    helper::Slot slot;
};

#ifdef TP_TIMES
#include "../../tests/fix/upscaler/times.h"
#else
#define TIMED(i)
#define TIMED_CARD(c, i)
#endif

// Gives the helper a job with its pictures, and has the result copied back when it's done. All on the card's own time.
bool send(IDirect3DDevice9* dev, Link& l, helper::Job j, std::initializer_list<Pair> gives, Pair takes) {
    helper::Shared& s = *l.s;
    VulkanDevice* v = nullptr;
    if (FAILED(dev->QueryInterface(kDevice, reinterpret_cast<void**>(&v))) || !v) return false;
    v->Release(); // the device itself, which the game holds
    TIMED(0);
    // First the helper is told, so that it gets ready while the game's drawing is being finished here.
    AcquireSRWLockExclusive(&l.lock);
    if (l.lost) return ReleaseSRWLockExclusive(&l.lock), false;
    const uint64_t n = l.job + 1;
    s.jobs[n % helper::kJobs] = j;
    l.job = n;
    __atomic_store_n(&s.asked, n, __ATOMIC_RELEASE);
    ReleaseSRWLockExclusive(&l.lock);
    SetEvent(l.wake);
    TIMED(1);

    v->FlushRenderingCommands();
    TIMED(2);
    Theirs theirs[helper::kSlots], back;
    bool found = back.find(takes.game);
    int count = 0;
    for (const Pair& i : gives) found = (!i.game || theirs[count].find(i.game)) && found, count++;
    if (n > kAtOnce) {
        const uint64_t before = helper::taken(n - kAtOnce);
        const VkSemaphoreWaitInfo wait = {VK_STRUCTURE_TYPE_SEMAPHORE_WAIT_INFO, nullptr, 0, 1, &l.order, &before};
        l.d.vkWaitSemaphores(l.d.device, &wait, 10'000'000'000);
        letGo(l, n - kAtOnce);
    }
    hold(l, n, takes.game);
    for (const Pair& i : gives) hold(l, n, i.game);
    TIMED(3);
    const VkCommandBuffer in = l.in[n % kAtOnce], out = l.out[n % kAtOnce];
    const VkCommandBufferBeginInfo b = {VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO, nullptr, VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT, nullptr};
    constexpr auto kFrom = VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, kTo = VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, kShared = VK_IMAGE_LAYOUT_GENERAL;
    constexpr uint32_t kThem = VK_QUEUE_FAMILY_EXTERNAL;
    const auto move = [&](VkCommandBuffer c, VkImage from, VkImage to, helper::Slot slot) {
        const bool screen = slot == helper::Screen || slot == helper::Between;
        const bool up = screen || slot == helper::Result;
        const uint32_t w = up ? j.toW : j.w, h = up ? j.toH : j.h;
        if (!screen) return copy(l.d, c, from, to, w, h);
        const VkOffset3D corner = {int32_t(w), int32_t(h), 1}; // finished pictures have their channels in another order: a blit sorts that out
        const VkImageBlit r = {{VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1}, {{}, corner}, {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1}, {{}, corner}};
        l.d.vkCmdBlitImage(c, from, kFrom, to, kTo, 1, &r, VK_FILTER_NEAREST);
    };

    l.d.vkBeginCommandBuffer(in, &b);
    TIMED_CARD(in, 0);
    vk::Image& result = l.pictures[takes.slot];
    vk::Barriers before, after;
    if (result.layout != kShared) l.d.barrier(in, result, kShared); // unknown until it was used once
    after.add(result, kShared, l.d.family, kThem);
    count = 0;
    for (const Pair& i : gives) {
        vk::Image& to = l.pictures[i.slot];
        const Theirs& from = theirs[count++];
        if (!i.game) continue;
        to.layout = VK_IMAGE_LAYOUT_UNDEFINED; // all of it is written anew, so there's nothing to take back
        before.add(to, kTo);
        after.add(to, kShared, l.d.family, kThem);
        if (!found) continue;
        before.add(from.image, from.layout, kFrom);
        after.add(from.image, kFrom, from.layout);
    }
    l.d.barriers(in, before);
    count = 0;
    for (const Pair& i : gives) {
        const Theirs& from = theirs[count++];
        if (i.game && found) move(in, from.image, l.pictures[i.slot].image, i.slot);
    }
    l.d.barriers(in, after);
    TIMED_CARD(in, 1);
    l.d.vkEndCommandBuffer(in);

    l.d.vkBeginCommandBuffer(out, &b);
    TIMED_CARD(out, 4);
    vk::Barriers start, end;
    start.add(result, kFrom, kThem, l.d.family);
    end.add(result, kShared);
    if (found) {
        start.add(back.image, back.layout, kTo);
        end.add(back.image, kTo, back.layout);
    }
    l.d.barriers(out, start);
    TIMED_CARD(out, 2);
    if (found) move(out, result.image, back.image, takes.slot);
    l.d.barriers(out, end);
    TIMED_CARD(out, 3);
    l.d.vkEndCommandBuffer(out);

    TIMED(4);
    if (n == 1) note(l, Trial::Starting);
    v->LockSubmissionQueue();
    TIMED(5);
    const VkResult r1 = l.d.submit(in, l.order, 0, helper::given(n)), r2 = l.d.submit(out, l.order, helper::worked(n), helper::taken(n));
    v->ReleaseSubmissionQueue();
    TIMED(6);
    if (n <= 3) g_log("upscaler: job %u is given, %ux%u to %ux%u (%d %d)", unsigned(n), j.w, j.h, j.toW, j.toH, r1, r2);
    if (!found || r1 || r2) {
        g_log("upscaler: pictures %d, %d %d", found, r1, r2);
        giveUp("a job can't be given to it (pictures %d, %d %d)", found, r1, r2);
    }
    return found && !r1 && !r2;
}

helper::Job g_scene;    // the last one drawn, for the picture in between
int g_scenes;           // drawn since the last Present. More than one: split-screen
int g_lastScenes;       // of those, in the last frame that could have had a picture in between
IDirect3DTexture9* g_sceneMotion; // its motion, only good in the same frame
bool g_smooth;          // this view's antialiased picture is to be kept for it too
bool g_between;         // the last frame had a picture in between, so there's something to go on from

Camera g_lastCameras[helper::kViews];

struct ToLast { float c[16]; }; // the constants of was.hlsl
// Before the view is upscaled: from then on its camera is the last one.
// `back`: for the points of something that moves by itself, the way from where it is to where it was.
ToLast toLast(const Frame& f, const float* back = nullptr) {
    static constexpr float kStays[12] = {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0};
    if (!back) back = kStays;
    const Camera &now = f.camera, &old = f.follows ? g_lastCameras[f.view] : now;
    const auto dot = [](const float* a, const float* b) { return a[0] * b[0] + a[1] * b[1] + a[2] * b[2]; };
    const float up = tanf(now.fov / 2), side = up * now.aspect, oldUp = tanf(old.fov / 2), oldSide = oldUp * old.aspect;
    float right[3], above[3], ahead[3], gone[3]; // the camera's, taken back
    for (int i = 0; i < 3; i++) {
        const float* const m = back + i * 4;
        right[i] = dot(m, now.right);
        above[i] = dot(m, now.up);
        ahead[i] = dot(m, now.ahead);
        gone[i] = dot(m, now.at) + m[3] - old.at[i];
    }
    const float* const axes[3] = {old.right, old.up, old.ahead};
    const float by[3] = {1 / oldSide, 1 / oldUp, 1}, jitter[2] = {f.shift.x, f.shift.y};
    float r[3][4];
    for (int i = 0; i < 3; i++) {
        r[i][0] = dot(right, axes[i]) * side * by[i];
        r[i][1] = dot(above, axes[i]) * up * by[i];
        r[i][2] = dot(ahead, axes[i]) * by[i] - jitter[0] * r[i][0] - jitter[1] * r[i][1];
        r[i][3] = dot(gone, axes[i]) * by[i];
    }
    for (int i = 0; i < 2; i++) // the vectors don't have the jitter in them, so both pictures count as moved by the same
        for (int k = 0; k < 4; k++) r[i][k] += jitter[i] * r[2][k];
    const float a = now.farthest / (now.farthest - now.nearest), b = -now.nearest * a;
    return {{r[0][0], r[0][1], r[0][2], r[0][3], r[1][0], r[1][1], r[1][2], r[1][3], r[2][0], r[2][1], r[2][2], r[2][3], a, b, f.w / 2.f, f.h / 2.f}};
}

// The distances as a picture that can be copied, by either of our shaders.
bool distances(IDirect3DDevice9* dev, const Frame& f, frame::Picture& to, IDirect3DPixelShader9*& shader, const DWORD* code, const float (&c)[16]) {
    if (!shader) frame::raw.CreatePixelShader(dev, code, &shader);
    D3DSURFACE_DESC d = {};
    if (to.surface) to.surface->GetDesc(&d);
    if (d.Width != f.w || d.Height != f.h) {
        to.free();
        to.make(dev, f.w, f.h, D3DFMT_R32F);
    }
    if (!shader || !to.surface) return false;
    frame::pass(dev, to.surface, shader, {f.depth, f.motion}, c, true);
    return true;
}

// For the log: whether what the player chose does its work. A vendor can start well and then fail every job, which leaves
// the scene black: nothing takes its place, so the log has to say so.
void tellResult(Link& l) {
    if (g_want == Method::None) return;
    constexpr uint32_t kSure = 10; // jobs in a row
    const uint32_t failing = __atomic_load_n(&l.s->failing, __ATOMIC_ACQUIRE);
    if (failing >= kSure && l.result != Link::Result::Fails) {
        l.result = Link::Result::Fails;
        note(l, Trial::Over);
        g_log("anti-aliasing: %s is on, but it FAILS on every frame. Nothing takes its place, so the 3D scene can be black. upscaler.log has the error", l.s->name);
    } else if (!failing && l.result != Link::Result::Works && __atomic_load_n(&l.s->worked, __ATOMIC_ACQUIRE) >= kSure && reached(l) / 3 >= kSure) {
        l.result = Link::Result::Works;
        note(l, Trial::Over);
        g_log("anti-aliasing: %s is running, %ux%u to %ux%u", l.s->name, l.s->w, l.s->h, l.s->upW, l.s->upH);
    }
}

// A cut or a teleport: the camera is somewhere it can't have moved to.
bool jumped(const helper::Job& now, const helper::Job& last) {
    float gone = 0, turned = 0;
    for (int i = 0; i < 3; i++) {
        gone += (now.at[i] - last.at[i]) * (now.at[i] - last.at[i]);
        turned += now.ahead[i] * last.ahead[i];
    }
    return gone > 15 * 15 || turned < 0.8f;
}

} // namespace

const char* missing(const wchar_t* folder, Method antialiasing, Method generation) {
    const auto lacks = [&](const wchar_t* name) {
        wchar_t path[MAX_PATH + 64];
        _snwprintf(path, MAX_PATH + 64, L"%ls\\%ls", folder, name);
        return GetFileAttributesW(path) == INVALID_FILE_ATTRIBUTES;
    };
    if (antialiasing == Method::None && generation == Method::None) return nullptr;
    if (lacks(L"TransformedUpscaler.exe")) return "TransformedUpscaler.exe isn't in upscalers";
    if ((antialiasing == Method::Fsr || generation == Method::Fsr) && lacks(L"amd_fidelityfx_loader_vk.dll")) return "amd_fidelityfx_loader_vk.dll isn't in upscalers";
    if (antialiasing == Method::Fsr && lacks(L"amd_fidelityfx_upscaler_vk.dll")) return "amd_fidelityfx_upscaler_vk.dll isn't in upscalers";
    if (generation == Method::Fsr && lacks(L"amd_fidelityfx_framegeneration_vk.dll")) return "amd_fidelityfx_framegeneration_vk.dll isn't in upscalers";
    if (antialiasing == Method::Dlss && lacks(L"nvngx_dlss.dll")) return "nvngx_dlss.dll isn't in upscalers";
    if (generation == Method::Dlss && lacks(L"nvngx_dlssg.dll")) return "nvngx_dlssg.dll isn't in upscalers";
    return nullptr;
}

void install(const wchar_t* folder, frame::Log log) {
    wcsncpy(g_folder, folder, MAX_PATH - 1);
    g_log = log;
}

void want(Method antialiasing, Method generation) {
    if (antialiasing == g_want && generation == g_wantBetween) return;
    g_want = antialiasing;
    g_wantBetween = generation;
    g_gaveUp = false;
    stop();
}

void preset(int dlss) { g_preset = dlss; }
void fsrVersion(int major) { g_fsr = major == 4 ? 4 : 3; }
void onTrial(void (*f)(Trial, const char*)) { g_note = f; }
void debugPicture(bool on) { g_debug = on; }
Method wanted() { return g_want; }
bool active() { return g_want != Method::None || g_wantBetween != Method::None; }
bool ready() { return g_link && !g_link->lost && g_link->s && __atomic_load_n(&g_link->s->state, __ATOMIC_ACQUIRE) == helper::State::Ready; }
bool gaveUp() { return g_gaveUp; }
const char* why() { return g_why; }
bool unproven() { return g_link && g_link->s && g_link->job && !__atomic_load_n(&g_link->s->worked, __ATOMIC_ACQUIRE); }
bool generates() { return g_wantBetween != Method::None && ready() && g_lastScenes == 1; }

void update(IDirect3DDevice9* dev, UINT w, UINT h, UINT toW, UINT toH, const Output& o) {
    g_frame++;
    ULONGLONG now;
    GetSystemTimePreciseAsFileTime(reinterpret_cast<FILETIME*>(&now));
    g_ms = std::clamp(float(LONGLONG(now - g_last)) / 10000, 1.f, 100.f);
    g_last = now;
    if (!active() || g_gaveUp) return;
    if (g_link) {
        Link& l = *g_link;
        const helper::State state = __atomic_load_n(&l.s->state, __ATOMIC_ACQUIRE);
        if (state == helper::State::Ready && !l.told) {
            l.told = true;
            g_log("upscaler: %s is ready", l.s->name);
            if (!l.job) note(l, Trial::Over); // until the first job
            if (l.s->vendor == helper::Vendor::Fsr && l.s->newest && l.s->newest < l.s->fsr)
                g_log("upscaler: FSR %u was chosen, but AMD's library has none for this graphics card and driver, so it's %s", l.s->fsr, l.s->name);
            if (g_wantBetween != Method::None && !l.s->generates) g_log("frame generation: this graphics card can't run it");
            if (g_want != Method::None && !l.s->upscales) { // else the game's FXAA would be off with nothing in its place
                g_log("upscaler: this graphics card can't run %s's anti-aliasing", l.s->name);
                giveUp("this graphics card can't run it");
                stop();
                return;
            }
        }
        letGo(l, reached(l) / 3);
        tellResult(l);
        const bool failed = state == helper::State::Failed;
        if (failed || l.lost) {
            DWORD code = 0;
            GetExitCodeProcess(l.process, &code);
            g_log("upscaler: %s (%lu)", failed ? l.s->message : "the helper has ended", code);
            // Ending before anything worked is as bad as hanging. Not 2: a helper of another version. Over doesn't undo Hung.
            note(l, l.result != Link::Result::Works && (cardLost(l) || (!failed && code != 2)) ? Trial::Hung : Trial::Over);
            if (failed) giveUp("%s", l.s->message);
            else if (code == 5) giveUp("a job took over %lu s, so TransformedUpscaler.exe was ended", kPatience / 1000);
            else giveUp("TransformedUpscaler.exe ended by itself (%lu)", code);
            stop();
            return;
        }
        if (l.s->w == w && l.s->h == h && l.s->upW == toW && l.s->upH == toH && l.s->toW == o.w && l.s->toH == o.h && !l.s->hdr == !o.hdr) return;
        stop();
    }
    if (!w || !h) return;
    if (!start(dev, w, h, toW, toH, o)) {
        g_gaveUp = true;
        stop();
    }
}

bool run(IDirect3DDevice9* dev, const Frame& f) {
    if (!ready() || f.view < 0 || f.view >= helper::kViews) return false;
    Link& l = *g_link;
    helper::Shared& s = *l.s;
    D3DSURFACE_DESC to = {};
    if (f.result) f.result->GetLevelDesc(0, &to);
    if (f.w > s.w || f.h > s.h || to.Width > s.upW || to.Height > s.upH || !f.colour || !f.result || !f.motion || !f.depth) return false;
    const bool was = wantsWas(), depth = wantsDepth();
    if (was && !distances(dev, f, g_was, g_wasShader, kWas, toLast(f).c)) return false;
    if (depth && !distances(dev, f, g_depth, g_copy, kCopy, {})) return false;
    const bool shading = generates() && !f.view;
    if (shading) {
        const float up = tanf(f.camera.fov / 2);
        contact::solid(scaled::game(f.depth), f.motion, f.w, f.h, toLast(f).c, {up * f.camera.aspect, up}); // the game's own: it still adds water to it
    }
    g_smooth = shading;
    g_lastCameras[f.view] = f.camera;

    helper::Job j = {};
    j.work = helper::Work::Upscale;
    j.view = f.view;
    j.w = f.w;
    j.h = f.h;
    j.toW = to.Width;
    j.toH = to.Height;
    j.jitterX = f.shift.jitterX;
    j.jitterY = f.shift.jitterY;
    j.ms = g_ms;
    j.nearest = f.camera.nearest;
    j.farthest = f.camera.farthest;
    j.fov = f.camera.fov;
    j.aspect = f.camera.aspect;
    j.reset = !f.follows || l.frames[f.view] + 1 != g_frame;
    memcpy(j.right, f.camera.right, sizeof j.right);
    memcpy(j.up, f.camera.up, sizeof j.up);
    memcpy(j.ahead, f.camera.ahead, sizeof j.ahead);
    memcpy(j.at, f.camera.at, sizeof j.at);
    j.frame = g_frame;
    l.frames[f.view] = g_frame;
    j.reset = j.reset || (g_scene.frame && jumped(j, g_scene) && !f.view);
    if (!f.view) g_scene = j;
    g_scenes++;
    g_sceneMotion = f.motion;
    const bool sent = s.upscales && send(dev, l, j, {{f.colour, helper::Colour}, {f.motion, helper::Motion}, {depth ? g_depth.texture : nullptr, helper::Depth}, {was ? g_was.texture : nullptr, helper::Was}}, {f.result, helper::Result});
    return sent;
}

void finished(IDirect3DDevice9* dev, IDirect3DTexture9* scene) {
    if (std::exchange(g_smooth, false)) contact::smoothed(dev, scene);
}

void occlusion(IDirect3DDevice9* dev, const Frame& f, const contact::Quad& q, bool blurred) {
    if (generates() && !f.view && f.follows && f.motion && f.depth) {
        const float(*back)[12];
        static float ways[motion::kMovers][3][4];
        const UINT n = motion::movers(&back);
        for (UINT i = 0; i < n; i++) memcpy(ways[i], toLast(f, back[i]).c, sizeof ways[i]);
        contact::occlusion(dev, q, f.depth, f.motion, f.w, f.h, toLast(f).c, ways, n, blurred);
    }
}

namespace {
bool generate(IDirect3DDevice9* dev, IDirect3DTexture9* finished, IDirect3DTexture9* bare, IDirect3DTexture9* to) {
    const int scenes = g_scenes;
    const bool followed = g_between, prepared = generates();
    g_lastScenes = finished && bare && to ? scenes : 0;
    g_scenes = 0;
    g_between = false;
    if (!prepared || !generates() || !g_link->s->generates || !g_link->pictures[helper::Between].image) return false;
    helper::Job j = g_scene;
    j.work = helper::Work::Generate;
    j.debug = g_debug;
    j.toW = g_link->s->toW;
    j.toH = g_link->s->toH;
    j.reset = j.reset || !followed;
    const contact::Pictures* const p = contact::off(dev, bare, j.toW, j.toH);
    if (!p) return false;
    if (!g_link->s->upscales) { // the upscaler's job would have brought these
        j.jitterX = j.jitterY = 0;
        g_between = send(dev, *g_link, j, {{p->screen, helper::Screen}, {g_sceneMotion, helper::Motion}, {wantsDepth() ? g_depth.texture : nullptr, helper::Depth}, {wantsWas() ? g_was.texture : nullptr, helper::Was}}, {p->between, helper::Between});
    } else g_between = send(dev, *g_link, j, {{p->screen, helper::Screen}}, {p->between, helper::Between});
    if (!g_between || j.reset) return false; // the first after a cut only shows the helper where things are
    return overlay::put(dev, contact::on(dev), finished, bare, to);
}
} // namespace

bool between(IDirect3DDevice9* dev, IDirect3DTexture9* finished, IDirect3DTexture9* bare, IDirect3DTexture9* to) {
    const bool made = generate(dev, finished, bare, to);
    contact::next(dev);
    return made;
}

void release() {
    if (g_link) waitForAll(*g_link); // a reset fails while anything still holds one of the game's
    contact::release();
    g_depth.free();
    g_was.free();
    frame::drop(g_copy);
    frame::drop(g_wasShader);
}

} // namespace upscale

#else // built without the vendors' SDKs

namespace upscale {
const char* missing(const wchar_t*, Method antialiasing, Method generation) {
    return antialiasing == Method::None && generation == Method::None ? nullptr : "this build has neither FSR nor DLSS";
}
void install(const wchar_t*, frame::Log) {}
void want(Method, Method) {}
void preset(int) {}
void fsrVersion(int) {}
void onTrial(void (*)(Trial, const char*)) {}
void debugPicture(bool) {}
Method wanted() { return Method::None; }
bool active() { return false; }
void update(IDirect3DDevice9*, UINT, UINT, UINT, UINT, const Output&) {}
bool between(IDirect3DDevice9*, IDirect3DTexture9*, IDirect3DTexture9*, IDirect3DTexture9*) { return false; }
bool ready() { return false; }
bool gaveUp() { return false; }
const char* why() { return ""; }
bool unproven() { return false; }
bool generates() { return false; }
bool run(IDirect3DDevice9*, const Frame&) { return false; }
void finished(IDirect3DDevice9*, IDirect3DTexture9*) {}
void occlusion(IDirect3DDevice9*, const Frame&, const contact::Quad&, bool) {}
void release() {}
} // namespace upscale

#endif
