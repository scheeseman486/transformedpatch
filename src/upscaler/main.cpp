// The helper: a 64-bit program that runs AMD's or Nvidia's upscaler for the game, which is 32-bit. The fix starts it, and it
// ends with the game. It has no window and touches no files but its log. What the two say to each other is in link.h.
#include "device.h"
#include "trace.h"
#include "../fix/user_folder.h"

#include <stdarg.h>
#include <stdio.h>
#include <string.h>

namespace {

FILE* g_log;

// Hands back what it gets, for tests of everything around the upscalers.
struct Copy final : Vendor {
    vk::Device* d = nullptr;
    bool start(vk::Device& dev, helper::Shared& s) override {
        d = &dev;
        s.upscales = s.generates = 1;
        snprintf(s.name, sizeof s.name, "copy");
        return true;
    }
    bool blit(VkCommandBuffer c, const vk::Image& from, const vk::Image& to, uint32_t w, uint32_t h, uint32_t toW, uint32_t toH) const {
        const VkImageBlit r = {{VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1}, {{0, 0, 0}, {int(w), int(h), 1}}, {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1}, {{0, 0, 0}, {int(toW), int(toH), 1}}};
        d->vkCmdBlitImage(c, from.image, VK_IMAGE_LAYOUT_GENERAL, to.image, VK_IMAGE_LAYOUT_GENERAL, 1, &r, VK_FILTER_NEAREST);
        return true;
    }
    bool upscale(VkCommandBuffer c, const helper::Job& j, const Pictures& p) override { return blit(c, *p.colour, *p.result, j.w, j.h, j.toW, j.toH); }
    bool generate(VkCommandBuffer c, const helper::Job& j, const Pictures& p) override { return blit(c, *p.screen, *p.between, j.toW, j.toH, j.toW, j.toH); }
    void stop() override {}
};

constexpr int kAtOnce = trace::kJobs; // jobs handed to the graphics card and not known to be done
#ifdef TP_TIMES
constexpr uint32_t kStamps = 3; // of the card's clock for each
#else
constexpr uint32_t kStamps = 2;
#endif

struct Slot {
    VkCommandBuffer commands;
    uint64_t job;
    helper::Work work;
};

struct Helper {
    helper::Shared& s;
    vk::Device d = {};
    Vendor *vendor = nullptr, *generator = nullptr; // the same one, when both jobs are its
    vk::Image pictures[helper::kSlots];
    VkSemaphore order = VK_NULL_HANDLE;
    VkQueryPool times = VK_NULL_HANDLE;
    float tick = 0; // of the card's clock, ms
    Slot slots[kAtOnce] = {};
    bool first = true;

    bool start() {
        const auto make = [](helper::Vendor v) -> Vendor* { return v == helper::Vendor::Fsr ? makeFsr() : v == helper::Vendor::Dlss ? makeDlss() : v == helper::Vendor::Copy ? new Copy : nullptr; };
        vendor = make(s.vendor);
        generator = s.generator == s.vendor ? vendor : make(s.generator);
        if (!openDevice(d, vendor, s, generator == vendor ? nullptr : generator)) return false;
        if (vendor && (!vendor->start(d, s) || !s.upscales)) return false;
        const uint32_t upscales = s.upscales; // each says what it can do, and only one is asked for it
        if (generator && generator != vendor && !generator->start(d, s)) {
            s.generates = 0;
            if (!vendor) return false;
            say("no frame generation: %s", s.message);
        }
        s.upscales = vendor ? upscales : 0;
        if (!generator) s.generates = 0;
        if (!vendor && !s.generates) return snprintf(s.message, sizeof s.message, "This graphics card can't run that frame generation"), false;
        HANDLE h = reinterpret_cast<HANDLE>(s.semaphore);
        VkResult r = d.timeline(&order, vk::Share::Import, &h);
        for (int i = 0; i < helper::kSlots && !r; i++) {
            const helper::Picture& p = s.pictures[i];
            if (!p.handle) continue;
            h = reinterpret_cast<HANDLE>(p.handle);
            r = d.make(pictures[i], VkFormat(p.format), p.w, p.h, p.usage, vk::Share::Import, &h);
            pictures[i].layout = VK_IMAGE_LAYOUT_GENERAL;
        }
        if (r) return snprintf(s.message, sizeof s.message, "the game's pictures don't open (%d)", r), false;
        VkCommandPool pool;
        const VkCommandPoolCreateInfo pc = {VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO, nullptr, VK_COMMAND_POOL_CREATE_RESET_COMMAND_BUFFER_BIT, d.family};
        r = d.vkCreateCommandPool(d.device, &pc, nullptr, &pool);
        const VkCommandBufferAllocateInfo ca = {VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO, nullptr, pool, VK_COMMAND_BUFFER_LEVEL_PRIMARY, 1};
        for (Slot& i : slots)
            if (!r) r = d.vkAllocateCommandBuffers(d.device, &ca, &i.commands);
        const VkQueryPoolCreateInfo qc = {VK_STRUCTURE_TYPE_QUERY_POOL_CREATE_INFO, nullptr, 0, VK_QUERY_TYPE_TIMESTAMP, kAtOnce * kStamps, 0};
        if (!r) r = d.vkCreateQueryPool(d.device, &qc, nullptr, &times);
        if (r) return snprintf(s.message, sizeof s.message, "the graphics card has no room (%d)", r), false;
        VkPhysicalDeviceProperties2 p = {VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_PROPERTIES_2};
        d.vkGetPhysicalDeviceProperties2(d.physical, &p);
        tick = p.properties.limits.timestampPeriod / 1e6f;
        trace::start(d, order);
        prepare();
        return true;
    }

    // The vendors' parts take up to half a second to make. Now nobody waits for it; with the first job the race would.
    void prepare() {
        const auto picture = [&](int i) { return pictures[i].image ? &pictures[i] : nullptr; };
        const Pictures p = {picture(helper::Colour), picture(helper::Depth), picture(helper::Motion), picture(helper::Exposure), picture(helper::Result), picture(helper::Screen), picture(helper::Between), picture(helper::Was)};
        helper::Job j = {};
        j.w = s.w;
        j.h = s.h;
        const VkCommandBuffer c = slots[0].commands;
        const VkCommandBufferBeginInfo b = {VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO, nullptr, VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT, nullptr};
        if (d.vkBeginCommandBuffer(c, &b)) return;
        j.toW = s.upW; // as upscale.cpp asks for it
        j.toH = s.upH;
        if (vendor && s.upscales) vendor->prepare(c, j, p, true, false);
        j.toW = s.toW;
        j.toH = s.toH;
        if (generator && s.generates) generator->prepare(c, j, p, false, true);
        if (!d.vkEndCommandBuffer(c) && !d.submit(c, VK_NULL_HANDLE, 0, 0)) d.vkDeviceWaitIdle(d.device);
    }

#ifdef TP_RECORD // tests only: the last frames' pictures, written out when tests/fix/temporal/four.cpp has taken its first shot. For replay.cpp
#include "../../tests/fix/upscaler/record.h"
#endif

    bool reached(uint64_t value, uint64_t ns) const {
        const VkSemaphoreWaitInfo w = {VK_STRUCTURE_TYPE_SEMAPHORE_WAIT_INFO, nullptr, 0, 1, &order, &value};
        return d.vkWaitSemaphores(d.device, &w, ns) == VK_SUCCESS;
    }

    // The game waits for every job, so each is handed to the card whether it works out or not.
    bool work(uint64_t n) {
        const helper::Job j = s.jobs[n % helper::kJobs];
        const uint32_t at = uint32_t(n % kAtOnce);
        Slot& slot = slots[at];
        if (slot.job) {
            if (!reached(helper::worked(slot.job), 5'000'000'000)) return say("job %llu doesn't end", slot.job), false;
            uint64_t t[kStamps];
            if (!d.vkGetQueryPoolResults(d.device, times, at * kStamps, kStamps, sizeof t, t, 8, VK_QUERY_RESULT_64_BIT)) {
                s.cost[int(slot.work)] = float(t[1] - t[0]) * tick;
#ifdef TP_TIMES
                memcpy(s.ticks[slot.job % helper::kJobs], t, sizeof t);
#endif
            }
        }
        slot.job = n;
        slot.work = j.work;
        const VkCommandBuffer c = slot.commands;
        const VkCommandBufferBeginInfo b = {VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO, nullptr, VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT, nullptr};
        if (d.vkBeginCommandBuffer(c, &b)) return false;
        d.vkCmdResetQueryPool(c, times, at * kStamps, kStamps);
        trace::begin(n, c);
        trace::step(c, "start");

        const bool up = j.work == helper::Work::Upscale, plain = (up ? s.vendor : s.generator) == helper::Vendor::Copy;
        const auto reads = [&](int i) { return i == helper::Depth || i == helper::Was || i == helper::Motion || (up ? i == helper::Colour || i == helper::Exposure : i == helper::Screen); };
        const int to = up ? helper::Result : helper::Between;
        const auto ready = plain ? VK_IMAGE_LAYOUT_GENERAL : VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
        vk::Barriers take, give;
        for (int i = 0; i < helper::kSlots; i++)
            if (pictures[i].image && (reads(i) || i == to)) take.add(pictures[i], i == to ? VK_IMAGE_LAYOUT_GENERAL : ready, VK_QUEUE_FAMILY_EXTERNAL, d.family);
        d.barriers(c, take);
        trace::step(c, "taking the pictures");
        d.vkCmdWriteTimestamp(c, VK_PIPELINE_STAGE_ALL_COMMANDS_BIT, times, at * kStamps);
        const auto picture = [&](int i) { return pictures[i].image ? &pictures[i] : nullptr; };
        const Pictures p = {picture(helper::Colour), picture(helper::Depth), picture(helper::Motion), picture(helper::Exposure), picture(helper::Result), picture(helper::Screen), picture(helper::Between), picture(helper::Was)};
        const bool ok = up ? vendor && vendor->upscale(c, j, p) : generator && s.generates && generator->generate(c, j, p);
        trace::step(c, "all of the vendor's");
        d.vkCmdWriteTimestamp(c, VK_PIPELINE_STAGE_ALL_COMMANDS_BIT, times, at * kStamps + 1);
#ifdef TP_RECORD
        if (up) record(c, n, j);
#endif
        for (int i = 0; i < helper::kSlots; i++)
            if (pictures[i].image && (reads(i) || i == to)) give.add(pictures[i], VK_IMAGE_LAYOUT_GENERAL, d.family, VK_QUEUE_FAMILY_EXTERNAL);
        d.barriers(c, give);
        trace::step(c, "giving the pictures back");
#ifdef TP_TIMES
        d.vkCmdWriteTimestamp(c, VK_PIPELINE_STAGE_ALL_COMMANDS_BIT, times, at * kStamps + 2);
#endif
        if (!ok) {
            if (s.failed + 1 < n || !s.failed) say("job %llu failed", static_cast<unsigned long long>(n));
            s.failed = n;
        }
        if (up) __atomic_store_n(&s.failing, ok ? 0 : s.failing + 1, __ATOMIC_RELEASE);
        if (up && ok) __atomic_store_n(&s.worked, s.worked + 1, __ATOMIC_RELEASE);
        VkResult r = d.vkEndCommandBuffer(c);
        if (!r) r = d.submit(c, order, helper::given(n), helper::worked(n));
        if (r) say("job %llu isn't taken: %d", static_cast<unsigned long long>(n), r);
        else trace::handed(n);
#ifdef TP_RECORD
        write(n);
#endif
        return !r;
    }
};

} // namespace

void say(const char* f, ...) {
    if (!g_log) return;
    static const DWORD from = GetTickCount();
    char line[2048]; // in one piece, as more than one thread writes
    const int n = snprintf(line, sizeof line, "%7.1f  ", (GetTickCount() - from) / 1000.0);
    va_list a;
    va_start(a, f);
    vsnprintf(line + n, sizeof line - n, f, a);
    va_end(a);
    fprintf(g_log, "%s\n", line);
    fflush(g_log);
}

int WINAPI WinMain(HINSTANCE, HINSTANCE, LPSTR name, int) {
    if (!*name) return 1; // started by hand
    const HANDLE map = OpenFileMappingA(FILE_MAP_ALL_ACCESS, FALSE, name);
    auto* const s = map ? static_cast<helper::Shared*>(MapViewOfFile(map, FILE_MAP_ALL_ACCESS, 0, 0, sizeof(helper::Shared))) : nullptr;
    if (!s || s->version != helper::kVersion || s->size != sizeof *s) return 2;
    const std::wstring user = user_folder::named(); // handed on by the game
    g_log = user_folder::openLog(user.empty() ? s->folder + std::wstring(L"\\") : user_folder::inDocuments(user).logs, L"upscaler");

    static Helper h = {*s};
    const bool ok = h.start();
    if (!ok) say("%s", s->message);
    else trace::others(s->folder), say("ready: %s, upscales %u, generates %u, %ux%u to %ux%u, shown at %ux%u", s->name, s->upscales, s->generates, s->w, s->h, s->upW, s->upH, s->toW, s->toH);
    __atomic_store_n(&s->state, ok ? helper::State::Ready : helper::State::Failed, __ATOMIC_RELEASE);
    if (!ok) return 3;

    const HANDLE wait[] = {reinterpret_cast<HANDLE>(s->parent), reinterpret_cast<HANDLE>(s->wake)};
    uint64_t done = 0;
    for (;;) {
        while (done < __atomic_load_n(&s->asked, __ATOMIC_ACQUIRE))
            if (!h.work(++done)) TerminateProcess(GetCurrentProcess(), 4); // the fix carries on without it
        // Not forever: under Wine, a helper asleep doesn't notice when everything else there is ended by force.
        const DWORD r = WaitForMultipleObjects(2, wait, FALSE, 2000);
        DWORD code = STILL_ACTIVE;
        if (r == WAIT_TIMEOUT && (!GetExitCodeProcess(wait[0], &code) || code != STILL_ACTIVE)) break; // asking is what makes Wine notice
        if (r != WAIT_OBJECT_0 + 1 && r != WAIT_TIMEOUT) break;
    }
    say("the game has ended");
    TerminateProcess(GetCurrentProcess(), 0); // the system frees everything. An orderly end can hang in the vendors' libraries
    return 0;
}
