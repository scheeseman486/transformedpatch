#include "trace.h"
#include "vendor.h"

#include <psapi.h>
#include <stdio.h>
#include <string.h>

#include <algorithm>
#include <string>
#include <vector>

namespace trace {
namespace {

constexpr uint32_t kSteps = 160;
constexpr DWORD kSlow = 700; // ms, from when a job is worth a line

struct Run {
    uint64_t job;
    VkCommandBuffer commands;
    uint32_t count;
    DWORD handed; // 0: not yet
    int told;     // lines about it
    char names[kSteps][48];
} g_runs[kJobs];
SRWLOCK g_lock = SRWLOCK_INIT; // for the above and for resetting the times
Run* g_run; // the one being recorded

vk::Device* g_d;
VkSemaphore g_order;
VkQueryPool g_times;
PFN_vkResetQueryPool g_reset;
float g_tick; // ms

// ---- what the vendor's library does

struct {
    uint32_t shaders, pipelines, slowest, allocations, failures;
    uint64_t bytes;
    uint32_t types; // of memory, a bit for each
    double ms;
} g_did;
std::vector<uint32_t> g_abilities; // that its shaders say they need
struct Named { VkPipeline pipeline; char name[48]; };
std::vector<Named> g_pipelines;
char g_label[48];
VkPipeline g_bound;

double now() {
    LARGE_INTEGER t, f;
    QueryPerformanceCounter(&t);
    QueryPerformanceFrequency(&f);
    return double(t.QuadPart) * 1000 / double(f.QuadPart);
}

VkResult noted(VkResult r, const char* what) {
    if (r < 0 && g_did.failures++ < 20) say("fsr: %s failed (%d)", what, r);
    return r;
}

const char* abilityName(uint32_t a) { // SPIR-V's numbers for them
    switch (a) {
    case 0: case 1: case 49: case 50: case 55: case 56: return ""; // every card has these
    case 9: return "16-bit floats";
    case 22: return "16-bit integers";
    case 39: return "8-bit integers";
    case 4212: return "8-bit floats";
    case 4213: return "8-bit float matrices";
    case 4433: case 4434: return "16-bit buffers";
    case 4448: case 4449: return "8-bit buffers";
    case 5288: return "compute derivatives (quads)";
    case 5350: return "compute derivatives (linear)";
    case 5345: case 5346: return "Vulkan memory model";
    case 6016: case 6017: case 6018: case 6019: return "integer dot products";
    case 6022: return "cooperative matrices";
    }
    return a >= 61 && a <= 68 ? "groups" : nullptr;
}

PFN_vkCreateShaderModule o_CreateShaderModule;
VkResult VKAPI_PTR CreateShaderModule(VkDevice d, const VkShaderModuleCreateInfo* i, const VkAllocationCallbacks* a, VkShaderModule* m) {
    g_did.shaders++;
    const uint32_t* const code = i->pCode;
    const size_t words = i->codeSize / 4;
    for (size_t at = 5; at < words && (code[at] & 0xffff) == 17 && code[at] >> 16; at += code[at] >> 16) // OpCapability: they come first
        if (at + 1 < words && std::find(g_abilities.begin(), g_abilities.end(), code[at + 1]) == g_abilities.end()) g_abilities.push_back(code[at + 1]);
    return noted(o_CreateShaderModule(d, i, a, m), "vkCreateShaderModule");
}

PFN_vkCreateComputePipelines o_CreateComputePipelines;
VkResult VKAPI_PTR CreateComputePipelines(VkDevice d, VkPipelineCache c, uint32_t n, const VkComputePipelineCreateInfo* i, const VkAllocationCallbacks* a, VkPipeline* p) {
    const double from = now();
    const VkResult r = o_CreateComputePipelines(d, c, n, i, a, p);
    g_did.ms += now() - from;
    for (uint32_t k = 0; k < n; k++) {
        Named x = {p[k], ""};
        snprintf(x.name, sizeof x.name, "pipeline %u", g_did.pipelines++);
        g_pipelines.push_back(x);
    }
    return noted(r, "vkCreateComputePipelines");
}

PFN_vkAllocateMemory o_AllocateMemory;
VkResult VKAPI_PTR AllocateMemory(VkDevice d, const VkMemoryAllocateInfo* i, const VkAllocationCallbacks* a, VkDeviceMemory* m) {
    const VkResult r = o_AllocateMemory(d, i, a, m);
    if (r < 0 && g_did.failures++ < 20) say("fsr: no memory: %llu bytes of type %u (%d)", static_cast<unsigned long long>(i->allocationSize), i->memoryTypeIndex, r);
    if (r >= 0) {
        g_did.allocations++;
        g_did.bytes += i->allocationSize;
        g_did.types |= 1u << i->memoryTypeIndex;
    }
    return r;
}

// Those that are only looked at when they fail.
#define NOTED(name, args, use) \
    PFN_vk##name o_##name;     \
    VkResult VKAPI_PTR name args { return noted(o_##name use, "vk" #name); }
NOTED(CreateImage, (VkDevice d, const VkImageCreateInfo* i, const VkAllocationCallbacks* a, VkImage* o), (d, i, a, o))
NOTED(CreateBuffer, (VkDevice d, const VkBufferCreateInfo* i, const VkAllocationCallbacks* a, VkBuffer* o), (d, i, a, o))
NOTED(CreateImageView, (VkDevice d, const VkImageViewCreateInfo* i, const VkAllocationCallbacks* a, VkImageView* o), (d, i, a, o))
NOTED(CreateDescriptorPool, (VkDevice d, const VkDescriptorPoolCreateInfo* i, const VkAllocationCallbacks* a, VkDescriptorPool* o), (d, i, a, o))
NOTED(AllocateDescriptorSets, (VkDevice d, const VkDescriptorSetAllocateInfo* i, VkDescriptorSet* o), (d, i, o))
NOTED(BindImageMemory, (VkDevice d, VkImage i, VkDeviceMemory m, VkDeviceSize at), (d, i, m, at))
NOTED(BindBufferMemory, (VkDevice d, VkBuffer b, VkDeviceMemory m, VkDeviceSize at), (d, b, m, at))
NOTED(MapMemory, (VkDevice d, VkDeviceMemory m, VkDeviceSize at, VkDeviceSize n, VkMemoryMapFlags f, void** p), (d, m, at, n, f, p))
#undef NOTED

const char* bound() {
    if (*g_label) return g_label;
    for (const Named& p : g_pipelines)
        if (p.pipeline == g_bound) return p.name;
    return "?";
}

PFN_vkCmdBindPipeline o_CmdBindPipeline;
void VKAPI_PTR CmdBindPipeline(VkCommandBuffer c, VkPipelineBindPoint b, VkPipeline p) {
    g_bound = p;
    o_CmdBindPipeline(c, b, p);
}
PFN_vkCmdDispatch o_CmdDispatch;
void VKAPI_PTR CmdDispatch(VkCommandBuffer c, uint32_t x, uint32_t y, uint32_t z) {
    o_CmdDispatch(c, x, y, z);
    step(c, bound());
}
PFN_vkCmdDispatchIndirect o_CmdDispatchIndirect;
void VKAPI_PTR CmdDispatchIndirect(VkCommandBuffer c, VkBuffer b, VkDeviceSize at) {
    o_CmdDispatchIndirect(c, b, at);
    step(c, bound());
}

// Names for its steps and pipelines. Vulkan itself never sees these: they belong to an extension that isn't on.
void VKAPI_PTR CmdBeginDebugUtilsLabelEXT(VkCommandBuffer, const VkDebugUtilsLabelEXT* l) { snprintf(g_label, sizeof g_label, "%s", l && l->pLabelName ? l->pLabelName : ""); }
void VKAPI_PTR CmdEndDebugUtilsLabelEXT(VkCommandBuffer) { *g_label = 0; }
VkResult VKAPI_PTR SetDebugUtilsObjectNameEXT(VkDevice, const VkDebugUtilsObjectNameInfoEXT* i) {
    if (i && i->objectType == VK_OBJECT_TYPE_PIPELINE && i->pObjectName)
        for (Named& p : g_pipelines)
            if (reinterpret_cast<uint64_t>(p.pipeline) == i->objectHandle) snprintf(p.name, sizeof p.name, "%s", i->pObjectName);
    return VK_SUCCESS;
}

PFN_vkVoidFunction VKAPI_PTR get(VkDevice d, const char* name) {
    const PFN_vkVoidFunction f = g_d->vkGetDeviceProcAddr(d, name);
#define SEEN(n) \
    if (f && !strcmp(name, "vk" #n)) return o_##n = reinterpret_cast<PFN_vk##n>(f), reinterpret_cast<PFN_vkVoidFunction>(n);
    SEEN(CreateShaderModule) SEEN(CreateComputePipelines) SEEN(AllocateMemory) SEEN(CreateImage) SEEN(CreateBuffer) SEEN(CreateImageView)
    SEEN(CreateDescriptorPool) SEEN(AllocateDescriptorSets) SEEN(BindImageMemory) SEEN(BindBufferMemory) SEEN(MapMemory)
    SEEN(CmdBindPipeline) SEEN(CmdDispatch) SEEN(CmdDispatchIndirect)
#undef SEEN
#define OURS(n) \
    if (!f && !strcmp(name, "vk" #n)) return reinterpret_cast<PFN_vkVoidFunction>(n);
    OURS(CmdBeginDebugUtilsLabelEXT) OURS(CmdEndDebugUtilsLabelEXT) OURS(SetDebugUtilsObjectNameEXT)
#undef OURS
    return f;
}

// ---- how far the jobs are

uint32_t base(const Run& r) { return uint32_t(&r - g_runs) * kSteps; }

// How many steps are done, and the first that isn't. A lost card may still tell.
struct Progress {
    uint32_t done = 0, next = ~0u;
    uint64_t first = 0, last = 0;
    VkResult result = VK_SUCCESS;
};
Progress progress(const Run& r) {
    Progress p;
    for (uint32_t i = 0; g_times && i < r.count; i++) {
        uint64_t t[2] = {};
        const VkResult e = g_d->vkGetQueryPoolResults(g_d->device, g_times, base(r) + i, 1, sizeof t, t, sizeof t, VK_QUERY_RESULT_64_BIT | VK_QUERY_RESULT_WITH_AVAILABILITY_BIT);
        if (e < 0) p.result = e;
        if (e >= 0 && t[1]) {
            if (!p.done++) p.first = t[0];
            p.last = t[0];
        } else if (p.next == ~0u) p.next = i;
    }
    return p;
}

void report(Run& r, uint64_t at, VkResult card) {
    const Progress p = progress(r);
    const double s = (GetTickCount() - r.handed) / 1000.0;
    const unsigned long long n = r.job;
    char where[160];
    if (!g_times) snprintf(where, sizeof where, "no times from the card");
    else if (p.next == ~0u) snprintf(where, sizeof where, "all %u steps are done", r.count);
    else snprintf(where, sizeof where, "%u of %u steps are done, not yet: %u %s", p.done, r.count, p.next, r.names[p.next]);
    if (card || p.result) return say("job %llu: THE CARD IS LOST (%d, %d), %.1f s after it was handed over; %s", n, card, p.result, s, where);
    say("job %llu isn't done after %.1f s: order at %llu (%s); %s", n, s, static_cast<unsigned long long>(at),
        at < helper::given(n) ? "the game's pictures haven't come" : at < helper::worked(n) ? "the pictures are there" : "done", where);
}

DWORD WINAPI watch(void*) {
    uint64_t last = 0;
    uint32_t lastDone = 0;
    DWORD when = 0;
    for (int lines = 0; lines < 60;) {
        Sleep(100);
        AcquireSRWLockExclusive(&g_lock);
        uint64_t at = 0;
        const VkResult card = g_d->vkGetSemaphoreCounterValue(g_d->device, g_order, &at);
        Run* oldest = nullptr;
        for (Run& r : g_runs)
            if (r.job && r.handed && (card || at < helper::worked(r.job)) && (!oldest || r.job < oldest->job)) oldest = &r;
        if (oldest && (card || GetTickCount() - oldest->handed > kSlow)) {
            const uint32_t done = progress(*oldest).done;
            if (card || oldest->job != last || done != lastDone || GetTickCount() - when > 900) {
                report(*oldest, at, card);
                oldest->told++;
                lines++;
                last = oldest->job;
                lastDone = done;
                when = GetTickCount();
            }
        } else if (card) {
            say("THE CARD IS LOST (%d), with no job on its way", card);
            lines = 60;
        }
        ReleaseSRWLockExclusive(&g_lock);
        if (card) break; // nothing more to learn
    }
    return 0;
}

std::string joined(const std::vector<std::string>& all) {
    std::string s;
    for (const std::string& i : all) s += (s.empty() ? "" : ", ") + i;
    return s.empty() ? "none" : s;
}

} // namespace

void system(const helper::Shared& s, PFN_vkGetInstanceProcAddr get) {
    OSVERSIONINFOW v = {sizeof v};
    using Get = LONG(WINAPI*)(OSVERSIONINFOW*);
    if (const auto f = reinterpret_cast<Get>(reinterpret_cast<void*>(GetProcAddress(GetModuleHandleW(L"ntdll.dll"), "RtlGetVersion")))) f(&v);
    char build[16] = "?", layer[160] = ""; // the registry tells the truth under a compatibility setting too
    DWORD size = sizeof build;
    RegGetValueA(HKEY_LOCAL_MACHINE, "SOFTWARE\\Microsoft\\Windows NT\\CurrentVersion", "CurrentBuildNumber", RRF_RT_REG_SZ, nullptr, build, &size);
    GetEnvironmentVariableA("__COMPAT_LAYER", layer, sizeof layer);
    say("Windows says %lu.%lu build %lu and is build %s; compatibility settings: %s", v.dwMajorVersion, v.dwMinorVersion, v.dwBuildNumber, build, *layer ? layer : "none");
    constexpr const char* kNames[] = {"copy", "FSR", "DLSS", "none"};
    say("wanted: antialiasing %s, frame generation %s; now is %lu in the game's log", kNames[unsigned(s.vendor) & 3], kNames[unsigned(s.generator) & 3], GetTickCount());
    const auto layers = reinterpret_cast<PFN_vkEnumerateInstanceLayerProperties>(get(nullptr, "vkEnumerateInstanceLayerProperties"));
    uint32_t n = 0;
    if (!layers || layers(&n, nullptr)) return;
    std::vector<VkLayerProperties> all(n);
    layers(&n, all.data());
    std::vector<std::string> names;
    for (uint32_t i = 0; i < n && i < all.size(); i++) names.push_back(all[i].layerName);
    say("Vulkan layers installed: %s", joined(names).c_str());
}

void others(const wchar_t* folder) {
    HMODULE m[512];
    DWORD size = 0;
    wchar_t windows[MAX_PATH] = L"";
    GetSystemDirectoryW(windows, MAX_PATH);
    if (!K32EnumProcessModules(GetCurrentProcess(), m, sizeof m, &size)) return;
    std::vector<std::string> names;
    for (DWORD i = 0; i < size / sizeof *m && i < 512; i++) {
        wchar_t path[MAX_PATH] = L"";
        GetModuleFileNameW(m[i], path, MAX_PATH);
        const wchar_t* const name = wcsrchr(path, L'\\');
        if (!name || !_wcsnicmp(path, windows, wcslen(windows)) || !_wcsnicmp(path, folder, wcslen(folder))) continue;
        char text[96] = ""; // no folder: it can name the player
        WideCharToMultiByte(CP_UTF8, 0, name + 1, -1, text, sizeof text - 1, nullptr, nullptr);
        names.push_back(text);
    }
    say("others' files in here: %s", joined(names).c_str());
}

void missing(vk::Device&, const VkExtensionProperties* there, uint32_t count) {
    std::vector<std::string> has, hasnt;
    for (const char* e : {"VK_KHR_compute_shader_derivatives", "VK_KHR_cooperative_matrix", "VK_EXT_shader_float8", "VK_AMD_device_coherent_memory", "VK_EXT_pipeline_robustness"})
        (std::any_of(there, there + count, [&](const auto& p) { return !strcmp(p.extensionName, e); }) ? has : hasnt).push_back(e);
    say("Vulkan extensions not switched on: %s; not in the driver: %s", joined(has).c_str(), joined(hasnt).c_str());
}

void start(vk::Device& d, VkSemaphore order) {
    g_d = &d;
    g_order = order;
    VkPhysicalDeviceVulkan12Features f2 = {VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_2_FEATURES};
    VkPhysicalDeviceFeatures2 f = {VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FEATURES_2, &f2};
    if (const auto features = reinterpret_cast<PFN_vkGetPhysicalDeviceFeatures2>(d.get(d.instance, "vkGetPhysicalDeviceFeatures2"))) features(d.physical, &f);
    g_reset = reinterpret_cast<PFN_vkResetQueryPool>(d.vkGetDeviceProcAddr(d.device, "vkResetQueryPool"));
    const VkQueryPoolCreateInfo q = {VK_STRUCTURE_TYPE_QUERY_POOL_CREATE_INFO, nullptr, 0, VK_QUERY_TYPE_TIMESTAMP, kJobs * kSteps, 0};
    if (!f2.hostQueryReset || !g_reset || d.vkCreateQueryPool(d.device, &q, nullptr, &g_times)) {
        g_times = VK_NULL_HANDLE;
        say("the steps of a job can't be followed on this card");
    } else g_reset(d.device, g_times, 0, kJobs * kSteps);
    VkPhysicalDeviceProperties2 p = {VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_PROPERTIES_2};
    d.vkGetPhysicalDeviceProperties2(d.physical, &p);
    g_tick = p.properties.limits.timestampPeriod / 1e6f;
    if (const HANDLE t = CreateThread(nullptr, 64 << 10, watch, nullptr, STACK_SIZE_PARAM_IS_A_RESERVATION, nullptr)) CloseHandle(t);
}

PFN_vkGetDeviceProcAddr calls(vk::Device& d) {
    g_d = &d;
    return get;
}

void made(const char* what) {
    std::vector<std::string> needs, types;
    for (const uint32_t a : g_abilities) {
        const char* const name = abilityName(a);
        const std::string s = name ? name : std::to_string(a);
        if (!s.empty() && std::find(needs.begin(), needs.end(), s) == needs.end()) needs.push_back(s);
    }
    for (int i = 0; i < 32; i++)
        if (g_did.types >> i & 1) types.push_back(std::to_string(i));
    say("%s: %u shaders, %zu pipelines in %.0f ms; %u pieces of memory, %.0f MB, of type %s; %u failures", what, g_did.shaders, g_pipelines.size(), g_did.ms,
        g_did.allocations, double(g_did.bytes) / (1 << 20), joined(types).c_str(), g_did.failures);
    say("%s: its shaders need: %s", what, joined(needs).c_str());
}

void begin(uint64_t job, VkCommandBuffer c) {
    AcquireSRWLockExclusive(&g_lock);
    Run& r = g_runs[job % kJobs];
    if (r.job && (r.job <= 3 || r.told)) {
        const Progress p = progress(r);
        say("job %llu is done: %u of %u steps, %.2f ms on the card", static_cast<unsigned long long>(r.job), p.done, r.count, double(p.last - p.first) * double(g_tick));
        if (r.job == 1) {
            std::vector<std::string> names;
            for (uint32_t i = 0; i < r.count; i++) names.push_back(r.names[i]);
            say("its steps: %s", joined(names).c_str());
        }
    }
    r.job = job;
    r.commands = c;
    r.count = 0;
    r.handed = 0;
    r.told = 0;
    if (g_times) g_reset(g_d->device, g_times, base(r), kSteps);
    ReleaseSRWLockExclusive(&g_lock);
    g_run = &r;
    *g_label = 0;
}

void step(VkCommandBuffer c, const char* name) {
    if (!g_run || g_run->commands != c || !g_times || g_run->count >= kSteps) return;
    snprintf(g_run->names[g_run->count], sizeof g_run->names[0], "%s", name);
    g_d->vkCmdWriteTimestamp(c, g_run->count ? VK_PIPELINE_STAGE_BOTTOM_OF_PIPE_BIT : VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT, g_times, base(*g_run) + g_run->count);
    g_run->count++;
}

void handed(uint64_t job) {
    AcquireSRWLockExclusive(&g_lock);
    Run& r = g_runs[job % kJobs];
    if (r.job == job) r.handed = std::max<DWORD>(GetTickCount(), 1);
    ReleaseSRWLockExclusive(&g_lock);
    g_run = nullptr;
}

} // namespace trace
