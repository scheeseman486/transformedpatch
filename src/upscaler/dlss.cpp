// Nvidia DLSS, from Nvidia's own library: antialiasing and upscaling on RTX cards, frame generation on RTX 40 and later.
// The library is linked as Nvidia ships it; msvc.cpp has the little of Microsoft's C++ runtime that it expects.
#include "vendor.h"

#include <math.h>
#include <stdio.h>
#include <string.h>

#include <string>
#include <vector>

#include <nvsdk_ngx_helpers_dlssg_vk.h>
#include <nvsdk_ngx_helpers_vk.h>

namespace {

constexpr char kProject[] = "5f0e6c1a-7d3b-4e52-9b1e-2c8a64d0f9b7"; // names this program to the driver
constexpr float kNoHistory = 30000; // what the fix writes where there is nothing to follow

void NVSDK_CONV note(const char* text, NVSDK_NGX_Logging_Level, NVSDK_NGX_Feature) {
    say("ngx: %.*s", int(strcspn(text, "\r\n")), text);
}

NVSDK_NGX_Resource_VK resource(const vk::Image* i, bool write = false) {
    return NVSDK_NGX_Create_ImageView_Resource_VK(i->view, i->image, {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1}, i->info.format, i->info.extent.width, i->info.extent.height, write);
}

// Matrices for points written as rows, as in Direct3D.
struct Matrix {
    float m[4][4];
};

Matrix operator*(const Matrix& a, const Matrix& b) {
    Matrix r = {};
    for (int y = 0; y < 4; y++)
        for (int x = 0; x < 4; x++)
            for (int i = 0; i < 4; i++) r.m[y][x] += a.m[y][i] * b.m[i][x];
    return r;
}

struct Camera {
    Matrix toClip, fromClip;
    float axes[3][3], at[3]; // right, up, ahead
};

Camera camera(const helper::Job& j) {
    const float y = 1 / tanf(j.fov / 2), x = y / j.aspect, n = j.nearest, q = j.farthest / (j.farthest - n);
    Camera c = {{{{x, 0, 0, 0}, {0, y, 0, 0}, {0, 0, q, 1}, {0, 0, -n * q, 0}}}, {{{1 / x, 0, 0, 0}, {0, 1 / y, 0, 0}, {0, 0, 0, -1 / (n * q)}, {0, 0, 1, 1 / n}}}, {}, {}};
    memcpy(c.axes[0], j.right, sizeof j.right);
    memcpy(c.axes[1], j.up, sizeof j.up);
    memcpy(c.axes[2], j.ahead, sizeof j.ahead);
    memcpy(c.at, j.at, sizeof j.at);
    return c;
}

Matrix between(const Camera& a, const Camera& b) { // from what a sees to what b sees
    Matrix r = {};
    r.m[3][3] = 1;
    for (int x = 0; x < 3; x++)
        for (int i = 0; i < 3; i++) {
            for (int y = 0; y < 3; y++) r.m[y][x] += a.axes[y][i] * b.axes[x][i];
            r.m[3][x] += (a.at[i] - b.at[i]) * b.axes[x][i];
        }
    return a.fromClip * r * b.toClip;
}

struct Dlss final : Vendor {
    vk::Device* d = nullptr;
    helper::Shared* s = nullptr;
    NVSDK_NGX_Parameter *up = nullptr, *fg = nullptr;
    const wchar_t* folder = nullptr;
    std::vector<std::string> needed;
    std::vector<const char*> names;

    struct Feature {
        NVSDK_NGX_Handle* handle;
        uint32_t w, h, toW, toH;
        bool exposure;
    } views[helper::kViews] = {}, made = {};
    Camera last = {};

    NVSDK_NGX_FeatureCommonInfo common() {
        NVSDK_NGX_FeatureCommonInfo i = {};
        i.PathListInfo.Path = &folder;
        i.PathListInfo.Length = 1;
        i.LoggingInfo = {note, NVSDK_NGX_LOGGING_LEVEL_ON, true};
        return i;
    }

    static bool failed(const char* what, NVSDK_NGX_Result r) {
        if (NVSDK_NGX_SUCCEED(r)) return false;
        say("dlss: %s: %08x", what, unsigned(r));
        return true;
    }

    uint32_t extensions(const helper::Shared& shared, VkInstance instance, VkPhysicalDevice physical, const char* const** out) override {
        folder = shared.folder;
        needed.clear();
        names.clear();
        for (const NVSDK_NGX_Feature f : {NVSDK_NGX_Feature_SuperSampling, NVSDK_NGX_Feature_FrameGeneration}) {
            const NVSDK_NGX_FeatureCommonInfo info = common();
            NVSDK_NGX_FeatureDiscoveryInfo q = {};
            q.SDKVersion = NVSDK_NGX_Version_API;
            q.FeatureID = f;
            q.Identifier.IdentifierType = NVSDK_NGX_Application_Identifier_Type_Project_Id;
            q.Identifier.v.ProjectDesc = {kProject, NVSDK_NGX_ENGINE_TYPE_CUSTOM, "1"};
            q.ApplicationDataPath = folder;
            q.FeatureInfo = &info;
            uint32_t n = 0;
            VkExtensionProperties* e = nullptr;
            const NVSDK_NGX_Result r = physical ? NVSDK_NGX_VULKAN_GetFeatureDeviceExtensionRequirements(instance, physical, &q, &n, &e) : NVSDK_NGX_VULKAN_GetFeatureInstanceExtensionRequirements(&q, &n, &e);
            if (failed("extensions", r)) continue;
            for (uint32_t i = 0; i < n; i++) needed.push_back(e[i].extensionName);
        }
        for (const std::string& n : needed) names.push_back(n.c_str());
        *out = names.data();
        return uint32_t(names.size());
    }

    bool start(vk::Device& dev, helper::Shared& shared) override {
        d = &dev;
        s = &shared;
        folder = shared.folder;
        const NVSDK_NGX_FeatureCommonInfo info = common();
        NVSDK_NGX_Result r = NVSDK_NGX_VULKAN_Init_with_ProjectID(kProject, NVSDK_NGX_ENGINE_TYPE_CUSTOM, "1", folder, d->instance, d->physical, d->device, d->get, d->vkGetDeviceProcAddr, &info, NVSDK_NGX_Version_API);
        if (failed("start", r)) return snprintf(s->message, sizeof s->message, "DLSS doesn't start on this graphics card (%08x)", unsigned(r)), false;
        NVSDK_NGX_Parameter* can = nullptr;
        r = NVSDK_NGX_VULKAN_GetCapabilityParameters(&can);
        if (failed("capabilities", r)) return snprintf(s->message, sizeof s->message, "The graphics driver is too old for DLSS"), false;
        const auto get = [&](const char* n) {
            int v = 0;
            return NVSDK_NGX_SUCCEED(NVSDK_NGX_Parameter_GetI(can, n, &v)) ? v : 0;
        };
        s->upscales = get(NVSDK_NGX_Parameter_SuperSampling_Available) != 0;
        s->generates = get(NVSDK_NGX_Parameter_FrameGeneration_Available) != 0;
        say("dlss upscaling %u (%08x, driver too old: %d), frame generation %u (%08x, driver too old: %d)", s->upscales, unsigned(get(NVSDK_NGX_Parameter_SuperSampling_FeatureInitResult)), get(NVSDK_NGX_Parameter_SuperSampling_NeedsUpdatedDriver),
            s->generates, unsigned(get(NVSDK_NGX_Parameter_FrameGeneration_FeatureInitResult)), get(NVSDK_NGX_Parameter_FrameGeneration_NeedsUpdatedDriver));
        const bool old = get(NVSDK_NGX_Parameter_SuperSampling_NeedsUpdatedDriver) != 0;
        NVSDK_NGX_VULKAN_DestroyParameters(can);
        if (!s->upscales && !s->generates) return snprintf(s->message, sizeof s->message, old ? "The graphics driver is too old for DLSS" : "This graphics card can't run DLSS"), false;
        if (failed("parameters", NVSDK_NGX_VULKAN_AllocateParameters(&up)) || failed("parameters", NVSDK_NGX_VULKAN_AllocateParameters(&fg))) return snprintf(s->message, sizeof s->message, "DLSS doesn't start"), false;
        snprintf(s->name, sizeof s->name, "DLSS");
        return true;
    }

    // True if what's there fits. If not, it's gone.
    bool fits(Feature& f, const helper::Job& j, bool exposure) {
        if (f.handle && f.w == j.w && f.h == j.h && f.toW == j.toW && f.toH == j.toH && f.exposure == exposure) return true;
        release(f);
        f = {nullptr, j.w, j.h, j.toW, j.toH, exposure};
        return false;
    }

    void release(Feature& f) {
        if (!f.handle) return;
        d->vkDeviceWaitIdle(d->device);
        NVSDK_NGX_VULKAN_ReleaseFeature(f.handle);
        f = {};
    }

    static NVSDK_NGX_PerfQuality_Value quality(const helper::Job& j) {
        const float r = float(j.toW) / float(j.w);
        return r < 1.01f ? NVSDK_NGX_PerfQuality_Value_DLAA : r < 1.6f ? NVSDK_NGX_PerfQuality_Value_MaxQuality : r < 1.85f ? NVSDK_NGX_PerfQuality_Value_Balanced : r < 2.5f ? NVSDK_NGX_PerfQuality_Value_MaxPerf : NVSDK_NGX_PerfQuality_Value_UltraPerformance;
    }

    bool makeUp(VkCommandBuffer cb, Feature& f, const helper::Job& j, bool exposure) {
        NVSDK_NGX_DLSS_Create_Params c = {};
        c.Feature = {j.w, j.h, j.toW, j.toH, quality(j)};
        c.InFeatureCreateFlags = NVSDK_NGX_DLSS_Feature_Flags_IsHDR | NVSDK_NGX_DLSS_Feature_Flags_MVLowRes | (exposure ? 0 : NVSDK_NGX_DLSS_Feature_Flags_AutoExposure);
        for (const char* mode : {NVSDK_NGX_Parameter_DLSS_Hint_Render_Preset_DLAA, NVSDK_NGX_Parameter_DLSS_Hint_Render_Preset_Quality, NVSDK_NGX_Parameter_DLSS_Hint_Render_Preset_Balanced, NVSDK_NGX_Parameter_DLSS_Hint_Render_Preset_Performance, NVSDK_NGX_Parameter_DLSS_Hint_Render_Preset_UltraPerformance})
            if (s->preset) NVSDK_NGX_Parameter_SetUI(up, mode, s->preset);
        const NVSDK_NGX_Result r = NGX_VULKAN_CREATE_DLSS_EXT1(d->device, cb, 1, 1, &f.handle, up, &c);
        say("dlss upscaling %ux%u to %ux%u, %s, preset %u: %08x", j.w, j.h, j.toW, j.toH, j.w == j.toW ? "DLAA" : "upscaled", s->preset, unsigned(r));
        if (NVSDK_NGX_FAILED(r)) return f = {}, false;
        return true;
    }

    bool makeBetween(VkCommandBuffer cb, const helper::Job& j, const Pictures& p) {
        NVSDK_NGX_DLSSG_Create_Params c = {};
        c.Width = j.toW;
        c.Height = j.toH;
        c.NativeBackbufferFormat = p.screen->info.format;
        c.RenderWidth = j.w;
        c.RenderHeight = j.h;
        const NVSDK_NGX_Result r = NGX_VK_CREATE_DLSSG(cb, 1, 1, &made.handle, fg, &c);
        say("dlss frame generation %ux%u to %ux%u: %08x", j.w, j.h, j.toW, j.toH, unsigned(r));
        if (NVSDK_NGX_FAILED(r)) return made = {}, false;
        return true;
    }

    void prepare(VkCommandBuffer cb, const helper::Job& j, const Pictures& p, bool upscales, bool generates) override {
        if (upscales && !fits(views[0], j, p.exposure != nullptr)) makeUp(cb, views[0], j, p.exposure != nullptr);
        if (generates && p.screen && !fits(made, j, false)) makeBetween(cb, j, p);
    }

    bool upscale(VkCommandBuffer cb, const helper::Job& j, const Pictures& p) override {
        if (j.view < 0 || j.view >= helper::kViews) return false;
        Feature& f = views[j.view];
        const bool fresh = !fits(f, j, p.exposure != nullptr);
        if (fresh && !makeUp(cb, f, j, p.exposure != nullptr)) return false;
        NVSDK_NGX_Resource_VK colour = resource(p.colour), depth = resource(p.depth), motion = resource(p.motion), result = resource(p.result, true), exposure = {};
        if (p.exposure) exposure = resource(p.exposure);
        NVSDK_NGX_VK_DLSS_Eval_Params e = {};
        e.Feature.pInColor = &colour;
        e.Feature.pInOutput = &result;
        e.pInDepth = &depth;
        e.pInMotionVectors = &motion;
        e.pInExposureTexture = p.exposure ? &exposure : nullptr;
        e.InJitterOffsetX = j.jitterX;
        e.InJitterOffsetY = j.jitterY;
        e.InRenderSubrectDimensions = {j.w, j.h};
        e.InReset = j.reset || fresh;
        e.InMVScaleX = e.InMVScaleY = 1;
        e.InPreExposure = e.InExposureScale = 1;
        e.InFrameTimeDeltaInMsec = j.ms;
        return !failed("upscaling", NGX_VULKAN_EVALUATE_DLSS_EXT(cb, f.handle, up, &e));
    }

    // Not tried on a card that has it (RTX 40 and later).
    bool generate(VkCommandBuffer cb, const helper::Job& j, const Pictures& p) override {
        if (!s->generates) return false;
        const bool fresh = !fits(made, j, false);
        if (fresh && !makeBetween(cb, j, p)) return false;
        NVSDK_NGX_Resource_VK screen = resource(p.screen), depth = resource(p.depth), motion = resource(p.motion), result = resource(p.between, true), bare = resource(p.bare ? p.bare : p.screen);
        NVSDK_NGX_VK_DLSSG_Eval_Params e = {};
        e.pBackbuffer = &screen;
        e.pDepth = &depth;
        e.pMVecs = &motion;
        e.pHudless = p.bare ? &bare : nullptr;
        e.pOutputInterpFrame = &result;
        const Camera now = camera(j);
        if (fresh || j.reset) last = now;
        NVSDK_NGX_DLSSG_Opt_Eval_Params o = {};
        const Matrix back = ::between(now, last), forth = ::between(last, now), same = {{{1, 0, 0, 0}, {0, 1, 0, 0}, {0, 0, 1, 0}, {0, 0, 0, 1}}};
        last = now;
        memcpy(o.cameraViewToClip, now.toClip.m, sizeof o.cameraViewToClip);
        memcpy(o.clipToCameraView, now.fromClip.m, sizeof o.clipToCameraView);
        memcpy(o.clipToLensClip, same.m, sizeof o.clipToLensClip);
        memcpy(o.clipToPrevClip, back.m, sizeof o.clipToPrevClip);
        memcpy(o.prevClipToClip, forth.m, sizeof o.prevClipToClip);
        o.jitterOffset[0] = j.jitterX;
        o.jitterOffset[1] = j.jitterY;
        o.mvecScale[0] = o.mvecScale[1] = 1;
        memcpy(o.cameraPos, j.at, sizeof j.at);
        memcpy(o.cameraUp, j.up, sizeof j.up);
        memcpy(o.cameraRight, j.right, sizeof j.right);
        memcpy(o.cameraFwd, j.ahead, sizeof j.ahead);
        o.cameraNear = j.nearest;
        o.cameraFar = j.farthest;
        o.cameraFOV = j.fov;
        o.cameraAspectRatio = j.aspect;
        o.colorBuffersHDR = s->hdr != 0;
        o.cameraMotionIncluded = true;
        o.reset = j.reset || fresh;
        o.motionVectorsInvalidValue = kNoHistory;
        return !failed("frame generation", NGX_VK_EVALUATE_DLSSG(cb, made.handle, fg, &e, &o));
    }

    void stop() override {
        for (Feature& f : views) release(f);
        release(made);
        if (up) NVSDK_NGX_VULKAN_DestroyParameters(up);
        if (fg) NVSDK_NGX_VULKAN_DestroyParameters(fg);
        up = fg = nullptr;
        if (d) NVSDK_NGX_VULKAN_Shutdown1(d->device);
    }
};

} // namespace

Vendor* makeDlss() { return new Dlss; }
