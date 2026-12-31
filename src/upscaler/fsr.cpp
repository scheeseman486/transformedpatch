// AMD FSR, from AMD's own signed libraries (FidelityFX SDK): antialiasing, upscaling and frame generation, on any card.
#include "trace.h"
#include "vendor.h"

#include <stdio.h>
#include <string.h>

#include <type_traits>

#include <framegeneration/include/ffx_framegeneration.h>
#include <upscalers/include/ffx_upscale.h>
#include <api/include/vk/ffx_api_vk.h>

namespace {

void message(uint32_t type, const wchar_t* text) { say("fsr %s: %ls", type == FFX_API_MESSAGE_TYPE_ERROR ? "error" : "warning", text); }

FfxApiResource resource(const vk::Image* i, uint32_t state) {
    if (!i || !i->image) return {};
    return ffxApiGetResourceVK(reinterpret_cast<void*>(i->image), ffxApiGetImageResourceDescriptionVK(i->image, i->info, 0), state);
}

// AMD's cards have memory of kinds that are never cached, last in their list, and AMD's library can end up in it. It's slow,
// and only allowed with an extension that is off here. So the library is told that nothing fits in there.
PFN_vkGetDeviceProcAddr g_get;
uint32_t g_uncached; // a bit for each kind
uint32_t cached(uint32_t types) { return types & ~g_uncached ? types & ~g_uncached : types; }

#define SIMPLE(name, Of)                                                                \
    PFN_vk##name o_##name;                                                              \
    void VKAPI_PTR name(VkDevice d, Of what, VkMemoryRequirements* r) {                 \
        o_##name(d, what, r);                                                           \
        r->memoryTypeBits = cached(r->memoryTypeBits);                                  \
    }
#define LONGER(name, Of)                                                                \
    PFN_vk##name o_##name;                                                              \
    void VKAPI_PTR name(VkDevice d, const Of* what, VkMemoryRequirements2* r) {         \
        o_##name(d, what, r);                                                           \
        r->memoryRequirements.memoryTypeBits = cached(r->memoryRequirements.memoryTypeBits); \
    }
SIMPLE(GetBufferMemoryRequirements, VkBuffer)
SIMPLE(GetImageMemoryRequirements, VkImage)
LONGER(GetBufferMemoryRequirements2, VkBufferMemoryRequirementsInfo2)
LONGER(GetImageMemoryRequirements2, VkImageMemoryRequirementsInfo2)
LONGER(GetDeviceBufferMemoryRequirements, VkDeviceBufferMemoryRequirements)
LONGER(GetDeviceImageMemoryRequirements, VkDeviceImageMemoryRequirements)
#undef SIMPLE
#undef LONGER

PFN_vkVoidFunction VKAPI_PTR withoutUncached(VkDevice d, const char* name) {
    const PFN_vkVoidFunction f = g_get(d, name);
#define OURS(n) \
    if (f && (!strcmp(name, "vk" #n) || !strcmp(name, "vk" #n "KHR"))) return o_##n = reinterpret_cast<PFN_vk##n>(f), reinterpret_cast<PFN_vkVoidFunction>(n);
    OURS(GetBufferMemoryRequirements) OURS(GetImageMemoryRequirements) OURS(GetBufferMemoryRequirements2) OURS(GetImageMemoryRequirements2)
    OURS(GetDeviceBufferMemoryRequirements) OURS(GetDeviceImageMemoryRequirements)
#undef OURS
    return f;
}

struct Fsr final : Vendor {
    vk::Device* d = nullptr;
    helper::Shared* s = nullptr;
    PfnFfxCreateContext create = nullptr;
    PfnFfxDestroyContext destroy = nullptr;
    PfnFfxConfigure configure = nullptr;
    PfnFfxQuery query = nullptr;
    PfnFfxDispatch dispatch = nullptr;
    VkDeviceContext device = {};

    // Of what the library offers this card, the newest of the wanted FSR (link.h), or the newest below it. The library's
    // own choice would be the newest of all: FSR 4 on a Radeon, which hung an RX 6850M XT and costs much more there.
    ffxOverrideVersion useUpscaling = {{FFX_API_DESC_TYPE_OVERRIDE_VERSION, nullptr}, 0}, useBetween = useUpscaling;

    struct Context {
        ffxContext context;
        uint32_t w, h, toW, toH;
        bool exposure;
    } views[helper::kViews] = {}, between = {};

    bool start(vk::Device& dev, helper::Shared& shared) override {
        d = &dev;
        s = &shared;
        wchar_t path[MAX_PATH];
        if (swprintf(path, MAX_PATH, L"%ls\\amd_fidelityfx_loader_vk.dll", s->folder) < 0) return false;
        const HMODULE m = LoadLibraryExW(path, nullptr, LOAD_WITH_ALTERED_SEARCH_PATH);
        if (!m) return snprintf(s->message, sizeof s->message, "amd_fidelityfx_loader_vk.dll doesn't load (%lu)", GetLastError()), false;
        const auto get = [&](auto& f, const char* name) { return (f = reinterpret_cast<std::remove_reference_t<decltype(f)>>(reinterpret_cast<void*>(GetProcAddress(m, name)))) != nullptr; };
        if (!get(create, "ffxCreateContext") || !get(destroy, "ffxDestroyContext") || !get(configure, "ffxConfigure") || !get(query, "ffxQuery") || !get(dispatch, "ffxDispatch"))
            return snprintf(s->message, sizeof s->message, "amd_fidelityfx_loader_vk.dll isn't what it should be"), false;
        g_get = trace::calls(*d);
        VkPhysicalDeviceMemoryProperties memory;
        d->vkGetPhysicalDeviceMemoryProperties(d->physical, &memory);
        for (uint32_t i = 0; i < memory.memoryTypeCount; i++)
            if (memory.memoryTypes[i].propertyFlags & VK_MEMORY_PROPERTY_DEVICE_COHERENT_BIT_AMD) g_uncached |= 1u << i;
        if (g_uncached) say("fsr: kept out of the uncached memory (kinds %#x)", g_uncached);
        device = {d->device, d->physical, g_uncached ? withoutUncached : g_get};
        const uint32_t up = versions("upscaling", FFX_API_CREATE_CONTEXT_DESC_TYPE_UPSCALE, useUpscaling), fg = versions("frame generation", FFX_API_CREATE_CONTEXT_DESC_TYPE_FRAMEGENERATION, useBetween);
        s->upscales = up != 0;
        s->generates = fg != 0;
        if (!up && !fg) return snprintf(s->message, sizeof s->message, "FSR has nothing for this graphics card"), false;
        return true;
    }

    uint32_t versions(const char* what, uint64_t type, ffxOverrideVersion& use) {
        uint64_t n = 0, ids[16] = {};
        const char* names[16] = {};
        ffxQueryDescGetVersions q = {{FFX_API_QUERY_DESC_TYPE_GET_VERSIONS, nullptr}, type, &device, &n, nullptr, nullptr};
        const uint32_t r = query(nullptr, &q.header);
        if (n > 16) n = 16;
        q.versionIds = ids;
        q.versionNames = names;
        const uint32_t r2 = n ? query(nullptr, &q.header) : 0;
        say("fsr %s: %u versions (%u, %u)", what, unsigned(n), r, r2);
        // "4.1.2" as a number to compare, 0 if it doesn't start with one
        const auto number = [](const char* s) {
            unsigned a = 0, b = 0, c = 0;
            return s && sscanf(s, "%u.%u.%u", &a, &b, &c) >= 1 ? a << 20 | (b & 0x3ff) << 10 | (c & 0x3ff) : 0u;
        };
        uint32_t best = 0, newest = 0;
        const char* chosen = nullptr;
        for (uint64_t i = 0; i < n; i++) {
            say("  %s", names[i] ? names[i] : "?");
            const uint32_t v = number(names[i]);
            if (v > newest) newest = v;
            if (v >> 20 <= s->fsr && v > best) best = v, use.versionId = ids[i], chosen = names[i];
        }
        if (type == FFX_API_CREATE_CONTEXT_DESC_TYPE_UPSCALE) s->newest = newest >> 20;
        if (n) say("fsr %s: FSR %u is wanted, taking %s", what, s->fsr, chosen ? chosen : "the library's own choice");
        return uint32_t(n);
    }

    void name(ffxContext* c, const char* what) {
        ffxQueryGetProviderVersion q = {{FFX_API_QUERY_DESC_TYPE_GET_PROVIDER_VERSION, nullptr}, 0, nullptr};
        const uint32_t r = query(c, &q.header);
        say("fsr %s runs as %s (%u)", what, q.versionName ? q.versionName : "?", r);
        if (!strcmp(what, "upscaling") || s->vendor == helper::Vendor::None) snprintf(s->name, sizeof s->name, "FSR %s", q.versionName ? q.versionName : "?");
    }

    bool ready(Context& c, const helper::Job& j, bool exposure) {
        if (c.context && c.w == j.w && c.h == j.h && c.toW == j.toW && c.toH == j.toH && c.exposure == exposure) return true;
        if (c.context) {
            d->vkDeviceWaitIdle(d->device);
            destroy(&c.context, nullptr);
        }
        c = {nullptr, j.w, j.h, j.toW, j.toH, exposure};
        ffxCreateBackendVKDesc backend = {{FFX_API_CREATE_CONTEXT_DESC_TYPE_BACKEND_VK, useUpscaling.versionId ? &useUpscaling.header : nullptr}, device};
        ffxCreateContextDescUpscaleVersion version = {{FFX_API_CREATE_CONTEXT_DESC_TYPE_UPSCALE_VERSION, &backend.header}, FFX_UPSCALER_VERSION};
        ffxCreateContextDescUpscale u = {};
        u.header = {FFX_API_CREATE_CONTEXT_DESC_TYPE_UPSCALE, &version.header};
        u.flags = FFX_UPSCALE_ENABLE_HIGH_DYNAMIC_RANGE | (exposure ? 0 : FFX_UPSCALE_ENABLE_AUTO_EXPOSURE) | (j.debug ? FFX_UPSCALE_ENABLE_DEBUG_CHECKING | FFX_UPSCALE_ENABLE_DEBUG_VISUALIZATION : 0);
        u.maxRenderSize = {j.w, j.h};
        u.maxUpscaleSize = {j.toW, j.toH};
        u.fpMessage = message;
        const uint32_t r = create(&c.context, &u.header, nullptr);
        say("fsr upscaling %ux%u to %ux%u: %u", j.w, j.h, j.toW, j.toH, r);
        trace::made("fsr upscaling");
        if (r) c = {};
        else name(&c.context, "upscaling");
#ifdef TP_TUNE // tests only: FSR_KEYS="0=0.0 2=1.5"
        if (const char* k = getenv("FSR_KEYS")) {
            int key, n = 0;
            float v;
            for (; !r && sscanf(k, "%d=%f%n", &key, &v, &n) == 2; k += n) {
                ffxConfigureDescUpscaleKeyValue o = {};
                o.header.type = FFX_API_CONFIGURE_DESC_TYPE_UPSCALE_KEYVALUE;
                o.key = uint64_t(key);
                o.ptr = &v;
                say("fsr key %d = %g: %u", key, v, configure(&c.context, &o.header));
            }
        }
#endif
        return !r;
    }

    static bool fits(const Context& c, const helper::Job& j) { return c.context && c.w == j.w && c.h == j.h && c.toW == j.toW && c.toH == j.toH; }

    bool makeBetween(const helper::Job& j, const Pictures& p) {
        Context& c = between;
        if (c.context) {
            d->vkDeviceWaitIdle(d->device);
            destroy(&c.context, nullptr);
        }
        c = {nullptr, j.w, j.h, j.toW, j.toH, false};
        ffxCreateBackendVKDesc backend = {{FFX_API_CREATE_CONTEXT_DESC_TYPE_BACKEND_VK, useBetween.versionId ? &useBetween.header : nullptr}, device};
        ffxCreateContextDescFrameGenerationVersion version = {{FFX_API_CREATE_CONTEXT_DESC_TYPE_FRAMEGENERATION_VERSION, &backend.header}, FFX_FRAMEGENERATION_VERSION};
        ffxCreateContextDescFrameGeneration g = {};
        g.header = {FFX_API_CREATE_CONTEXT_DESC_TYPE_FRAMEGENERATION, &version.header};
        g.flags = s->hdr ? FFX_FRAMEGENERATION_ENABLE_HIGH_DYNAMIC_RANGE : 0;
        g.displaySize = {j.toW, j.toH};
        g.maxRenderSize = {j.w, j.h};
        g.backBufferFormat = ffxApiGetSurfaceFormatVK(p.screen->info.format);
        const uint32_t r = create(&c.context, &g.header, nullptr);
        say("fsr frame generation %ux%u to %ux%u: %u", j.w, j.h, j.toW, j.toH, r);
        if (r) return c = {}, false;
        name(&c.context, "frame generation");
        return true;
    }

    void prepare(VkCommandBuffer, const helper::Job& j, const Pictures& p, bool upscales, bool generates) override {
        if (upscales) ready(views[0], j, p.exposure != nullptr);
        if (generates && p.screen) makeBetween(j, p);
    }

    bool upscale(VkCommandBuffer cb, const helper::Job& j, const Pictures& p) override {
        if (j.view < 0 || j.view >= helper::kViews) return false;
        Context& c = views[j.view];
        const bool fresh = !c.context;
        if (!ready(c, j, p.exposure != nullptr)) return false;
        ffxDispatchDescUpscale u = {};
        u.header.type = FFX_API_DISPATCH_DESC_TYPE_UPSCALE;
        u.commandList = cb;
        u.color = resource(p.colour, FFX_API_RESOURCE_STATE_COMPUTE_READ);
        u.depth = resource(p.was ? p.was : p.depth, FFX_API_RESOURCE_STATE_COMPUTE_READ); // see was.hlsl
        u.motionVectors = resource(p.motion, FFX_API_RESOURCE_STATE_COMPUTE_READ);
        u.exposure = resource(p.exposure, FFX_API_RESOURCE_STATE_COMPUTE_READ);
        u.output = resource(p.result, FFX_API_RESOURCE_STATE_UNORDERED_ACCESS);
        u.jitterOffset = {j.jitterX, j.jitterY};
        u.motionVectorScale = {1, 1};
        u.renderSize = {j.w, j.h};
        u.upscaleSize = {j.toW, j.toH};
        u.frameTimeDelta = j.ms;
        u.preExposure = 1;
        u.reset = j.reset || fresh;
        u.cameraNear = j.nearest;
        u.cameraFar = j.farthest;
        u.cameraFovAngleVertical = j.fov;
        u.viewSpaceToMetersFactor = 1;
        u.flags = j.debug ? FFX_UPSCALE_FLAG_DRAW_DEBUG_VIEW : 0;
        const uint32_t r = dispatch(&c.context, &u.header);
        if (r) say("fsr: dispatch %u", r);
        return !r;
    }

    bool generate(VkCommandBuffer cb, const helper::Job& j, const Pictures& p) override {
        Context& c = between;
        const bool fresh = !fits(c, j);
        if (fresh && !makeBetween(j, p)) return false;
        const FfxApiRect2D all = {0, 0, int32_t(j.toW), int32_t(j.toH)};
        ffxConfigureDescFrameGeneration f = {};
        f.header.type = FFX_API_CONFIGURE_DESC_TYPE_FRAMEGENERATION;
        f.frameGenerationEnabled = true;
        f.flags = FFX_FRAMEGENERATION_FLAG_NO_SWAPCHAIN_CONTEXT_NOTIFY | (j.debug ? FFX_FRAMEGENERATION_FLAG_DRAW_DEBUG_VIEW | FFX_FRAMEGENERATION_FLAG_DRAW_DEBUG_RESET_INDICATORS : 0); // showing the pictures is the game's work
        f.generationRect = all;
        f.frameID = j.frame;
        const uint32_t r1 = configure(&c.context, &f.header);
        ffxDispatchDescFrameGenerationPrepareV2 q = {};
        q.header.type = FFX_API_DISPATCH_DESC_TYPE_FRAMEGENERATION_PREPARE_V2;
        q.frameID = j.frame;
        q.flags = f.flags;
        q.commandList = cb;
        q.renderSize = {j.w, j.h};
        q.jitterOffset = {j.jitterX, j.jitterY};
        q.motionVectorScale = {1, 1};
        q.frameTimeDelta = j.ms;
        q.reset = j.reset || fresh;
        q.cameraNear = j.nearest;
        q.cameraFar = j.farthest;
        q.cameraFovAngleVertical = j.fov;
        q.viewSpaceToMetersFactor = 1;
        q.depth = resource(p.was ? p.was : p.depth, // see was.hlsl
                           FFX_API_RESOURCE_STATE_COMPUTE_READ);
        q.motionVectors = resource(p.motion, FFX_API_RESOURCE_STATE_COMPUTE_READ);
        memcpy(q.cameraPosition, j.at, sizeof j.at);
        memcpy(q.cameraUp, j.up, sizeof j.up);
        memcpy(q.cameraRight, j.right, sizeof j.right);
        memcpy(q.cameraForward, j.ahead, sizeof j.ahead);
        const uint32_t r2 = dispatch(&c.context, &q.header);
        ffxDispatchDescFrameGeneration g = {};
        g.header.type = FFX_API_DISPATCH_DESC_TYPE_FRAMEGENERATION;
        g.commandList = cb;
        g.presentColor = resource(p.screen, FFX_API_RESOURCE_STATE_COMPUTE_READ);
        g.outputs[0] = resource(p.between, FFX_API_RESOURCE_STATE_UNORDERED_ACCESS);
        g.numGeneratedFrames = 1;
        g.reset = q.reset;
        g.backbufferTransferFunction = s->hdr ? FFX_API_BACKBUFFER_TRANSFER_FUNCTION_PQ : FFX_API_BACKBUFFER_TRANSFER_FUNCTION_SRGB;
        g.minMaxLuminance[1] = s->nits;
        g.generationRect = all;
        g.frameID = j.frame;
        const uint32_t r3 = dispatch(&c.context, &g.header);
        if (r1 || r2 || r3) say("fsr frame generation: %u %u %u", r1, r2, r3);
        return !r1 && !r2 && !r3;
    }

    void stop() override {
        for (Context& c : views)
            if (c.context) destroy(&c.context, nullptr);
        if (between.context) destroy(&between.context, nullptr);
    }
};

} // namespace

Vendor* makeFsr() { return new Fsr; }
