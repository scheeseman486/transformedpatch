// TransformedFix.asi: frame rate, supersampling, anisotropic filtering, shadow and DPI fixes
// for Sonic & All-Stars Racing Transformed (ASN_App_PcDx9_Final.exe, build of 15 Jan 2014).
//
// The exe is never modified on disk. Steam decrypts its code at launch, so code patches are applied
// when the game first looks for its settings file. Each one checks the original bytes first.
#include <windows.h>
#include <d3d9.h>
#include <math.h>
#include <stdarg.h>
#include <stdio.h>
#include <string.h>
#include <algorithm>
#include <initializer_list>
#include <string>
#include "block_online.h"
#include "core/patch_settings.h"
#include "data_folder.h"
#include "frame.h"
#include "hdr.h"
#include "intro.h"
#include "motion.h"
#include "motion_shaders.h"
#include "particles.h"
#include "temporal.h"
#include "display_page.h"
#include "online_play.h"
#include "overlay.h"
#include "pad_icons.h"
#include "controls.h"
#include "pads.h"
#include "scaled.h"
#include "shaders.h"
#include "trial_note.h"
#include "upscale.h"
#include "wheels.h"

namespace {

// ---------------------------------------------------------------- config and log

struct Config {
    bool sideBySide;
    int fps, aniso, shadowSize, shadowFar, dpi, highDetail, smoothShadows, smoothAo, ownContact, ownParticles, trackDecals, padIcons, wheelsInTurn;
    bool wheelBlur;
    float scale, detail;
    int trace, shotEvery, view, ownFrame;
    bool temporal;
    int between; // frame generation: 0 off, 1 FSR, 2 DLSS (3: a copy, for tests)
    int screenHz; // for tests, in place of the real one
    int upscaler; // 0: none, 1: FSR, 2: DLSS, 3: a copy, for tests
    int fsr; // which FSR: 3 or 4
    int motion; // 2: on and off in turn every 64 frames, to measure what it costs
    bool motionForUpscaler; // the vectors are on only because FSR or DLSS needs them
    bool hdr, hdrGameCurve;
    int hdrPeak; // 0: what the screen says
    hdr::Levels levels;
    int skipIntro; // as tl::PatchSettings has it
    bool online;
    int rateTest; // seconds between switching the online frame rate on and off, for tests
} cfg;
constexpr upscale::Method kMethods[] = {upscale::Method::None, upscale::Method::Fsr, upscale::Method::Dlss, upscale::Method::Copy}; // by Upscaler
constexpr const char* kMethodNames[] = {"none", "FSR", "DLSS", "the copying test"};
// The launcher's log repeats the last line that starts with "anti-aliasing: " (src/core/launch_check.h).

wchar_t g_ini[MAX_PATH * 2], g_dir[MAX_PATH];
std::wstring g_trial; // user_folder::Places::trial
FILE* g_log;
// Online play couldn't be blocked, so the game is left exactly as it is (see patchCode).
bool g_unpatched;
// How far the game has come, for the log.
enum class Reached { Start, Settings, Device } g_reached;

void logf(const char* f, ...) {
    if (!g_log) return;
    char line[2048]; // in one piece, as more than one thread writes
    const int n = snprintf(line, sizeof line, "[%8lu] ", GetTickCount());
    va_list a;
    va_start(a, f);
    vsnprintf(line + n, sizeof line - n, f, a);
    va_end(a);
    fprintf(g_log, "%s\n", line);
    fflush(g_log);
}

int iniInt(const wchar_t* s, const wchar_t* k, int d) { return GetPrivateProfileIntW(s, k, d, g_ini); }
float iniFloat(const wchar_t* s, const wchar_t* k, float d) {
    wchar_t b[64];
    GetPrivateProfileStringW(s, k, L"", b, 64, g_ini);
    wchar_t* e;
    float v = wcstof(b, &e);
    return e == b ? d : v;
}
int clampi(int v, int lo, int hi) { return v < lo ? lo : v > hi ? hi : v; }

// A setting that is a word. They are read as the launcher reads them (core/patch_settings).
std::string iniWord(const wchar_t* section, const wchar_t* key) {
    wchar_t b[16];
    GetPrivateProfileStringW(section, key, L"", b, 16, g_ini);
    std::string s;
    for (const wchar_t* c = b; *c; ++c) s += *c < 128 ? char(*c) : '?';
    return s;
}

// [Graphics] DlssPreset. K unless set: L is sharper on a road that rushes towards the camera, but costs about as much as
// supersampling.
int dlssPreset() {
    const std::string s = iniWord(L"Graphics", L"DlssPreset");
    const int preset = s.empty() ? tl::PatchSettings{}.dlssPreset : tl::dlssPresetFromName(s);
    if (preset >= 0) return preset;
    logf("DlssPreset=%s isn't J, K, L, M or Auto: using K", s.c_str());
    return tl::PatchSettings{}.dlssPreset;
}

int skipIntro() {
    const std::string s = iniWord(L"Startup", L"SkipIntro");
    const int skip = s.empty() ? tl::PatchSettings{}.skipIntro : tl::skipIntroFromName(s);
    if (skip >= 0) return skip;
    logf("SkipIntro=%s isn't Off, Allow or Auto: using Allow", s.c_str());
    return tl::PatchSettings{}.skipIntro;
}

// [HDR] Output: whether it is scRGB. Auto is what works on the system: see bestHdrOutput.
bool hdrScrgb() {
    const std::string s = iniWord(L"HDR", L"Output");
    int output = s.empty() ? 0 : tl::hdrOutputFromName(s);
    if (output < 0) {
        logf("Output=%s isn't Auto, HDR10 or scRGB: using Auto", s.c_str());
        output = 0;
    }
    return tl::hdrOutputUsed(output, GetProcAddress(GetModuleHandleW(L"ntdll.dll"), "wine_get_version") != nullptr) == tl::kScrgb;
}

// [Graphics] Upscaling, as the share of the screen's width and height that the scene is drawn at.
float upscalingShare(int upscaler) {
    const std::string s = iniWord(L"Graphics", L"Upscaling");
    tl::PatchSettings p;
    p.upscaler = upscaler;
    p.upscaling = s.empty() ? 0 : tl::upscalingFromName(s);
    if (p.upscaling < 0) logf("Upscaling=%s isn't Off, Quality, Balanced or Performance: off", s.c_str());
    return tl::upscalingShare(p);
}

void loadConfig() {
    cfg.fps = iniInt(L"Display", L"FrameRate", 60);
    if (cfg.fps) cfg.fps = clampi(cfg.fps, 30, 1000);
    cfg.dpi = iniInt(L"Display", L"DpiAware", 1);
    cfg.scale = iniFloat(L"Graphics", L"RenderScale", 1.0f);
    cfg.scale = !(cfg.scale >= 1.0f) ? 1.0f : cfg.scale > 4.0f ? 4.0f : cfg.scale;
    cfg.padIcons = iniInt(L"Display", L"ButtonIcons", 1);
    cfg.aniso = clampi(iniInt(L"Graphics", L"AnisotropicFiltering", 16), 0, 16);
    cfg.shadowSize = iniInt(L"Graphics", L"ShadowMapSize", 2048);
    cfg.shadowFar = clampi(iniInt(L"Graphics", L"ShadowDistance", 600), 0, 2000);
    cfg.highDetail = iniInt(L"Graphics", L"SplitScreenHighDetail", 1);
    cfg.sideBySide = iniInt(L"Graphics", L"SplitScreenLayout", 0) == 1;
    cfg.detail = iniFloat(L"Graphics", L"DetailDistance", 0);
    if (!(cfg.detail >= 0)) cfg.detail = 1;
    cfg.smoothShadows = iniInt(L"Graphics", L"SmoothShadows", 1);
    cfg.smoothAo = iniInt(L"Graphics", L"SmoothOcclusion", 1);
    cfg.trackDecals = iniInt(L"Graphics", L"FixTrackDecals", 1);
    cfg.wheelBlur = iniInt(L"Graphics", L"WheelBlur", 1) != 0;
    cfg.wheelsInTurn = iniInt(L"Debug", L"WheelsInTurn", 0); // frames with the blur and frames without, for comparing
    cfg.skipIntro = skipIntro();
    cfg.online = iniInt(L"Online", L"Enabled", 0) == 1;
    cfg.rateTest = iniInt(L"Debug", L"OnlineRateTest", 0);
    cfg.trace = iniInt(L"Debug", L"Trace", 0);
    cfg.shotEvery = iniInt(L"Debug", L"ScreenshotEvery", 0);
    cfg.view = clampi(iniInt(L"Debug", L"View", 0), 0, 2);
    cfg.temporal = iniInt(L"Debug", L"Temporal", 0) == 1;
    cfg.upscaler = clampi(iniInt(L"Graphics", L"Upscaler", 0), 0, 3);
    cfg.between = clampi(iniInt(L"Graphics", L"FrameGeneration", 0), 0, 3);
    // FSR and DLSS need their files. Without them nothing of theirs is set up: as with Upscaler=0.
    const std::wstring upscalers = std::wstring(g_dir) + L"upscalers";
    if (const char* why = upscale::missing(upscalers.c_str(), kMethods[cfg.upscaler], upscale::Method::None)) {
        logf("anti-aliasing: %s is NOT running: %s. The game's own is used", kMethodNames[cfg.upscaler], why);
        cfg.upscaler = 0;
    }
    cfg.fsr = iniInt(L"Graphics", L"FsrVersion", 3) == 4 ? 4 : 3;
    if (const std::string why = trial_note::install(g_trial, cfg.upscaler, cfg.fsr); cfg.upscaler && !why.empty()) {
        logf("anti-aliasing: %s is NOT running: %s. It stays off until you've chosen again in the launcher", kMethodNames[cfg.upscaler], why.c_str());
        cfg.upscaler = cfg.between = 0;
    }
    if (const char* why = upscale::missing(upscalers.c_str(), upscale::Method::None, kMethods[cfg.between])) {
        logf("frame generation: off, as %s", why);
        cfg.between = 0;
    }
    scaled::want(upscalingShare(cfg.upscaler));
    if (scaled::share() != 1) {
        if (cfg.scale != 1) logf("RenderScale: 1 while upscaling");
        cfg.scale = 1;
    }
    cfg.screenHz = iniInt(L"Debug", L"ScreenHz", 0);
    cfg.motion = iniInt(L"Debug", L"Motion", 0);
    cfg.motionForUpscaler = !cfg.motion && cfg.view != 2 && !cfg.temporal && (cfg.upscaler || cfg.between);
    if (!cfg.motion) cfg.motion = cfg.view == 2 || cfg.temporal || cfg.upscaler || cfg.between;
    cfg.ownFrame = iniInt(L"Debug", L"OwnFrame", 0);
    cfg.hdr = iniInt(L"HDR", L"Enabled", 0) == 1;
    cfg.hdrPeak = iniInt(L"HDR", L"Peak", 0);
    if (cfg.hdrPeak) cfg.levels.peak = cfg.hdrPeak = clampi(cfg.hdrPeak, int(hdr::kPeakLeast), int(hdr::kPeakMost));
    cfg.levels.scene = clampi(iniInt(L"HDR", L"Scene", int(hdr::kWhiteUsual)), int(hdr::kWhiteLeast), int(hdr::kWhiteMost));
    cfg.levels.menus = clampi(iniInt(L"HDR", L"Interface", int(hdr::kWhiteUsual)), int(hdr::kWhiteLeast), int(hdr::kWhiteMost));
    cfg.hdrGameCurve = iniInt(L"Debug", L"HDRGameCurve", 0) == 1;
    hdr::useScrgb(hdrScrgb());
}

// ---------------------------------------------------------------- memory patching

bool poke(DWORD at, const void* now, const void* expect, size_t n, const char* what) {
    auto p = reinterpret_cast<BYTE*>(at);
    if (expect && memcmp(p, expect, n)) {
        logf("SKIPPED %s: unexpected bytes at %08lx", what, at);
        return false;
    }
    DWORD old;
    VirtualProtect(p, n, PAGE_EXECUTE_READWRITE, &old);
    memcpy(p, now, n);
    VirtualProtect(p, n, old, &old);
    FlushInstructionCache(GetCurrentProcess(), p, n);
    return true;
}

// Points one x87 instruction's memory operand somewhere else.
bool redirect(DWORD at, WORD opcode, DWORD from, const void* to, const char* what) {
    BYTE was[6], now[6];
    DWORD t = reinterpret_cast<DWORD>(to);
    memcpy(was, &opcode, 2);
    memcpy(was + 2, &from, 4);
    memcpy(now, &opcode, 2);
    memcpy(now + 2, &t, 4);
    return poke(at, now, was, 6, what);
}

bool detour(DWORD at, const void* to, const BYTE (&expect)[5], const char* what) {
    BYTE now[5] = {0xE9};
    DWORD rel = reinterpret_cast<DWORD>(to) - (at + 5);
    memcpy(now + 1, &rel, 4);
    return poke(at, now, expect, 5, what);
}

bool hookCall(DWORD at, DWORD from, const void* to, const char* what) {
    BYTE was[5] = {0xE8}, now[5] = {0xE8};
    DWORD a = from - (at + 5), b = reinterpret_cast<DWORD>(to) - (at + 5);
    memcpy(was + 1, &a, 4);
    memcpy(now + 1, &b, 4);
    return poke(at, now, was, 5, what);
}

// The game's own slot for a function it imports by name, or null.
DWORD* importSlot(const char* name) {
    auto base = reinterpret_cast<BYTE*>(GetModuleHandleW(nullptr));
    auto nt = reinterpret_cast<IMAGE_NT_HEADERS*>(base + reinterpret_cast<IMAGE_DOS_HEADER*>(base)->e_lfanew);
    auto d = reinterpret_cast<IMAGE_IMPORT_DESCRIPTOR*>(
        base + nt->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_IMPORT].VirtualAddress);
    for (; d->Name; d++) {
        if (!d->OriginalFirstThunk) continue;
        auto n = reinterpret_cast<IMAGE_THUNK_DATA*>(base + d->OriginalFirstThunk);
        auto f = reinterpret_cast<IMAGE_THUNK_DATA*>(base + d->FirstThunk);
        for (; n->u1.AddressOfData; n++, f++) {
            if (IMAGE_SNAP_BY_ORDINAL(n->u1.Ordinal)) continue;
            if (strcmp(reinterpret_cast<IMAGE_IMPORT_BY_NAME*>(base + n->u1.AddressOfData)->Name, name)) continue;
            return reinterpret_cast<DWORD*>(&f->u1.Function);
        }
    }
    return nullptr;
}

void* hookImport(const char* name, void* to) {
    DWORD* slot = importSlot(name);
    if (!slot) return nullptr;
    void* was = reinterpret_cast<void*>(*slot);
    poke(reinterpret_cast<DWORD>(slot), &to, nullptr, 4, name);
    return was;
}

template <class T> T hookVtable(void* obj, int i, T to) {
    void** v = *reinterpret_cast<void***>(obj);
    T was = reinterpret_cast<T>(v[i]);
    if (was == to) return nullptr;
    poke(reinterpret_cast<DWORD>(&v[i]), &to, nullptr, 4, "vtable");
    return was;
}

// ---------------------------------------------------------------- frame rate

double g_noWait = 0.0;    // the game's own Sleep(1) limiter, switched off
float g_step = 1 / 60.f;  // the camera's frame length while paused
LARGE_INTEGER g_freq, g_next;
UINT g_vsyncHz;           // the rate V-Sync holds, 0 when it's off
UINT g_betweenHz;         // the same for frame generation, which shares it out between two pictures
bool g_ratePatched;       // every frame rate patch went in

// Online everyone runs at 60, from hosting or joining until they leave: the physics then takes the game's own steps of
// 1/60 s on every PC. The player's own rate comes back afterwards. A rate set below 60 stays, as the game's own steps
// cover it.
bool g_online;
int frameRate() { return g_online && (!cfg.fps || cfg.fps > 60) ? 60 : cfg.fps; }

void checkOnline() {
    static bool first = true;
    if (first) {
        first = false;
        // Handling and animation must be as everyone else's.
        const bool same = g_ratePatched && !iniInt(L"Debug", L"OwnHandling", 0) && !iniInt(L"Debug", L"OwnAnimation", 0);
        if (cfg.online && same) online::allow(logf, g_dir);
        else logf(cfg.online ? "online play: off (the frame rate patch is incomplete or changed)" : "online play: off");
    }
    bool now = online::update(logf);
    if (cfg.rateTest > 0) now = GetTickCount() / 1000 / cfg.rateTest % 2;
    if (now == g_online) return;
    const int was = frameRate();
    g_online = now;
    g_step = 1.0f / (frameRate() ? frameRate() : 240);
    logf("online session %s: frame rate %d -> %d", now ? "on" : "over", was, frameRate());
}

void limitFrameRate() {
    const int fps = frameRate();
    if (!fps || (g_vsyncHz && g_vsyncHz <= UINT(fps) + 1)) return;
    LONGLONG period = g_freq.QuadPart / fps;
    LARGE_INTEGER now;
    QueryPerformanceCounter(&now);
    if (now.QuadPart - g_next.QuadPart > period) g_next = now; // running late: don't try to catch up
    while (now.QuadPart < g_next.QuadPart) {
        LONGLONG us = (g_next.QuadPart - now.QuadPart) * 1000000 / g_freq.QuadPart;
        if (us > 2000) Sleep(1); // timer resolution is 1 ms; the last stretch is spun
        else YieldProcessor();
        QueryPerformanceCounter(&now);
    }
    g_next.QuadPart += period;
}

double g_simTime; // how far the physics has advanced, for the trace

// The game rounds each frame's length to whole 60ths of a second and advances the physics by that many steps
// of 1/60 s, so a shorter frame would still advance a full step. Above 60 fps, switch the rounding off
// (the engine's own option; the count is then -1) and step the physics by the real frame length instead,
// divided so that no step is longer than 1/60 s.
// The flight assist steers along with the player. Its strength and the values it works from move towards their targets
// by a fixed amount every frame, so at higher rates it cut in several times too fast and fought the stick.
struct AssistRamp {
    DWORD own; // the game's amount for one frame at 60
    float now;
} g_assistRamps[] = {{0xb90db0, 0.02f}, {0xb90db4, 0.05f}, {0xb90db8, 0.1f}};

void __thiscall stepWorld(BYTE* world, float dt, int count) {
    static BYTE* changed; // the world whose step we set, and the game's own step there
    static float own;
    float& step = *reinterpret_cast<float*>(world + 8);
    if (count != -1 && changed == world) { // back to 60, for online play
        step = own;
        changed = nullptr;
    }
    if (count == -1 && dt > 0) {
        if (changed != world) changed = world, own = step;
        count = clampi(int(ceilf(dt * 60 - 0.01f)), 1, 3);
        step = fminf(dt / count, 1 / 60.f);
        *reinterpret_cast<float*>(world + 0x10) = 0; // time left over from the last frame
    }
    if (dt > 0 && count > 0)
        for (auto& r : g_assistRamps) r.now = *reinterpret_cast<float*>(r.own) * count * step * 60;
    if (dt > 0 && *reinterpret_cast<int*>(world + 0x14)) g_simTime += count * step;
    reinterpret_cast<void(__thiscall*)(BYTE*, float, int)>(0x4304d0)(world, dt, count);
}

void useRealFrameTime() {
    static DWORD of;
    static int own;
    const DWORD timer = *reinterpret_cast<DWORD*>(0xe9a36c);
    if (!timer) return;
    int& rounding = *reinterpret_cast<int*>(timer + 0x174);
    if (frameRate() && frameRate() <= 60) {
        if (of == timer) rounding = own; // back from a higher rate
        of = 0;
        return;
    }
    if (of != timer) of = timer, own = rounding;
    rounding = 0;
}

// The plane loses a fixed share of its turn rate every physics step, meant for 60 steps a second: rate = (rate + push)
// * keep. The stick's push goes on in the forces function, the rest in the step itself. The game's own loss is patched
// out and done here so that steps of any length follow the same curve as at 60.
struct PlanePush {
    BYTE* plane;
    float push[3];
} g_planePush[16];

PlanePush& pushOf(BYTE* plane) {
    static int next;
    for (auto& p : g_planePush)
        if (p.plane == plane) return p;
    auto& p = g_planePush[next++ % 16];
    p = {plane, {}};
    return p;
}

void __fastcall planeForces(BYTE* plane, void*, float* step) {
    float* spin = reinterpret_cast<float*>(plane + 0x190);
    float before[3] = {spin[0], spin[1], spin[2]};
    reinterpret_cast<void(__thiscall*)(BYTE*, float*)>(0x4aa020)(plane, step);
    auto& p = pushOf(plane);
    for (int i = 0; i < 3; i++) p.push[i] += spin[i] - before[i];
}

void __fastcall planeStep(BYTE* plane, void*, float step) {
    float* spin = reinterpret_cast<float*>(plane + 0x190);
    auto& p = pushOf(plane);
    float before[3];
    for (int i = 0; i < 3; i++) before[i] = spin[i] - p.push[i], p.push[i] = 0;
    reinterpret_cast<void(__thiscall*)(BYTE*, float)>(0x4abcb0)(plane, step);
    float keep = 1 - *reinterpret_cast<float*>(plane + 0x3e8) / 60, n = step * 60;
    if (keep >= 1 || n <= 0) return;
    if (keep < 0) keep = 0;
    float push = keep;
    if (n < 0.999f && keep > 0) {
        float all = powf(keep, n);
        push = keep / (1 - keep) * (1 - all) / n;
        keep = all;
    }
    for (int i = 0; i < 3; i++) spin[i] = before[i] * keep + (spin[i] - before[i]) * push;
}

// In a drift the boat's turn rate follows a damped spring worked out once a physics step whatever its length:
// rate = (rate + error * pull) * (1 - drag). Changes pull and drag so that a step this long does its part of what a
// step at 60 does, and any number of them adds up to the same.
extern "C" void __cdecl driftSpring(float* pullDrag, float step) {
    float &pull = pullDrag[0], &drag = pullDrag[1], n = step * 60;
    if (n > 0.999f || n <= 0 || drag >= 1) return;
    if (drag <= 0) {
        pull *= n;
        return;
    }
    float keep = powf(1 - drag, n);
    pull *= (1 - drag) / drag * (1 - keep) / keep;
    drag = 1 - keep;
}

// Runs in place of fldz / fcom [esi+d0], just after the game has picked the two at [esp+14] and [esp+18].
extern "C" void driftSpringHook();
asm(R"(
.globl _driftSpringHook
_driftSpringHook:
    pushal
    subl $128, %esp
    movups %xmm0, (%esp)
    movups %xmm1, 16(%esp)
    movups %xmm2, 32(%esp)
    movups %xmm3, 48(%esp)
    movups %xmm4, 64(%esp)
    movups %xmm5, 80(%esp)
    movups %xmm6, 96(%esp)
    movups %xmm7, 112(%esp)
    leal 184(%esp), %eax
    pushl 8(%ebp)
    pushl %eax
    call _driftSpring
    addl $8, %esp
    movups (%esp), %xmm0
    movups 16(%esp), %xmm1
    movups 32(%esp), %xmm2
    movups 48(%esp), %xmm3
    movups 64(%esp), %xmm4
    movups 80(%esp), %xmm5
    movups 96(%esp), %xmm6
    movups 112(%esp), %xmm7
    addl $128, %esp
    popal
    fldz
    fcoms 0xd0(%esi)
    ret
)");

// ---- Lens flares. Each frame the game asks the GPU how much of the sun shows, and reads the answer a frame later. An
// answer that isn't ready yet counts as "none", and asking again throws it away, so the flare blinks whenever the GPU
// is over a frame behind. Here the last answer stands until the next one arrives, and only then is it asked again.

struct SunQuery {
    BYTE* view; // +108 its query
    IDirect3DQuery9* query;
    DWORD seen;
    bool waiting;
    int frames;
    float share; // of the game's pixels, how many there were to count
};
SunQuery g_suns[8]; // one for each view
int g_sunAsked, g_sunLate;

SunQuery& sunOf(BYTE* view) {
    static int next;
    auto query = *reinterpret_cast<IDirect3DQuery9**>(view + 0x108);
    for (auto& s : g_suns)
        if (s.view == view) {
            if (s.query != query) s = {view, query, s.seen};
            return s;
        }
    return g_suns[next++ % 8] = {view, query};
}

DWORD __fastcall sunSeen(BYTE* view, void*, void*, int) {
    SunQuery& s = sunOf(view);
    if (!s.query || !s.waiting) return s.seen;
    DWORD seen = 0;
    HRESULT hr = s.query->GetData(&seen, sizeof seen, D3DGETDATA_FLUSH);
    g_sunAsked++;
    if (hr == S_FALSE && ++s.frames < 100) {
        g_sunLate++;
        return s.seen;
    }
    if (hr == S_OK) s.seen = lround(seen / s.share);
    s.waiting = false;
    return s.seen;
}

void __fastcall sunBegin(BYTE* view, void*, void*) {
    SunQuery& s = sunOf(view);
    if (s.query && !s.waiting) s.query->Issue(D3DISSUE_BEGIN);
}

void __fastcall sunEnd(BYTE* view, void*, void*) {
    SunQuery& s = sunOf(view);
    if (!s.query || s.waiting) return;
    s.query->Issue(D3DISSUE_END);
    s.waiting = true;
    s.frames = 0;
    s.share = cfg.scale * cfg.scale * scaled::pixels();
}

// ---- Effects. The game builds its sparks, trails and markers in buffers of 48 MB in all, and asks for new ones every
// frame, for 1 or 2 thousand points. Direct3D then has to find that much memory again, for which it waits until the
// graphics card is done with the last: the processor and the card took turns instead of working at the same time. Here
// each frame goes on where the last one stopped. Only at the end of a buffer it starts over, long after the card was there.

struct Effects { // one buffer pair of three sets, as the game has it
    BYTE *points, *corners; // where to write, while it's open
    UINT cornersUsed, pointsUsed;
    int open;
    BYTE *cornerBuffer, *pointBuffer; // +c how many there's room for, +18 Direct3D's buffer, +1c how it's locked
};
struct EffectsRing {
    Effects* game;
    void *points, *corners;
    DWORD since; // the frame it started over in
} g_effects[8];

void __fastcall openEffects(Effects* e, void*, BYTE* renderer) {
    const auto open = [&] { reinterpret_cast<void(__thiscall*)(Effects*, BYTE*)>(0x629060)(e, renderer); };
    EffectsRing* r = nullptr;
    for (auto& i : g_effects)
        if (!r && (i.game == e || !i.game)) r = &i;
    if (e->open || !r) return open();
    const auto at = [](BYTE* p, UINT offset) -> DWORD& { return *reinterpret_cast<DWORD*>(p + offset); };
    void *const points = reinterpret_cast<void*>(at(e->pointBuffer, 0x18)), *const corners = reinterpret_cast<void*>(at(e->cornerBuffer, 0x18));
    const bool same = r->game == e && r->points == points && r->corners == corners;
    UINT point = e->pointsUsed, corner = e->cornersUsed;
    const bool room = same && point < at(e->pointBuffer, 0xc) / 4 && corner < at(e->cornerBuffer, 0xc) / 4; // three quarters are always left for a frame
    const DWORD frame = *reinterpret_cast<const DWORD*>(0xbc0d54);
    const bool longAgo = same && frame - r->since > 4; // the card is at most three frames behind
    if (!room) {
        point = corner = 0;
        *r = {e, points, corners, frame};
    }
    const DWORD how = D3DLOCK_NOSYSLOCK | (room || longAgo ? D3DLOCK_NOOVERWRITE : D3DLOCK_DISCARD);
    at(e->pointBuffer, 0x1c) = at(e->cornerBuffer, 0x1c) = how;
    open();
    if (!e->points || !e->corners) return;
    e->pointsUsed = point;
    e->cornersUsed = corner;
}

// ---- Title screen. The game's own mistake: the thin line above the button prompts, shared by every menu, is on layer
// 59, in front of the title's logo on layer 100. While the logo shows, the line goes between it and the bar behind it.

BYTE* interfaceItem(DWORD name) {
    BYTE* n = *reinterpret_cast<BYTE**>(0xec1f2c);
    while (n) {
        DWORD k = *reinterpret_cast<DWORD*>(n + 0x10);
        if (k == name) return n - 4;
        n = *reinterpret_cast<BYTE**>(n + (k < name ? 8 : 4));
    }
    return nullptr;
}

// Moves an item from one layer to another, and has its list sorted again. Higher layers are further back.
void moveLayer(DWORD name, DWORD kind, int data, int layer, int from, int to) {
    BYTE* a = interfaceItem(name);
    if (!a || *reinterpret_cast<DWORD*>(a) != kind) return;
    BYTE* d = *reinterpret_cast<BYTE**>(a + data);
    BYTE* list = *reinterpret_cast<BYTE**>(a + 0xfc);
    if (!d || !list || *reinterpret_cast<int*>(d + layer) != from) return;
    *reinterpret_cast<int*>(d + layer) = to;
    *reinterpret_cast<WORD*>(list + 0x14) = 0x101;
}

void __fastcall drawInterfaceList(BYTE* manager, void*) {
    BYTE* logo = interfaceItem(0xedff556b);
    bool title = logo && logo[0xd4];
    if (title) moveLayer(0x4ddbe96c, 0xab02f4, 0x138, 0x30, 100, 102); // the bar behind the logo
    for (DWORD part : {0x029cca53u, 0x87a1c2f4u, 0x7ad5639fu}) // BUTTON_BAR\DIVIDER: left end, middle, right end
        moveLayer(part, 0xab0464, 0x170, 0x1c, title ? 59 : 101, title ? 101 : 59);
    reinterpret_cast<void(__thiscall*)(BYTE*)>(0x493a90)(manager);
}

// ---- Interface animations. They are made of whole frames, 60 a second, and the game's player relies on being
// moved by whole frames. With fractions of one:
// - Two keys one frame apart are a cut, but the blend between them, never seen at 60, is drawn as a short slide.
// - For up to a frame after a key, the value is worked out from the two keys before it, and shoots past: the
//   arrow in World Tour jumps aside once a loop. Simple motion does this among 12 keys or more, curved always.
// - Loops drop the time past their end, and back-and-forth ones wait to land exactly on a frame, which may never
//   happen.

// An animation: +6c start, +70 end, +74 frame to loop to, +78 current, +c8 leg (back and forth), +cc plays left.
void(__thiscall* o_StepAnimation)(BYTE*, float);

void __fastcall stepAnimation(BYTE* a, void*, float frames) {
    auto at = [&](int o) -> float& { return *reinterpret_cast<float*>(a + o); };
    const float start = at(0x6c), end = at(0x70), loop = at(0x74);
    float& now = at(0x78);
    if (!(frames > 0) || frames == floorf(frames)) return o_StepAnimation(a, frames);
    if (start == end) {
        // Back and forth: out to the loop frame, then back to the end.
        int leg = *reinterpret_cast<int*>(a + 0xc8);
        float to = leg ? end : loop, way = (leg ? end > loop : loop > start) ? 1.f : -1.f;
        float left = (to - now) * way;
        if (left > 0 && frames >= left) { // land on it exactly
            now = to - way;
            frames = 1;
        }
        return o_StepAnimation(a, frames);
    }
    float way = end > start ? 1.f : -1.f, past = (now + way * frames - end) * way;
    int plays = *reinterpret_cast<int*>(a + 0xcc);
    if (past > 0 && plays != 0 && plays != 1 && past < (end - loop) * way) { // carry the rest into the next round
        at(0x74) = loop + way * past;
        o_StepAnimation(a, frames);
        at(0x74) = loop;
        return;
    }
    o_StepAnimation(a, frames);
}

// A track: +4 its keys (frame number at +4), +8 how many.
float __cdecl heldTime(const BYTE* track, float time, int keySize) {
    int n = *reinterpret_cast<const WORD*>(track + 8);
    if (n < 2 || !(time > 0) || time == floorf(time)) return time;
    auto keys = *reinterpret_cast<const BYTE* const*>(track + 4);
    auto frame = [&](int i) { return *reinterpret_cast<const DWORD*>(keys + i * keySize + 4); };
    DWORD f = DWORD(time);
    int lo = 0, hi = n - 1; // the last key at or before this frame
    while (lo < hi) {
        int mid = (lo + hi + 1) / 2;
        if (frame(mid) <= f) lo = mid; else hi = mid - 1;
    }
    if (lo + 1 >= n || frame(lo) != f || frame(lo + 1) != f + 1) return time;
    return float(f);
}

// Total play time is a float in seconds. After a day its smallest step is 1/128 s, so adding short frames
// to it runs fast or stops altogether. Keep the exact sum here.
void __stdcall addPlayTime(BYTE* stats, float dt) {
    static double sum;
    static float last = -1;
    float& v = *reinterpret_cast<float*>(stats + 0x1de0);
    if (v != last) sum = v; // loaded or reset
    sum += dt;
    v = last = float(sum);
}

// ---------------------------------------------------------------- resolution scale

// The game's settings object: +40 width, +44 height, +d4 windowed, +dc V-Sync, +e0 refresh, +e4 adapter GUID.
DWORD gameSettings() { return *reinterpret_cast<DWORD*>(0xbc3e28); }

UINT g_realW, g_realH; // the swap chain
UINT g_drawW, g_drawH; // what the game believes the screen is
int g_shadowSize = 1024;

// Replaces 00558b90, which copies settings into the device parameters. The window already exists by now,
// so raising the size here changes every render target but not the window.
void __stdcall fillDeviceParams(void*, DWORD* p, void*) {
    auto s = reinterpret_cast<DWORD*>(gameSettings());
    if (!g_realW) {
        g_realW = s[0x40 / 4];
        g_realH = s[0x44 / 4];
        g_drawW = lroundf(g_realW * cfg.scale);
        g_drawH = lroundf(g_realH * cfg.scale);
        s[0x40 / 4] = g_drawW;
        s[0x44 / 4] = g_drawH;
        logf("screen %ux%u, rendering at %ux%u", g_realW, g_realH, g_drawW, g_drawH);
    }
    p[0x34 / 4] = s[0xd4 / 4] == 0;
    p[0x14 / 4] = s[0x40 / 4];
    p[0x18 / 4] = s[0x44 / 4];
    p[0x1c / 4] = s[0xe0 / 4];
    memcpy(p + 0x20 / 4, s + 0xe4 / 4, 16);
    p[0x40 / 4] = s[0xdc / 4];
}

using frame::drop;

bool g_hdr; // HDR is on: the screen takes it and the swap chain is made for it
hdr::Screen g_screen;

// OwnFrame, for tests: 1 = draw through our own pictures though nothing needs them, 2 = switch that every second.
frame::Wants frameWants() {
    frame::Wants w;
    w.own = cfg.ownFrame == 2 ? GetTickCount() / 1000 % 2 : cfg.ownFrame;
    w.view = frame::View(cfg.view);
    if (temporal::on()) {
        w.own = w.temporal = true;
        w.fxaa = !cfg.temporal && upscale::wanted() == upscale::Method::None; // only frame generation
        w.bare = cfg.between;
    }
    if (g_hdr) {
        w.own = true;
        w.format = D3DFMT_A16B16G16R16F;
        w.hdr = &cfg.levels;
        w.gameCurve = cfg.hdrGameCurve;
    }
    return w;
}

// ---------------------------------------------------------------- screen shape

// The interface is laid out on a 1000 x 1000 grid that the game stretches over the screen. Its own fit for other
// shapes fills the width and hangs from the top, so it is switched off and the grid is squeezed to a centred 16:9.
float g_fitX = 1, g_fitY = 1;

void updateFit() {
    float shape = g_realH ? float(g_realW) / g_realH / (16 / 9.f) : 1;
    if (fabsf(shape - 1) < 0.01f) shape = 1;
    g_fitX = shape > 1 ? 1 / shape : 1;
    g_fitY = shape < 1 ? shape : 1;
}

// In split-screen each view is a piece of the grid, and its own interface is fitted to 16:9 within it.
int splitViews() {
    BYTE* race = *reinterpret_cast<BYTE**>(0xbce92c);
    int* views = race ? *reinterpret_cast<int**>(race + 0x10) : nullptr;
    return views ? *views : 1;
}

// Side by side, a view is half the grid's width and all of its height, and uses the four-player interface, which is
// laid out for a quarter of the screen. That fills the width, and as much of the height as its shape takes.
struct Axis { float a, b; }; // p -> a p + b
void sideFit(Axis& x, Axis& y) {
    float tall = g_fitY < 1 ? g_fitY : fminf(1 / g_fitX, 2), wide = tall * g_fitX;
    if (g_fitY < 1) wide = 1;
    x = {wide, 497.5f / 2 * (1 - wide)};
    y = {tall, 0};
}

// ---- Name tags and aiming marks follow the 3D view, so on a wide screen they go outside the 16:9 area the rest of the
// interface is clipped to. Their pieces, and only theirs, are let out.

// One of them, as shares of the view. left and top say which view, or -1 for any. Tags are known by the interface group
// they move and keep one slot each; marks go round the last slots.
struct Loose { float x, y, left, top; const BYTE* group; DWORD at; } g_loose[96];
UINT g_nextMark;

bool fresh(DWORD at) { return at && GetTickCount() - at <= 100; }

void keepMark(float x, float y) { g_loose[64 + g_nextMark++ % 32] = {x, y, -1, -1, nullptr, GetTickCount()}; }

void keepTag(float x, float y, const float* view, const float* moved) {
    auto group = reinterpret_cast<const BYTE*>(moved) - 0x3c;
    Loose* slot = g_loose;
    for (int i = 0; i < 64; i++) {
        if (g_loose[i].group == group) { slot = &g_loose[i]; break; }
        if (g_loose[i].at < slot->at) slot = &g_loose[i];
    }
    *slot = {x, y, view[0], view[1], group, GetTickCount()};
}

// Their pieces, and whatever else is drawn off screen, in grid units. The game fills this in on one thread and draws on
// another, so each item keeps its own slot; one read half way through a change is only a frame out.
struct Piece { const BYTE* item; float x, y, left, top; bool text, loose; DWORD at; } g_pieces[1024];

// Every interface item that is about to be drawn: +d3 shown, +d8 on screen, +e8 parent, +10c and +118 place.
void findPiece(BYTE* item, bool text) {
    if (!item[0xd3] || (g_fitX * g_fitY == 1 && !cfg.sideBySide)) return;
    const float x = *reinterpret_cast<float*>(item + 0x10c), y = *reinterpret_cast<float*>(item + 0x118);
    const Loose* of = nullptr;
    for (auto up = item; up && !of; up = *reinterpret_cast<BYTE**>(up + 0xe8))
        for (int i = 0; i < 64 && !of; i++)
            if (g_loose[i].group == up && fresh(g_loose[i].at)) of = &g_loose[i];
    const int views = splitViews();
    const float w = views > 2 || (views == 2 && cfg.sideBySide) ? 0.4975f : 1, h = views > 2 || (views == 2 && !cfg.sideBySide) ? 0.4975f : 1;
    for (int i = 64; i < 96 && !of && !text; i++)
        if (fabsf(x - g_loose[i].x * w) < 0.045f && fabsf(y - g_loose[i].y * h) < 0.045f && fresh(g_loose[i].at)) of = &g_loose[i];
    if (of) item[0xd8] = 1; // the game leaves out what is outside the 16:9 area
    else if (!item[0xd8] || (x > 0 && x < w && y > 0 && y < h)) return;
    UINT first = (reinterpret_cast<DWORD>(item) >> 4) * 2654435761u >> 22, at = first;
    for (UINT i = 0; i < 16; i++) {
        const Piece& p = g_pieces[(first + i) % 1024];
        if (p.item == item) { at = first + i; break; }
        if (!fresh(p.at) && fresh(g_pieces[at % 1024].at)) at = first + i;
    }
    g_pieces[at % 1024] = {item, x * 1000, y * 1000, of ? of->left : -1, of ? of->top : -1, text, of != nullptr, GetTickCount()};
}

// Replace the draw methods of pictures (two kinds) and texts.
bool __fastcall drawPicture(BYTE* item, void*) {
    findPiece(item, false);
    return reinterpret_cast<bool(__thiscall*)(BYTE*)>(0x495e50)(item);
}

bool __fastcall drawOwnPicture(BYTE* item, void*) {
    findPiece(item, false);
    return reinterpret_cast<bool(__thiscall*)(BYTE*)>(0x49a490)(item);
}

bool __fastcall drawText(BYTE* item, void*) {
    findPiece(item, true);
    return reinterpret_cast<bool(__thiscall*)(BYTE*)>(0x496dd0)(item);
}

// Replaces 0053f2a0: a point in the 3D view (-1..1) to the interface grid, as thousandths of the view.
void __stdcall viewToGrid(float* x, float* y) {
    if (cfg.sideBySide && splitViews() == 2) {
        Axis h, v;
        sideFit(h, v);
        *x = 500 + *x * 500 / h.a;
        *y = (500 + *y * 500) / v.a;
    } else {
        *x = 500 + *x * 500 / g_fitX;
        *y = 500 + *y * 500 / g_fitY;
    }
    keepMark(*x / 1000, *y / 1000);
}

// Tags over racers are placed as a share of their view, then kept inside it (00853630). Undo the fit afterwards, so
// they stay over the racer and reach the real edges. view is x y width height.
void unfitTag(float* x, float* y, const float* view) {
    float ax = g_fitX, ay = g_fitY, bx = (1 - ax) / 2, by = (1 - ay) / 2;
    if (cfg.sideBySide && splitViews() == 2) {
        Axis h, v;
        sideFit(h, v);
        ax = h.a; bx = h.b / 497.5f;
        ay = v.a; by = 0;
    }
    *x = (*x - bx * view[2]) / ax;
    *y = (*y - by * view[3]) / ay;
    if (view[2] <= 0 || view[3] <= 0) return;
    if (view[0] < 0) keepMark(*x, *y);
    else keepTag(*x / view[2], *y / view[3], view, x);
}

// The plane's sight comes as shares of the view, before it is moved there.
void __cdecl sightToView(int player, float* x, float* y, DWORD racer) {
    const float whole[4] = {-1, -1, 1, 1};
    unfitTag(x, y, whole);
    reinterpret_cast<void(__cdecl*)(int, float*, float*, DWORD)>(0x66fcf0)(player, x, y, racer);
}

void __cdecl placeTag(float angle, float l1, float l2, float l3, float* view, float* x, float* y) {
    float grow = 1;
    if (cfg.sideBySide && splitViews() == 2) {
        Axis h, v;
        sideFit(h, v);
        grow = v.a;
    }
    reinterpret_cast<void(__cdecl*)(float, float, float, float, float*, float*, float*)>(0x853630)(
        angle, l1 * grow, l2 * grow, l3 * grow, view, x, y);
    unfitTag(x, y, view);
}

// The same for the one kind of marker that isn't kept inside its view.
void __cdecl tagPosition(float* x, float* y, float* view, DWORD racer, int scene, int object) {
    float own[4] = {0, 0, 0, 0};
    if (!view) view = own;
    reinterpret_cast<void(__cdecl*)(float*, float*, float*, DWORD, int, int)>(0x854970)(x, y, view, racer, scene, object);
    unfitTag(x, y, view);
}

void __thiscall mousePosition(void* self, int player, float* x, float* y) {
    reinterpret_cast<void(__thiscall*)(void*, int, float*, float*)>(0x616cd0)(self, player, x, y);
    *x = 500 + (*x - 500) / g_fitX;
    *y = 500 + (*y - 500) / g_fitY;
}

void __thiscall showPointer(void* self, float x, float y, int on) {
    x = 0.5f + (x - 0.5f) / g_fitX;
    y = 0.5f + (y - 0.5f) / g_fitY;
    reinterpret_cast<void(__thiscall*)(void*, float, float, int)>(0x746e80)(self, x, y, on);
}

// The game fits movies to the width, which cuts off their top and bottom on a wide screen. Show all of it.
RECT g_movie; // where a movie was put this frame
void __cdecl placeMovie(void* arg) {
    reinterpret_cast<void(__cdecl*)(void*)>(0x723300)(arg);
    DWORD movie = *reinterpret_cast<DWORD*>(0xbd6bc8);
    if (!movie || g_fitX * g_fitY == 1) return;
    LONG w = lroundf(g_drawW * g_fitX), h = lroundf(g_drawH * g_fitY), x = (g_drawW - w) / 2, y = (g_drawH - h) / 2;
    const WORD box[4] = {WORD(x), WORD(y), WORD(w), WORD(h)};
    memcpy(reinterpret_cast<void*>(movie + 0x6c), box, 8);
    memcpy(reinterpret_cast<void*>(movie + 0x7c), box, 8);
    g_movie = {x, y, x + w, y + h};
}

// The screen isn't cleared around a movie, so whatever was there before stays in the bars.
void blackBars(IDirect3DDevice9* dev, IDirect3DSurface9* screen) {
    LONG W = g_drawW, H = g_drawH;
    const RECT& m = g_movie;
    const RECT bars[] = {{0, 0, m.left, H}, {m.right, 0, W, H}, {0, 0, W, m.top}, {0, m.bottom, W, H}};
    for (auto& b : bars)
        if (b.right > b.left && b.bottom > b.top) dev->ColorFill(screen, &b, 0xff000000);
    g_movie = {};
}

void patchAspect() {
    // Each of these reads "is the screen 16:9"; the second one hangs the intro when it is not.
    static DWORD yes = 1;
    const DWORD sites[] = {0x49d343, 0x5420d1, 0x673251, 0x674651, 0x697c17, 0x6c8979, 0x6c8bb2};
    bool ok = true;
    for (DWORD at : sites) {
        DWORD was = 0xbc1334, now = reinterpret_cast<DWORD>(&yes);
        ok &= poke(at + 2, &now, &was, 4, "screen shape");
    }
    ok &= detour(0x53f2a0, reinterpret_cast<void*>(viewToGrid), {0x8b, 0x44, 0x24, 0x04, 0xd9}, "aiming marks");
    for (DWORD at : {0x71cb6e, 0x854eb7, 0x8550f8})
        ok &= hookCall(at, 0x853630, reinterpret_cast<void*>(placeTag), "name tags");
    ok &= hookCall(0x6708c8, 0x66fcf0, reinterpret_cast<void*>(sightToView), "sight");
    ok &= hookCall(0x71c627, 0x854970, reinterpret_cast<void*>(tagPosition), "markers");
    const DWORD draws[][3] = {{0xab02f4, 0x495e50, reinterpret_cast<DWORD>(drawPicture)}, {0xab0464, 0x49a490, reinterpret_cast<DWORD>(drawOwnPicture)},
                              {0xab03ac, 0x496dd0, reinterpret_cast<DWORD>(drawText)}};
    for (auto& d : draws) ok &= poke(d[0] + 0x28, &d[2], &d[1], 4, "interface items");
    DWORD was = 0x723300, now = reinterpret_cast<DWORD>(placeMovie);
    ok &= poke(0x723555, &now, &was, 4, "movies");
    ok &= hookCall(0x7478e9, 0x616cd0, reinterpret_cast<void*>(mousePosition), "mouse");
    ok &= hookCall(0x68fb75, 0x746e80, reinterpret_cast<void*>(showPointer), "pointer");
    logf("screen shape: %s", ok ? "ok" : "INCOMPLETE");
}

// One axis of the grid: p -> a * p + b. Anything reaching both edges (fades, bars) still fills the screen, and a bar
// along one edge keeps touching it.
bool fitAxis(Axis fit, float size, float lo, float hi, bool spansOther, float& a, float& b) {
    a = fit.a;
    b = fit.b;
    bool l = lo <= 1, h = hi >= size - 1;
    if (l && h) { a = 1; b = 0; return true; }
    if (!spansOther || !(l || h) || hi - lo < 1) return false;
    float lo2 = l ? lo : a * lo + b, hi2 = h ? hi : a * hi + b;
    a = (hi2 - lo2) / (hi - lo);
    b = lo2 - a * lo;
    return true;
}

// The game has one layout for two players, the first above the second. Its views are rows of a table: x y width height.
void patchSplitScreen() {
    if (!cfg.sideBySide) return;
    const float was[8] = {0, 0, 1000, 496, 0, 504, 1000, 496}, now[8] = {0, 0, 497.5f, 1000, 502.5f, 0, 497.5f, 1000};
    const DWORD hudWas = 0xa09088, hudNow = 0xa0907c; // "HUD_2PLAYER", "HUD_4PLAYER"
    if (memcmp(reinterpret_cast<void*>(0xb6b4e0), &hudWas, 4) || !poke(0xb68db0, now, was, sizeof now, "split-screen layout")) {
        cfg.sideBySide = false;
        logf("split-screen layout: off");
        return;
    }
    poke(0xb6b4e0, &hudNow, &hudWas, 4, "split-screen interface");
    logf("split-screen: side by side");
}

struct Fit {
    float a, b, c, d; // x -> a x + b, y -> c y + d
    bool wideX, wideY;
    bool operator==(const Fit&) const = default;
};

struct Area { // the part of the grid being drawn to, and where its 16:9 interface goes
    float w, h;
    Axis x, y;
    bool whole, side;
};

Fit fitBox(const Area& in, const float* v, UINT n) { // n points, x y
    float lx = 1e9f, ly = 1e9f, hx = -1e9f, hy = -1e9f;
    for (UINT i = 0; i < n; i++) {
        lx = fminf(lx, v[i * 2]);
        hx = fmaxf(hx, v[i * 2]);
        ly = fminf(ly, v[i * 2 + 1]);
        hy = fmaxf(hy, v[i * 2 + 1]);
    }
    Fit f;
    float bottom = in.side ? 496 : in.h; // of the four-player interface
    bool spansX = lx <= 1 && hx >= in.w - 1, spansY = ly <= 1 && hy >= bottom - 1;
    f.wideX = fitAxis(in.x, in.w, lx, hx, spansY, f.a, f.b);
    f.wideY = fitAxis(in.y, bottom, ly, hy, spansX, f.c, f.d);
    if (in.side && spansX && spansY) f.c = in.h / bottom;
    if (in.whole && spansX && spansY) { // a full-screen picture: grow it past the screen the other way rather than stretch it
        f.a = 1 / g_fitY;
        f.b = 500 - 500 * f.a;
        f.c = 1 / g_fitX;
        f.d = 500 - 500 * f.c;
    }
    return f;
}

constexpr UINT kMaxPoints = 4096;
float g_points[kMaxPoints * 2];

bool readPoints(IDirect3DDevice9* dev, UINT first, UINT count) {
    if (count > kMaxPoints) return false;
    IDirect3DVertexBuffer9* vb = nullptr;
    UINT off, stride;
    float m[8];
    void* data;
    bool ok = false;
    if (SUCCEEDED(dev->GetStreamSource(0, &vb, &off, &stride)) && vb && stride >= 8) {
        dev->GetVertexShaderConstantF(128, m, 2);
        if (SUCCEEDED(vb->Lock(off + first * stride, count * stride, &data, D3DLOCK_READONLY | D3DLOCK_NOOVERWRITE))) {
            for (UINT i = 0; i < count; i++) {
                auto v = reinterpret_cast<float*>(static_cast<BYTE*>(data) + i * stride);
                float x = v[0], y = v[1];
                g_points[i * 2] = m[0] * x + m[1] * y + m[3];
                g_points[i * 2 + 1] = m[4] * x + m[5] * y + m[7];
            }
            vb->Unlock();
            ok = true;
        }
    }
    drop(vb);
    return ok;
}

extern HRESULT(STDMETHODCALLTYPE* o_DrawIndexed)(IDirect3DDevice9*, D3DPRIMITIVETYPE, INT, UINT, UINT, UINT, UINT);

// Draws one interface batch. False if it isn't laid out on the grid. A batch is a list of rectangles sharing a texture;
// it is split only where a full-screen one sits among ordinary ones.
bool drawInterface(IDirect3DDevice9* dev, INT base, UINT lo, UINT n, UINT start, UINT prims, HRESULT& hr) {
    D3DVIEWPORT9 vp;
    dev->GetViewport(&vp);
    float was[8];
    dev->GetVertexShaderConstantF(138, was, 2);
    if (!(was[0] > 0.0019f && was[5] < -0.0019f) || fabsf(was[3] + 1) > 1e-3f || fabsf(was[7] - 1) > 1e-3f) return false;
    Area in{2 / was[0], -2 / was[5], {g_fitX, 0}, {g_fitY, 0}, false, false};
    if (fabsf(in.w * g_drawW / 1000 - vp.Width) > 4 || fabsf(in.h * g_drawH / 1000 - vp.Height) > 4) return false;
    in.whole = vp.Width == g_drawW && vp.Height == g_drawH;
    in.side = !in.whole && in.h > 999;
    in.x.b = in.w / 2 * (1 - g_fitX);
    in.y.b = in.h / 2 * (1 - g_fitY);
    if (in.side) sideFit(in.x, in.y);
    else if (in.x.a == 1 && in.y.a == 1) return false;
    RECT clip;
    dev->GetScissorRect(&clip);
    // A piece of something that follows the 3D view, and outside the 16:9 area?
    auto isLoose = [&](const float* v) {
        float lx = fminf(fminf(v[0], v[2]), fminf(v[4], v[6])), hx = fmaxf(fmaxf(v[0], v[2]), fmaxf(v[4], v[6]));
        float ly = fminf(fminf(v[1], v[3]), fminf(v[5], v[7])), hy = fmaxf(fmaxf(v[1], v[3]), fmaxf(v[5], v[7]));
        if (lx >= 0 && hx <= in.w && ly >= 0 && hy <= in.h) return false;
        const Piece* best = nullptr;
        float least = 1e9f;
        const DWORD now = GetTickCount();
        for (const Piece& p : g_pieces) {
            if (!p.at || now - p.at > 100) continue;
            if (p.left >= 0 && (fabsf(p.left * g_drawW - vp.X) > 8 || fabsf(p.top * g_drawH - vp.Y) > 8)) continue;
            float dx = fabsf((lx + hx) / 2 - p.x), dy = fabsf((ly + hy) / 2 - p.y);
            if (dx < (p.text ? 200 : 60) && dy < 60 && dx + dy < least) { best = &p; least = dx + dy; }
        }
        return best && best->loose;
    };
    auto draw = [&](const Fit& f, UINT from, UINT count, bool loose) {
        float now[8];
        memcpy(now, was, sizeof now);
        now[0] = was[0] * f.a;
        now[3] = was[0] * f.b + was[3];
        now[5] = was[5] * f.c;
        now[7] = was[5] * f.d + was[7];
        dev->SetVertexShaderConstantF(138, now, 2);
        // Things waiting off screen must stay hidden, so clip to the 16:9 area.
        RECT s = clip;
        float X = vp.X, Y = vp.Y, x = in.x.b * g_drawW / 1000, y = in.y.b * g_drawH / 1000;
        if (!f.wideX && !loose) { s.left = lroundf(X + x + (s.left - X) * in.x.a); s.right = lroundf(X + x + (s.right - X) * in.x.a); }
        if (!f.wideY && !loose) { s.top = lroundf(Y + y + (s.top - Y) * in.y.a); s.bottom = lroundf(Y + y + (s.bottom - Y) * in.y.a); }
        if (s.bottom > LONG(vp.Y + vp.Height)) s.bottom = vp.Y + vp.Height;
        dev->SetScissorRect(&s);
        hr = o_DrawIndexed(dev, D3DPT_TRIANGLELIST, base, lo, n, start + from * 3, count);
    };
    const float middle[2] = {500, 500};
    if (!readPoints(dev, base + lo, n)) draw(fitBox(in, middle, 1), 0, prims, false);
    else if (n != prims * 2 || prims % 2) draw(fitBox(in, g_points, n), 0, prims, false);
    else {
        UINT from = 0;
        Fit f = fitBox(in, g_points, 4);
        bool loose = isLoose(g_points);
        for (UINT q = 1; q <= prims / 2; q++) {
            Fit next = q < prims / 2 ? fitBox(in, g_points + q * 8, 4) : f;
            bool nextLoose = q < prims / 2 && isLoose(g_points + q * 8);
            if (q < prims / 2 && next == f && nextLoose == loose) continue;
            draw(f, from * 2, (q - from) * 2, loose);
            from = q;
            f = next;
            loose = nextLoose;
        }
    }
    dev->SetVertexShaderConstantF(138, was, 2);
    dev->SetScissorRect(&clip);
    return true;
}

// ---------------------------------------------------------------- shaders

HRESULT(STDMETHODCALLTYPE* o_DrawIndexed)(IDirect3DDevice9*, D3DPRIMITIVETYPE, INT, UINT, UINT, UINT, UINT);

IDirect3DPixelShader9* g_aoBlur;
IDirect3DTexture9* g_aoCopy;
IDirect3DSurface9* g_aoCopySurface;

void replaceShaders() {
    if (!cfg.smoothShadows) return;
    for (DWORD h : {0x8c22fe5au, 0x7bcabc8eu}) frame::replace(h, kShadowPlain);
    for (DWORD h : {0x5182797bu, 0xc47245ccu}) frame::replace(h, kShadowBlend);
    frame::replace(0xc4cad91c, kShadowLast);
    static const auto filter = reinterpret_cast<const uint32_t*>(kShadowWater);
    for (DWORD h : motion::kWaterShaders)
        frame::change(h, [](const DWORD* game, std::vector<uint32_t>& code) { return motion::rewriteShadow(reinterpret_cast<const uint32_t*>(game), filter, code); });
    motion::filterShadows(filter);
}

// Where a shadow map is drawn, for shadow.hlsl. The game marks it in the stencil right before: one half ball, open to the
// camera and wider than the screen, with 1, then the one of the map before with 0. All that is in front of the first
// and behind the second is this map's.
struct Dome {
    float at[3] = {}, radius = 0; // no radius: not such a ball
};
Dome g_dome, g_domeBefore;
bool g_domeNew; // since the last map was drawn
constexpr float kAnywhere[2][4] = {{0, 0, 0, 1e30f}, {0, 0, 0, -1}};

Dome readDome(IDirect3DDevice9* dev) {
    float c[4][4]; // from its own space to the screen: the ball's three axes and its middle, in columns
    if (FAILED(dev->GetVertexShaderConstantF(0, c[0], 4))) return {};
    const auto dot = [](const float* a, const float* b) { return a[0] * b[0] + a[1] * b[1] + a[2] * b[2]; };
    const float r = sqrtf(dot(c[3], c[3]));
    if (!(r > 0) || c[3][2] > -0.999f * r) return {}; // it has to point straight ahead
    Dome d;
    float corner = 0; // of the screen, as a slope from its middle
    for (int i = 0; i < 2; i++) {
        const float shift = dot(c[i], c[3]) / (r * r); // the jitter of the antialiasing
        float v[3];
        for (int k = 0; k < 3; k++) v[k] = c[i][k] - shift * c[3][k];
        const float zoom = sqrtf(dot(v, v)) / r, edge = (1 + fabsf(shift)) / zoom;
        if (!(zoom > 0)) return {};
        d.at[i] = (c[i][3] - shift * c[3][3]) / zoom;
        corner += edge * edge;
    }
    d.at[2] = -c[3][3];
    // From within the ball, and with its rim off the screen all around, it is the same as the ball. The rim has corners too.
    if (dot(d.at, d.at) > 0.9f * r * r || (d.at[2] < 0 && sqrtf(corner) * -d.at[2] + sqrtf(d.at[0] * d.at[0] + d.at[1] * d.at[1]) > 0.97f * r)) return {};
    d.radius = r;
    return d;
}

void domeDrawn(IDirect3DDevice9* dev) {
    DWORD ref = 0;
    dev->GetRenderState(D3DRS_STENCILREF, &ref);
    const Dome d = readDome(dev), was = g_dome;
    g_domeNew = true;
    if (ref) {
        g_domeBefore = was;
        g_dome = d;
        dev->SetPixelShaderConstantF(219, kAnywhere[1], 1);
    } else {
        const Dome& b = g_domeBefore; // has to be the one the last map was drawn in, or more of the stencil is still set
        const float off = b.radius * 0.001f;
        const bool same = d.radius && fabsf(d.radius - b.radius) < off && fabsf(d.at[0] - b.at[0]) < off && fabsf(d.at[1] - b.at[1]) < off && fabsf(d.at[2] - b.at[2]) < off;
        if (!same) g_dome = {};
        const float in = d.radius * 0.965f, c[4] = {d.at[0], d.at[1], d.at[2], in * in}; // its flat faces come in to 0.976
        dev->SetPixelShaderConstantF(219, same ? c : kAnywhere[1], 1);
    }
    const float out = g_dome.radius * 1.01f, c[4] = {g_dome.at[0], g_dome.at[1], g_dome.at[2], out * out};
    dev->SetPixelShaderConstantF(218, g_dome.radius ? c : kAnywhere[0], 1);
}

HRESULT STDMETHODCALLTYPE DrawIndexed(IDirect3DDevice9* dev, D3DPRIMITIVETYPE t, INT base, UINT lo, UINT n, UINT start, UINT prims) {
    HRESULT hr;
    const wheels::Points points = {t, base, lo, n, start, prims};
    motion::Draw vectors(dev, &points);
    if (frame::vertexKind() == frame::Kind::Interface && (g_fitX * g_fitY != 1 || cfg.sideBySide) && t == D3DPT_TRIANGLELIST && drawInterface(dev, base, lo, n, start, prims, hr)) return hr;
    if (!frame::swaps()) {
        const auto kind = frame::pixelKind();
        if (cfg.smoothShadows && frame::vertexKind() == frame::Kind::ShadowArea) domeDrawn(dev);
        else if (cfg.smoothShadows && kind == frame::Kind::ShadowMask) {
            if (!g_domeNew) dev->SetPixelShaderConstantF(218, kAnywhere[0], 2);
            g_domeNew = false;
        }
        const bool mask = kind == frame::Kind::ShadowMask && contact::maskStarts(dev);
        hr = o_DrawIndexed(dev, t, base, lo, n, start, prims);
        if (mask) contact::maskEnds(dev);
        else if (vectors.again()) o_DrawIndexed(dev, t, base, lo, n, start, prims);
        return hr;
    }
    frame::beforeDraw(dev); // lens water, the screen portal
    hr = o_DrawIndexed(dev, t, base, lo, n, start, prims);
    frame::afterDraw(dev);
    return hr;
}

void blurOcclusion(IDirect3DDevice9* dev, UINT lo, UINT n, UINT prims, const void* idx, D3DFORMAT f, const void* v, UINT stride) {
    IDirect3DSurface9* target = nullptr;
    dev->GetRenderTarget(0, &target);
    D3DSURFACE_DESC d, have = {};
    target->GetDesc(&d);
    if (g_aoCopySurface) g_aoCopySurface->GetDesc(&have);
    if (have.Width != d.Width || have.Height != d.Height || have.Format != d.Format) {
        drop(g_aoCopySurface);
        drop(g_aoCopy);
        HRESULT a = frame::raw.CreateTexture(dev, d.Width, d.Height, 1, D3DUSAGE_RENDERTARGET, d.Format, D3DPOOL_DEFAULT, &g_aoCopy, nullptr);
        if (SUCCEEDED(a)) g_aoCopy->GetSurfaceLevel(0, &g_aoCopySurface);
        HRESULT b = g_aoBlur ? S_OK : frame::raw.CreatePixelShader(dev, kAoBlur, &g_aoBlur);
        logf("occlusion blur %ux%u: %08lx %08lx", d.Width, d.Height, a, b);
    }
    if (g_aoCopySurface && g_aoBlur && SUCCEEDED(dev->StretchRect(target, nullptr, g_aoCopySurface, nullptr, D3DTEXF_NONE))) {
        IDirect3DBaseTexture9* was = nullptr;
        float px[4] = {1.f / d.Width, 1.f / d.Height}, old[4];
        dev->GetTexture(0, &was);
        dev->GetPixelShaderConstantF(221, old, 1);
        dev->SetTexture(0, g_aoCopy);
        dev->SetPixelShaderConstantF(221, px, 1);
        frame::raw.SetPixelShader(dev, g_aoBlur);
        frame::raw.DrawIndexedUP(dev, D3DPT_TRIANGLELIST, lo, n, prims, idx, f, v, stride);
        frame::rebindPixelShader(dev);
        dev->SetPixelShaderConstantF(221, old, 1);
        dev->SetTexture(0, was);
        drop(was);
    }
    drop(target);
}

HRESULT STDMETHODCALLTYPE DrawIndexedUP(IDirect3DDevice9* dev, D3DPRIMITIVETYPE t, UINT lo, UINT n, UINT prims, const void* idx,
                                        D3DFORMAT f, const void* v, UINT stride) {
    motion::Draw vectors(dev);
    BYTE room[scaled::kRoom];
    v = scaled::corners(v, n, stride, room);
    if (frame::swaps()) {
        frame::beforeDraw(dev);
        const HRESULT hr = frame::raw.DrawIndexedUP(dev, t, lo, n, prims, idx, f, v, stride);
        frame::afterDraw(dev);
        return hr;
    }
    const auto kind = frame::pixelKind();
    const bool ao = kind == frame::Kind::Occlusion;
    if (kind == frame::Kind::Combine) contact::combined(dev);
    if (!cfg.smoothAo || !(ao || kind == frame::Kind::OcclusionDepth) || t != D3DPT_TRIANGLELIST || lo || n != 4 || stride < 16 || stride > 64) {
        const HRESULT hr = frame::raw.DrawIndexedUP(dev, t, lo, n, prims, idx, f, v, stride);
        if (SUCCEEDED(hr) && t == D3DPT_TRIANGLELIST && prims == 2) contact::light(dev, {lo, n, prims, idx, f, v, stride});
        if (ao && SUCCEEDED(hr) && t == D3DPT_TRIANGLELIST) motion::occlusion(dev, {lo, n, prims, idx, f, v, stride}, false);
        if (vectors.again()) frame::raw.DrawIndexedUP(dev, t, lo, n, prims, idx, f, v, stride);
        return hr;
    }
    // A half-size pixel's centre is exactly on the edge between full-size depth texels, so which one it reads is up to
    // the GPU's rounding. Move to the middle of one.
    BYTE q[256];
    UINT w = g_drawW, h = g_drawH;
    scaled::size(dev, w, h);
    memcpy(q, v, n * stride);
    for (UINT i = 0; i < n; i++) {
        auto p = reinterpret_cast<float*>(q + i * stride);
        p[2] += 0.5f / w;
        p[3] += 0.5f / h;
    }
    HRESULT hr = frame::raw.DrawIndexedUP(dev, t, lo, n, prims, idx, f, q, stride);
    if (ao && SUCCEEDED(hr)) {
        blurOcclusion(dev, lo, n, prims, idx, f, v, stride);
        motion::occlusion(dev, {lo, n, prims, idx, f, q, stride}, true);
    }
    return hr;
}

// Auto exposure reads one brightness pixel back every frame. The game rotates four targets so that the one it
// locks is three frames old, but DXVK makes any lock of a render target wait for the GPU to finish everything.
// Copy the pixel to system memory in the frame that draws it, and read that copy three frames later instead.
struct Brightness { IDirect3DSurface9 *target, *copy; } g_bright[16];
float g_brightness = 1;
bool g_brightLocked;

HRESULT __stdcall copyBrightness(IDirect3DDevice9* dev, IDirect3DSurface9* from, const RECT* a, IDirect3DSurface9* to, const RECT* b, D3DTEXTUREFILTERTYPE f) {
    HRESULT hr = dev->StretchRect(from, a, to, b, f);
    if (FAILED(hr)) return hr;
    for (auto& s : g_bright) {
        if (s.target && s.target != to) continue;
        if (!s.target && FAILED(dev->CreateOffscreenPlainSurface(1, 1, D3DFMT_R32F, D3DPOOL_SYSTEMMEM, &s.copy, nullptr))) break;
        s.target = to;
        if (FAILED(dev->GetRenderTargetData(to, s.copy))) {
            drop(s.copy);
            s.target = nullptr;
        }
        break;
    }
    return hr;
}

HRESULT __stdcall lockBrightness(IDirect3DSurface9* target, D3DLOCKED_RECT* out, const RECT* area, DWORD flags) {
    for (auto& s : g_bright) {
        if (s.target != target || !s.copy) continue;
        D3DLOCKED_RECT r;
        if (SUCCEEDED(s.copy->LockRect(&r, nullptr, D3DLOCK_READONLY | D3DLOCK_DONOTWAIT))) {
            g_brightness = *static_cast<float*>(r.pBits);
            s.copy->UnlockRect();
        } // otherwise the GPU is far behind: keep the last value
        out->Pitch = 4;
        out->pBits = &g_brightness;
        g_brightLocked = false;
        return D3D_OK;
    }
    HRESULT hr = target->LockRect(out, area, flags);
    g_brightLocked = SUCCEEDED(hr);
    return hr;
}

HRESULT __stdcall unlockBrightness(IDirect3DSurface9* target) { return g_brightLocked ? target->UnlockRect() : D3D_OK; }

bool callInstead(DWORD at, const void* to, const BYTE* was, size_t n, const char* what) {
    BYTE now[16];
    memset(now, 0x90, sizeof now);
    now[0] = 0xe8;
    DWORD rel = reinterpret_cast<DWORD>(to) - (at + 5);
    memcpy(now + 1, &rel, 4);
    return poke(at, now, was, n, what);
}

void patchBrightness() {
    const BYTE copyWas[] = {0x8b, 0x81, 0x88, 0, 0, 0, 0xff, 0xd0}, lockWas[] = {0x8b, 0x41, 0x34, 0xff, 0xd0}, unlockWas[] = {0x8b, 0x42, 0x38, 0xff, 0xd0};
    bool ok = callInstead(0x62e691, reinterpret_cast<void*>(copyBrightness), copyWas, 8, "brightness copy") &&
              callInstead(0x62e72d, reinterpret_cast<void*>(lockBrightness), lockWas, 5, "brightness lock") &&
              callInstead(0x62e754, reinterpret_cast<void*>(unlockBrightness), unlockWas, 5, "brightness unlock");
    logf("brightness without waiting: %s", ok ? "ok" : "INCOMPLETE");
}

void releaseEffects() {
    for (auto& s : g_bright) {
        drop(s.copy);
        s.target = nullptr;
    }
    drop(g_aoCopySurface);
    drop(g_aoCopy);
}

void hookDraws(IDirect3DDevice9* dev) {
    auto set = [&](auto& orig, int i, auto fn) { if (auto was = hookVtable(dev, i, fn)) orig = was; };
    set(o_DrawIndexed, 82, DrawIndexed);
    hookVtable(dev, 84, DrawIndexedUP); // the original is in frame::raw
}

// ---------------------------------------------------------------- Direct3D hooks

HRESULT(STDMETHODCALLTYPE* o_CreateDevice)(IDirect3D9*, UINT, D3DDEVTYPE, HWND, DWORD, D3DPRESENT_PARAMETERS*, IDirect3DDevice9**);
HRESULT(STDMETHODCALLTYPE* o_Reset)(IDirect3DDevice9*, D3DPRESENT_PARAMETERS*);
HRESULT(STDMETHODCALLTYPE* o_Present)(IDirect3DDevice9*, const RECT*, const RECT*, HWND, const RGNDATA*);
HRESULT(STDMETHODCALLTYPE* o_CreateTexture)(IDirect3DDevice9*, UINT, UINT, UINT, DWORD, D3DFORMAT, D3DPOOL, IDirect3DTexture9**, HANDLE*);
IDirect3D9* g_d3d;
UINT g_adapter;

// Fullscreen: use the display mode that best fits the frame rate instead of the fixed 60 Hz.
UINT pickRefresh(UINT w, UINT h, UINT asked) {
    if (cfg.fps && cfg.fps <= 60 && !cfg.between) return asked;
    UINT want = !cfg.fps ? 100000 : cfg.between ? std::max(cfg.fps, 60) * 2 - 1 : cfg.fps, best = 0; // 119.88 Hz counts as 119
    for (UINT i = 0, n = g_d3d->GetAdapterModeCount(g_adapter, D3DFMT_X8R8G8B8); i < n; i++) {
        D3DDISPLAYMODE m;
        if (FAILED(g_d3d->EnumAdapterModes(g_adapter, D3DFMT_X8R8G8B8, i, &m)) || m.Width != w || m.Height != h) continue;
        bool fits = m.RefreshRate >= want, bestFits = best >= want;
        if (!best || (fits && (!bestFits || m.RefreshRate < best)) || (!fits && !bestFits && m.RefreshRate > best))
            best = m.RefreshRate;
    }
    return best ? best : asked;
}

void beforeSwapChain(D3DPRESENT_PARAMETERS* p) {
    if (!g_realW) { // params hook didn't run
        g_realW = g_drawW = p->BackBufferWidth;
        g_realH = g_drawH = p->BackBufferHeight;
    }
    if (p->BackBufferWidth != g_drawW || p->BackBufferHeight != g_drawH) { // the window was resized
        g_realW = p->BackBufferWidth;
        g_realH = p->BackBufferHeight;
        g_drawW = lroundf(g_realW * cfg.scale);
        g_drawH = lroundf(g_realH * cfg.scale);
    }
    p->BackBufferWidth = g_realW;
    p->BackBufferHeight = g_realH;
    if (g_hdr) p->BackBufferFormat = hdr::backBuffer();
    UINT hz = p->FullScreen_RefreshRateInHz;
    if (!p->Windowed) p->FullScreen_RefreshRateInHz = hz = pickRefresh(g_realW, g_realH, hz);
    else {
        D3DDISPLAYMODE m;
        if (SUCCEEDED(g_d3d->GetAdapterDisplayMode(g_adapter, &m))) hz = m.RefreshRate;
    }
    g_vsyncHz = p->PresentationInterval != D3DPRESENT_INTERVAL_IMMEDIATE ? hz : 0;
    g_betweenHz = cfg.screenHz ? cfg.screenHz : g_vsyncHz;
    if (cfg.between && g_betweenHz < 118) logf("frame generation: off, it needs V-Sync and a screen of 120 Hz or more (%u)", g_betweenHz);
    logf("swap chain %ux%u %s %u Hz, interval %lx, limiter %s", g_realW, g_realH, p->Windowed ? "windowed" : "fullscreen",
         hz, p->PresentationInterval, !cfg.fps ? "off" : g_vsyncHz && g_vsyncHz <= UINT(cfg.fps) + 1 ? "V-Sync" : "own");
}

struct Sampler { DWORD min = D3DTEXF_POINT, mip = D3DTEXF_NONE; } g_samplers[16];

// Trilinear and bilinear-mipmapped surfaces become anisotropic. Samplers without mipmaps (shadow maps,
// post-processing, the HUD) keep what the game asked for.
HRESULT STDMETHODCALLTYPE SetSamplerState(IDirect3DDevice9* dev, DWORD i, D3DSAMPLERSTATETYPE t, DWORD v) {
    if (cfg.upscaler && t == D3DSAMP_MIPMAPLODBIAS && temporal::gameMipBias(dev, i, v)) return D3D_OK;
    if (cfg.aniso <= 1) return frame::raw.SetSamplerState(dev, i, t, v);
    if (t == D3DSAMP_MAXANISOTROPY) return D3D_OK;
    if (i < 16 && (t == D3DSAMP_MINFILTER || t == D3DSAMP_MIPFILTER)) {
        Sampler& s = g_samplers[i];
        (t == D3DSAMP_MINFILTER ? s.min : s.mip) = v;
        if (t == D3DSAMP_MIPFILTER) frame::raw.SetSamplerState(dev, i, t, v);
        bool af = s.mip != D3DTEXF_NONE && s.min >= D3DTEXF_LINEAR;
        return frame::raw.SetSamplerState(dev, i, D3DSAMP_MINFILTER, af ? DWORD(D3DTEXF_ANISOTROPIC) : s.min);
    }
    return frame::raw.SetSamplerState(dev, i, t, v);
}

void setupDevice(IDirect3DDevice9* dev, D3DFORMAT fmt) {
    frame::create(dev, fmt, g_drawW, g_drawH, g_realW, g_realH, frameWants());
    updateFit();
    float map[4] = {float(g_shadowSize), 1.f / g_shadowSize};
    dev->SetPixelShaderConstantF(220, map, 1);
    dev->SetPixelShaderConstantF(218, kAnywhere[0], 2);
    for (auto& s : g_samplers) s = Sampler();
    if (cfg.aniso > 1)
        for (DWORD i = 0; i < 16; i++) frame::raw.SetSamplerState(dev, i, D3DSAMP_MAXANISOTROPY, cfg.aniso);
}

void askScreen(IDirect3DDevice9* dev) {
    g_screen = hdr::ask(dev);
    if (!cfg.hdrPeak) cfg.levels.peak = g_screen.peak ? std::clamp(g_screen.peak, hdr::kPeakLeast, hdr::kPeakMost) : hdr::kPeakUsual;
}

// Whether the screen takes HDR can only be asked of a finished device, so a new one is made over with another back
// buffer before the game has anything on it. `p` is what it was made with.
void startHdr(IDirect3DDevice9* dev, D3DPRESENT_PARAMETERS* p) {
    askScreen(dev);
    if (!cfg.hdr) return;
    if (!g_screen.takes) {
        logf("HDR: %s isn't offered here (it needs DXVK, and on Linux a Proton with Wayland and HDR on)", hdr::scrgb() ? "scRGB" : "HDR10");
        return;
    }
    const D3DPRESENT_PARAMETERS was = *p;
    p->BackBufferFormat = hdr::backBuffer();
    const HRESULT hr = dev->Reset(p);
    g_hdr = SUCCEEDED(hr) && hdr::start(dev, cfg.levels);
    logf("HDR: %s %s (%08lx), peak %.0f nits%s, scene %.0f, interface %.0f", hdr::scrgb() ? "scRGB" : "HDR10", g_hdr ? "on" : "failed", hr, cfg.levels.peak,
         cfg.hdrPeak ? "" : g_screen.peak ? " (from the screen)" : " (the screen doesn't say)", cfg.levels.scene, cfg.levels.menus);
    if (g_hdr) return;
    cfg.hdr = false; // or the game's next reset would ask for it again
    *p = was;
    logf("reset %08lx", dev->Reset(p));
}

void freeShown();
HRESULT STDMETHODCALLTYPE Reset(IDirect3DDevice9* dev, D3DPRESENT_PARAMETERS* p) {
    D3DPRESENT_PARAMETERS mine = *p;
    const bool was = g_hdr;
    g_hdr = cfg.hdr && g_screen.takes; // the game's Display Options may have changed it
    beforeSwapChain(&mine);
    frame::release();
    motion::release();
    scaled::release();
    freeShown();
    releaseEffects();
    HRESULT hr = o_Reset(dev, &mine);
    logf("reset %08lx%s", hr, g_hdr == was ? "" : g_hdr ? ", HDR on" : ", HDR off");
    if (hr == D3DERR_INVALIDCALL && g_hdr) { // the back buffer itself may be refused: a normal picture then, not none
        D3DPRESENT_PARAMETERS plain = mine;
        plain.BackBufferFormat = p->BackBufferFormat;
        if (const HRESULT again = o_Reset(dev, &plain); SUCCEEDED(again)) {
            logf("HDR: %s refused", hdr::scrgb() ? "scRGB" : "HDR10");
            g_hdr = cfg.hdr = false;
            mine = plain;
            hr = again;
        }
    }
    if (SUCCEEDED(hr) && g_hdr && !hdr::start(dev, cfg.levels)) {
        logf("HDR: refused");
        g_hdr = cfg.hdr = false;
        mine.BackBufferFormat = p->BackBufferFormat;
        hr = o_Reset(dev, &mine);
    }
    if (SUCCEEDED(hr) && was && !g_hdr) hdr::stop(dev);
    if (SUCCEEDED(hr)) setupDevice(dev, mine.BackBufferFormat);
    return hr;
}

void debugFrame(IDirect3DDevice9* dev, IDirect3DSurface9* back);

// ---- The game's Display Options (display_page.h)

IDirect3DDevice9* g_shown; // the game's device, as of the last Present

bool hdrOffered() { return g_screen.takes; }
display_page::Settings displayNow() {
    if (g_shown) askScreen(g_shown); // it may have been switched to HDR, or the window moved to another screen
    return {cfg.hdr && g_screen.takes, cfg.view == 1, cfg.levels};
}
void displayApply(const display_page::Settings& s) {
    const float peak = cfg.levels.peak;
    cfg.levels = s.levels;
    if (cfg.view < 2) cfg.view = s.view;
    if (g_hdr && s.levels.peak != peak && g_shown) hdr::start(g_shown, cfg.levels);
    if (s.hdr == g_hdr) {
        if (g_screen.takes) cfg.hdr = s.hdr;
        return;
    }
    cfg.hdr = s.hdr;
    // As when its window is resized: after this frame the game makes its device over, at the size it has now (0x4434b0).
    const auto size = reinterpret_cast<const DWORD*>(0xe9901c);
    reinterpret_cast<DWORD*>(0xe99014)[0] = size[0];
    reinterpret_cast<DWORD*>(0xe99014)[1] = size[1];
    *reinterpret_cast<DWORD*>(0xe9a8fc) = 1;
}
// Into the ini, whose comments and other lines stay.
void displayKeep(const display_page::Settings& s, const display_page::Settings& was) {
    std::string text;
    FILE* f = _wfopen(g_ini, L"rb");
    if (f) {
        char b[4096];
        for (size_t n; (n = fread(b, 1, sizeof b, f)) > 0;) text.append(b, n);
        const bool bad = ferror(f);
        fclose(f);
        if (bad) return logf("settings: can't read the ini");
    } else if (GetFileAttributesW(g_ini) != INVALID_FILE_ATTRIBUTES) return logf("settings: can't open the ini");
    const std::string old = text;
    const auto put = [&](const char* key, int now, int before) {
        if (now != before) text = tl::setIniValue(text, "HDR", key, std::to_string(now));
    };
    if (g_screen.takes) put("Enabled", s.hdr, was.hdr);
    if (s.levels.peak != was.levels.peak) cfg.hdrPeak = int(s.levels.peak);
    put("Peak", int(s.levels.peak), int(was.levels.peak));
    put("Scene", int(s.levels.scene), int(was.levels.scene));
    put("Interface", int(s.levels.menus), int(was.levels.menus));
    if (text == old) return;
    // Beside it first, so that a full disk can't leave half a file.
    const std::wstring fresh = std::wstring(g_ini) + L".new";
    f = _wfopen(fresh.c_str(), L"wb");
    bool ok = f && fwrite(text.data(), 1, text.size(), f) == text.size();
    if (f) ok &= fclose(f) == 0;
    ok = ok && MoveFileExW(fresh.c_str(), g_ini, MOVEFILE_REPLACE_EXISTING);
    if (!ok && f) DeleteFileW(fresh.c_str());
    logf("settings: %s", ok ? "saved" : "couldn't be saved");
}

// Frame generation, evenly spaced by the screen itself: with V-Sync every picture takes the next refresh, so the one in
// between is shown first, for half of the refreshes a frame lasts, and then the real one. With HDR all of them are HDR10,
// also where the screen gets scRGB: Nvidia's doesn't take that.
struct Shown { frame::Picture now, bare, between; UINT w, h; bool hdr; } g_shownTwice; // bare: without the interface, which mustn't be moved along with the road
void freeShown() { g_shownTwice.now.free(); g_shownTwice.bare.free(); g_shownTwice.between.free(); g_shownTwice = {}; }

IDirect3DSurface9* finishedPicture(IDirect3DDevice9* dev) { // where the last pass goes instead of the back buffer, or null
    if (!cfg.between || g_betweenHz < 118 || !upscale::ready() || !frame::backBuffer()) return nullptr;
    Shown& s = g_shownTwice;
    if (!s.now.surface || s.w != g_realW || s.h != g_realH || s.hdr != g_hdr) {
        freeShown();
        const D3DFORMAT f = g_hdr ? D3DFMT_A2R10G10B10 : D3DFMT_A8R8G8B8;
        const HRESULT x = s.now.make(dev, g_realW, g_realH, f), y = s.between.make(dev, g_realW, g_realH, f), z = s.bare.make(dev, g_realW, g_realH, f);
        logf("frame generation: pictures %08lx %08lx %08lx, screen %u Hz", x, y, z, g_betweenHz);
        s.w = g_realW, s.h = g_realH, s.hdr = g_hdr;
        if (FAILED(x) || FAILED(y) || FAILED(z)) cfg.between = 0;
    }
    return cfg.between ? s.now.surface : nullptr;
}

// For how many of the screen's refreshes the picture in between shows: half of those a frame lasts, going by the last ones.
int betweenRefreshes() {
    static LARGE_INTEGER last;
    static float lasts = 1 / 60.f; // seconds
    LARGE_INTEGER now;
    QueryPerformanceCounter(&now);
    const float s = float(double(now.QuadPart - last.QuadPart) / g_freq.QuadPart);
    last = now;
    if (s < 0.1f) lasts += (s - lasts) * 0.1f;
    return std::max(1, int(lasts * g_betweenHz / 2 + 0.25f));
}

void toScreen(IDirect3DDevice9* dev, const frame::Picture& from) {
    IDirect3DSurface9* back = nullptr;
    if (FAILED(frame::raw.GetBackBuffer(dev, 0, 0, D3DBACKBUFFER_TYPE_MONO, &back))) return;
    if (g_hdr && hdr::scrgb()) frame::toScrgb(dev, from.texture, back);
    else dev->StretchRect(from.surface, nullptr, back, nullptr, D3DTEXF_NONE);
    drop(back);
}

// FSR or DLSS failed or ended (upscale.cpp logged why). From here on the patch is as with Upscaler=0: the helper is
// gone, the game's FXAA and mip bias are back, and the motion vectors stop unless something else asked for them.
void fallBack(IDirect3DDevice9* dev) {
    if (cfg.upscaler) logf("anti-aliasing: %s is NOT running: %s. The game's own is used from now on", kMethodNames[cfg.upscaler], upscale::why());
    if (cfg.between) logf("frame generation: %s is NOT running: %s", kMethodNames[cfg.between], upscale::why());
    upscale::want(upscale::Method::None, upscale::Method::None);
    cfg.upscaler = cfg.between = 0;
    if (cfg.motionForUpscaler) {
        motion::putAway(dev);
        motion::want(false);
        cfg.motion = 0;
    }
    temporal::want(cfg.temporal && motion::on());
    temporal::mipBias(dev, false);
    scaled::frame(false);
}

HRESULT STDMETHODCALLTYPE Present(IDirect3DDevice9* dev, const RECT* a, const RECT* b, HWND w, const RGNDATA* d) {
    IDirect3DSurface9* back = nullptr;
    if (frame::backBuffer() || g_movie.right || cfg.trace || cfg.shotEvery) frame::raw.GetBackBuffer(dev, 0, 0, D3DBACKBUFFER_TYPE_MONO, &back);
    if (g_movie.right && back) blackBars(dev, frame::backBuffer() ? frame::backBuffer() : back);
    g_shown = dev;
    const display_page::Place square = display_page::choosingPeak();
    cfg.levels.test = !g_hdr || square == display_page::Place::No ? 0 : square == display_page::Place::Above ? 0.34f : 0.73f;
    IDirect3DSurface9* const finished = finishedPicture(dev);
    const bool bare = back && frame::lastPass(dev, finished ? finished : back, finished ? g_shownTwice.bare.surface : nullptr, g_hdr && hdr::scrgb() && !finished);
    if (finished) toScreen(dev, g_shownTwice.now);
    if (back) debugFrame(dev, back);
    drop(back);
    const bool twice = upscale::between(dev, bare ? g_shownTwice.now.texture : nullptr, g_shownTwice.bare.texture, g_shownTwice.between.texture);
    if (cfg.motion == 2) {
        motion::putAway(dev);
        motion::want(*reinterpret_cast<const DWORD*>(0xbc0d54) / 64 % 2);
        if (cfg.temporal) temporal::want(motion::on());
    }
    wheels::nextFrame();
    if (cfg.wheelsInTurn) wheels::want(*reinterpret_cast<const DWORD*>(0xbc0d54) / cfg.wheelsInTurn % 2);
    if (upscale::active()) {
        upscale::update(dev, scaled::of(g_drawW), scaled::of(g_drawH), g_drawW, g_drawH, {g_realW, g_realH, g_hdr, cfg.levels.peak});
        if (upscale::gaveUp())
            fallBack(dev);
        else
            temporal::want(motion::on() && upscale::ready());
        scaled::frame(temporal::on() && upscale::ready());
    }
    if (cfg.ownParticles == 2) contact::leaveOut(cfg.ownContact, *reinterpret_cast<const DWORD*>(0xbc0d54) / 64 % 2);
    motion::markShadows(cfg.smoothShadows && !cfg.ownContact && upscale::generates());
    particles::want(upscale::generates());
    overlay::want(upscale::generates());
    if (!g_unpatched) {
        pads::update(logf);
        controls::update();
        if (cfg.padIcons) pad_icons::update();
        checkOnline();
    }
    useRealFrameTime();
    limitFrameRate();
    if (twice) {
        for (int i = betweenRefreshes(); i > 0; i--) {
            toScreen(dev, g_shownTwice.between);
            o_Present(dev, a, b, w, d);
        }
        toScreen(dev, g_shownTwice.now);
    }
    const HRESULT hr = o_Present(dev, a, b, w, d);
    frame::want(dev, frameWants()); // nothing to do unless something was changed
    return hr;
}

HRESULT STDMETHODCALLTYPE CreateTexture(IDirect3DDevice9* dev, UINT w, UINT h, UINT l, DWORD u, D3DFORMAT f, D3DPOOL p,
                                        IDirect3DTexture9** t, HANDLE* s) {
    if (cfg.trace && (u & (D3DUSAGE_RENDERTARGET | D3DUSAGE_DEPTHSTENCIL)))
        logf("target %4ux%-4u levels %u usage %lx format %u (%.4s)", w, h, l, u, f, f > 255 ? (char*)&f : "");
    const HRESULT hr = o_CreateTexture(dev, w, h, l, u, f, p, t, s);
    if (SUCCEEDED(hr) && scaled::share() != 1) scaled::created(*t, u);
    if (cfg.padIcons && SUCCEEDED(hr)) pad_icons::created(*t, w, h, f, p);
    return hr;
}

HRESULT STDMETHODCALLTYPE SetTexture(IDirect3DDevice9* dev, DWORD stage, IDirect3DBaseTexture9* t) {
    return frame::raw.SetTexture(dev, stage, scaled::pick(stage, pad_icons::pick(dev, t)));
}

HRESULT STDMETHODCALLTYPE CreateDevice(IDirect3D9* d3d, UINT ad, D3DDEVTYPE t, HWND w, DWORD fl, D3DPRESENT_PARAMETERS* p,
                                       IDirect3DDevice9** out) {
    if (!p || p->BackBufferWidth <= 1) return o_CreateDevice(d3d, ad, t, w, fl, p, out);
    g_d3d = d3d;
    hdr::unlock(d3d);
    g_adapter = ad;
    D3DPRESENT_PARAMETERS mine = *p;
    beforeSwapChain(&mine);
    HRESULT hr = o_CreateDevice(d3d, ad, t, w, fl, &mine, out);
    logf("device %08lx", hr);
    g_reached = Reached::Device;
    if (FAILED(hr)) return hr;
    IDirect3DDevice9* dev = *out;
    startHdr(dev, &mine);
    auto set = [&](auto& orig, int i, auto fn) { if (auto was = hookVtable(dev, i, fn)) orig = was; };
    frame::attach(dev, [](void** at, void* to) { poke(reinterpret_cast<DWORD>(at), &to, nullptr, 4, "vtable"); }, logf);
    if (cfg.motion || cfg.wheelBlur) motion::attach(dev, [](void** at, void* to) { poke(reinterpret_cast<DWORD>(at), &to, nullptr, 4, "vtable"); });
    const bool smaller = scaled::share() != 1;
    if (smaller) scaled::attach(dev, {[](void** at, void* to) { poke(reinterpret_cast<DWORD>(at), &to, nullptr, 4, "vtable"); }}, logf);
    hookDraws(dev);
    set(o_Reset, 16, Reset);
    set(o_Present, 17, Present);
    if (cfg.aniso > 1 || cfg.upscaler) hookVtable(dev, 69, SetSamplerState);
    if (cfg.trace || cfg.padIcons || smaller) set(o_CreateTexture, 23, CreateTexture);
    if (cfg.padIcons || smaller) hookVtable(dev, 65, SetTexture);
    setupDevice(dev, mine.BackBufferFormat);
    return hr;
}

decltype(&Direct3DCreate9) o_Direct3DCreate9;
IDirect3D9* WINAPI hkDirect3DCreate9(UINT v) {
    IDirect3D9* d = o_Direct3DCreate9(v);
    static bool said;
    if (!said || !d) logf("Direct3D 9 %s", d ? "made" : "can't be made: the graphics driver may be too old for DXVK");
    said = true;
    if (d && !g_unpatched)
        if (auto was = hookVtable(d, 16, CreateDevice)) o_CreateDevice = was;
    return d;
}

// ---------------------------------------------------------------- model detail

// A model lists sizes on screen and the detail level for each. Below the smallest it isn't drawn at all.
struct DetailRange { float from, to; int level; };

int pickLevel(const BYTE* cmd, float size) {
    int n = *reinterpret_cast<const WORD*>(cmd + 6), top = -1;
    auto r = reinterpret_cast<const DetailRange*>(cmd + 0xc);
    for (int i = 0; i < n; i++)
        if (top < 0 || r[i].to > r[top].to) top = i;
    if (top < 0) return -1;
    if (cfg.detail == 0) return r[top].level;
    size *= cfg.detail;
    if (size >= r[top].to && size < r[top].to * cfg.detail) return r[top].level; // pushed past the end by us
    for (int i = 0; i < n; i++)
        if (r[i].from <= size && size < r[i].to) return r[i].level;
    return -1;
}

long g_picks, g_raised;
int __stdcall pickDetail(const BYTE* cmd, float size) {
    int level = pickLevel(cmd, size);
    if (cfg.trace) {
        int stock = -1, n = *reinterpret_cast<const WORD*>(cmd + 6);
        auto r = reinterpret_cast<const DetailRange*>(cmd + 0xc);
        for (int i = 0; i < n && stock < 0; i++)
            if (r[i].from <= size && size < r[i].to) stock = r[i].level;
        InterlockedIncrement(&g_picks);
        if (stock != level) InterlockedIncrement(&g_raised);
    }
    return level;
}

void patchDetail() {
    if (cfg.detail == 1) return;
    const BYTE was[] = {0xc7, 0x44, 0x24, 0x0c, 0xff, 0xff, 0xff, 0xff, 0xd9, 0x5c, 0x24, 0x48, 0x66, 0x3b, 0xd8, 0x73, 0x41, 0xd9};
    // push ecx / push eax / fstp [esp] / push edi / call pickDetail / pop ecx / mov [esp+c], eax / jmp 42395e
    BYTE now[] = {0x51, 0x50, 0xd9, 0x1c, 0x24, 0x57, 0xe8, 0, 0, 0, 0, 0x59, 0x89, 0x44, 0x24, 0x0c, 0xeb, 0x40};
    DWORD rel = reinterpret_cast<DWORD>(pickDetail) - (0x42390c + 11);
    memcpy(now + 7, &rel, 4);
    logf("model detail: %s", poke(0x42390c, now, was, sizeof now, "model detail") ? "ok" : "off");
}

// ---------------------------------------------------------------- debug aids

void debugFrame(IDirect3DDevice9* dev, IDirect3DSurface9* back) {
    static LARGE_INTEGER start, lastShot;
    static int frames, shots;
    LARGE_INTEGER now;
    QueryPerformanceCounter(&now);
    if (!start.QuadPart) start = lastShot = now;
    frames++;
    double t = double(now.QuadPart - start.QuadPart) / g_freq.QuadPart;
    if (cfg.trace && t >= 5) {
        logf("fps %.2f, detail %ld of %ld raised", frames / t, g_raised, g_picks);
        if (g_sunAsked) logf("sun: %d of %d answers late", g_sunLate, g_sunAsked);
        if (motion::on()) {
            const motion::Counts c = motion::counts();
            const double n = frames;
            logf("motion, per frame: %.1f views, %.0f draws, %.0f not marked, %.1f refused | parts: %.0f still, %.1f moved, %.2f with their entity, %.2f new | "
                 "animated %.1f, %.2f new | many at once %.1f, no room %.1f, another camera %.1f, water %.1f, late %.0f, again %.0f: particles %.1f, not placed %.1f; not halfway %.1f, no shader %.1f", c.views / n, c.draws / n, c.masked / n, c.refused / n,
                 c.still / n, c.moved / n, c.byEntity / n, c.none / n, c.skinned / n, c.skinnedNone / n, c.instanced / n, c.full / n, c.otherCamera / n, c.water / n, c.late / n,
                 c.layered / n, c.placed / n, c.notPlaced / n, c.notHalfway / n, c.notLayered / n);
            if (const scaled::Counts s = scaled::counts(); s.scenes) logf("upscaled, per frame: %.1f scenes, %d in all without FSR or DLSS", s.scenes / n, s.plain);
            const particles::Counts p = particles::counts();
            if (p.sets) logf("particles, per frame: %.1f sets, %.0f of them, %.1f not born yet; %lu sets not as expected", p.sets / n, p.drawn / n, p.unborn / n, p.differs);
        }
        if (const wheels::Counts c = wheels::counts(); c.seen) logf("wheels, per frame: %.1f seen, %.1f blurred; %lu not measured", double(c.seen) / frames, double(c.blurred) / frames, c.unmeasured);
        g_raised = g_picks = g_sunAsked = g_sunLate = 0;
        frames = 0;
        start = now;
    }
    static LARGE_INTEGER lastSim;
    if (cfg.trace && now.QuadPart - lastSim.QuadPart > g_freq.QuadPart / 4) {
        lastSim = now;
        DWORD race = *reinterpret_cast<DWORD*>(0xbd07a0), list = *reinterpret_cast<DWORD*>(0xbce920);
        void* car = list && *reinterpret_cast<int*>(0xbce924) > 0 ? **reinterpret_cast<void***>(0xbce920) : nullptr;
        if (race && car) {
            using Pos = float*(__thiscall*)(void*);
            using Vel = float*(__thiscall*)(void*, float*);
            alignas(16) float v[4];
            float* p = reinterpret_cast<Pos>(0x6b73e0)(car);
            reinterpret_cast<Vel>(0x6b75a0)(car, v);
            logf("sim real %.3f game %.3f played %.3f pos %.2f %.2f %.2f speed %.3f", double(now.QuadPart) / g_freq.QuadPart, g_simTime,
                 *reinterpret_cast<float*>(race + 0x1de0), p[0], p[1], p[2], sqrtf(v[0] * v[0] + v[1] * v[1] + v[2] * v[2]));
            char line[400];
            int at = 0, n = *reinterpret_cast<int*>(0xbce924);
            for (int k = 0; k < n && k < 10; k++) {
                void* c = (*reinterpret_cast<void***>(0xbce920))[k];
                if (!c) continue;
                float* q = reinterpret_cast<Pos>(0x6b73e0)(c);
                at += snprintf(line + at, sizeof line - at, " %.1f,%.1f,%.1f,%d", q[0], q[1], q[2], *reinterpret_cast<int*>(static_cast<char*>(c) + 0xc148));
            }
            logf("cars%s", line);
        }
    }
    static const int shotFrom = iniInt(L"Debug", L"ScreenshotFrom", 0);
    // ScreenshotEvery=-1: only when something sets this event.
    static const HANDLE asked = cfg.shotEvery < 0 ? CreateEventW(nullptr, FALSE, FALSE, L"Local\\TransformedFixShot") : nullptr;
    if (asked ? WaitForSingleObject(asked, 0) == WAIT_OBJECT_0
              : cfg.shotEvery > 0 && t * 1000 >= shotFrom && now.QuadPart - lastShot.QuadPart > cfg.shotEvery * g_freq.QuadPart / 1000) {
        lastShot = now;
        using Save = HRESULT(WINAPI*)(LPCWSTR, DWORD, IDirect3DSurface9*, const PALETTEENTRY*, const RECT*);
        static auto save = reinterpret_cast<Save>(GetProcAddress(GetModuleHandleW(L"d3dx9_43.dll"), "D3DXSaveSurfaceToFileW"));
        wchar_t f[MAX_PATH + 32];
        swprintf(f, MAX_PATH + 32, L"%lsshot%04d.bmp", g_dir, shots++);
        IDirect3DSurface9* plain = g_hdr ? frame::plainPicture(dev) : back;
        if (save && plain) save(f, 0, plain, nullptr, nullptr);
    }
}

// ---------------------------------------------------------------- shadow distance

// The game draws its shadows in up to three maps, one behind the other, and nothing past the last has any. Each track
// sets where they end, about 10, 35 and 200 units from the camera. Runs after the game copies the track's numbers.
extern "C" void __cdecl shadowRanges(BYTE* task, float* track) {
    float &light = *reinterpret_cast<float*>(task + 0x46c), *ends = reinterpret_cast<float*>(task + 0x424);
    light = track[0x40 / 4];
    int &maps = *reinterpret_cast<int*>(task + 0x418), slots = *reinterpret_cast<int*>(task + 0x41c);
    bool even = *reinterpret_cast<int*>(task + 0x480); // spaced by the game up to one distance, over every slot
    if (maps < 1 || maps > 4) return;
    float &last = even ? *reinterpret_cast<float*>(task + 0x468) : ends[maps - 1], far_ = float(cfg.shadowFar);
    if (even) maps = slots;
    if (!(last > 0) || last >= far_ || last >= 1000) return; // menus have their own, up to 1200
    if (even) last = far_;
    else if (maps == 3 && slots == 4) {
        // The first two maps stay as the track has them. The third and the extra one share the rest in equal ratios.
        ends[2] = sqrtf(ends[1] * far_);
        ends[3] = far_;
        maps = 4;
        // The smallest thing that casts a shadow, per map: the game's 7 and 14 drop whole trees and huts from the far ones.
        ends[6] = 3.5f;
        ends[7] = 7;
    } else {
        if (maps > 2) ends[maps - 2] *= sqrtf(far_ / last);
        last = far_;
    }
    // The light has to stand back far enough to see everything the last map covers.
    if (light < far_ * 2) light = far_ * 2;
    // Each map blends into the next over the outer half of its reach instead of a fifth. The game copies this next.
    if (track[0x44 / 4] > 0.5f) track[0x44 / 4] = 0.5f;
}

extern "C" __attribute__((naked)) void shadowRangesHook() {
    asm("pushal; pushl %edi; pushl %esi; call _shadowRanges; addl $8, %esp; popal; ret");
}

void patchShadowDistance() {
    if (cfg.shadowFar <= 0) return;
    const BYTE was[] = {0xd9, 0x47, 0x40, 0xd9, 0x5c, 0x24, 0x34, 0xd9, 0x44, 0x24, 0x34, 0xd9, 0x9e, 0x6c, 0x04, 0, 0};
    BYTE now[sizeof was];
    memset(now, 0x90, sizeof now);
    now[0] = 0xe8;
    DWORD rel = reinterpret_cast<DWORD>(shadowRangesHook) - (0x54aac9 + 5);
    memcpy(now + 1, &rel, 4);
    if (poke(0x54aac9, now, was, sizeof was, "shadow distance")) {
        // The game has room for a fourth map but only ever asks for three.
        int four = 4, three = 3;
        bool more = poke(0x55b447, &four, &three, 4, "fourth shadow map");
        logf("shadow distance %d, %d maps", cfg.shadowFar, more ? 4 : 3);
    }
}

// ---------------------------------------------------------------- startup

bool patchAnimations() {
    if (iniInt(L"Debug", L"OwnAnimation", 0)) return true;
    auto jump = [](BYTE* from, DWORD to) {
        from[0] = 0xe9;
        *reinterpret_cast<DWORD*>(from + 1) = to - reinterpret_cast<DWORD>(from + 5);
    };
    auto code = static_cast<BYTE*>(VirtualAlloc(nullptr, 128, MEM_COMMIT | MEM_RESERVE, PAGE_EXECUTE_READWRITE));
    if (!code) return false;
    // The game's own player, with its first instructions moved out of the way of the jump.
    const BYTE stepWas[] = {0x83, 0xec, 0x10, 0x53, 0x56};
    memcpy(code, stepWas, 5);
    jump(code + 5, 0x495155);
    o_StepAnimation = reinterpret_cast<decltype(o_StepAnimation)>(code);
    // The two that find a value for a time, for simple and curved motion. Before each: time = heldTime(track, time, size).
    // pushad / push size / push [time] / push track / call heldTime / add esp, 12 / fstp [time] / popad / moved code / jmp
    const BYTE findWas[] = {0x55, 0x8b, 0xec, 0x83, 0xe4, 0xf8};
    auto hold = [&](BYTE* to, DWORD at, bool curved) {
        // Simple: eax = track, [esp+4] = time. Curved: [esp+4] = track, [esp+8] = time.
        BYTE time = curved ? 0x28 : 0x24, *p = to;
        for (BYTE b : {BYTE(0x60), BYTE(0x6a), BYTE(curved ? 0x38 : 0x28), BYTE(0xff), BYTE(0x74), BYTE(0x24), BYTE(time + 4)}) *p++ = b;
        if (curved) for (BYTE b : {BYTE(0xff), BYTE(0x74), BYTE(0x24), BYTE(0x24 + 8)}) *p++ = b;
        else *p++ = 0x50;
        *p++ = 0xe8;
        *reinterpret_cast<DWORD*>(p) = reinterpret_cast<DWORD>(heldTime) - reinterpret_cast<DWORD>(p + 4);
        p += 4;
        for (BYTE b : {BYTE(0x83), BYTE(0xc4), BYTE(12), BYTE(0xd9), BYTE(0x5c), BYTE(0x24), time, BYTE(0x61)}) *p++ = b;
        memcpy(p, findWas, 6);
        jump(p + 6, at + 6);
        BYTE now[6] = {0xe9, 0, 0, 0, 0, 0x90};
        *reinterpret_cast<DWORD*>(now + 1) = reinterpret_cast<DWORD>(to) - (at + 5);
        return poke(at, now, findWas, 6, "animation cuts");
    };
    BYTE stepNow[5] = {0xe9};
    *reinterpret_cast<DWORD*>(stepNow + 1) = reinterpret_cast<DWORD>(stepAnimation) - (0x495150 + 5);
    // Which pair of keys a time falls between: a time on a key belongs to the pair it starts.
    const BYTE jbe[] = {0x76}, jb[] = {0x72}, jae[] = {0x73}, ja[] = {0x77}, jbeFar[] = {0x0f, 0x86}, jbFar[] = {0x0f, 0x82};
    return poke(0x499545, jb, jbe, 1, "animation keys") && poke(0x498f70, jb, jbe, 1, "animation keys") &&
           poke(0x498fb5, ja, jae, 1, "animation keys") && poke(0x498fd1, jbFar, jbeFar, 2, "animation keys") &&
           hold(code + 16, 0x499440, false) && hold(code + 64, 0x498ef0, true) &&
           poke(0x495150, stepNow, stepWas, 5, "animation step");
}

void patchCode() {
    static bool done;
    if (done) return;
    done = true;
    // Online play first (block_online.h): if it can't be blocked, nothing at all is patched.
    if (!online::block()) {
        logf("online play: unexpected code, so the game is left unpatched");
        for (const online::Site& site : online::kSites) {
            char hex[16 * 3 + 1] = "";
            for (unsigned i = 0; i < site.n; i++)
                sprintf(hex + i * 3, "%02x ", reinterpret_cast<const BYTE*>(site.at)[i]);
            logf("  %08lx: %s", site.at, hex);
        }
        g_unpatched = true;
        return;
    }
    logf("online play: blocked at start");
    g_reached = Reached::Settings;
    g_step = 1.0f / (cfg.fps ? cfg.fps : 240);
    bool ok = redirect(0x443d35, 0x1ddc, 0xab4288, &g_noWait, "limiter 1") &
              redirect(0x443dd1, 0x1ddc, 0xab4288, &g_noWait, "limiter 2") &
              hookCall(0x52ac1c, 0x4304d0, reinterpret_cast<void*>(stepWorld), "physics step") &
              redirect(0x7654c0, 0x05d9, 0xab3ba0, &g_step, "paused camera");
    // Setting up a car simulates it in steps of 1/60 s to build its acceleration table, with
    // round(frame time * 60) steps a turn. That is 0 above 120 fps, which leaves the table empty. Always 1.
    const BYTE stepWas[] = {0x8b, 0x4c, 0x24, 0x14}, stepNow[] = {0x89, 0xd9, 0x66, 0x90}; // mov ecx, ebx (= 1)
    ok &= poke(0x6bca08, stepNow, stepWas, 4, "acceleration table");
    // fld [eax+1de0] / fadd [esp+10] / fstp [eax+1de0]  ->  push [esp+10] / push eax / call addPlayTime
    const BYTE addWas[] = {0xd9, 0x80, 0xe0, 0x1d, 0, 0, 0xd8, 0x44, 0x24, 0x10, 0xd9, 0x98, 0xe0, 0x1d, 0, 0};
    BYTE addNow[] = {0xff, 0x74, 0x24, 0x10, 0x50, 0xe8, 0, 0, 0, 0, 0x90, 0x90, 0x90, 0x90, 0x90, 0x90};
    DWORD rel = reinterpret_cast<DWORD>(addPlayTime) - (0x6aae59 + 10);
    memcpy(addNow + 6, &rel, 4);
    ok &= poke(0x6aae59, addNow, addWas, 16, "play time");
    if (!iniInt(L"Debug", L"OwnHandling", 0)) {
        // fld [edx+3e8] / fdiv 60  ->  fldz: no loss, planeStep does it
        const BYTE lossWas[] = {0xd9, 0x82, 0xe8, 0x03, 0, 0, 0xdc, 0x35, 0x90, 0x42, 0xab, 0};
        const BYTE lossNow[] = {0xd9, 0xee, 0x66, 0x90, 0x66, 0x90, 0x66, 0x90, 0x66, 0x90, 0x66, 0x90};
        const DWORD ownStep = 0x4abcb0, ourStep = reinterpret_cast<DWORD>(planeStep);
        const DWORD ownForces = 0x4aa020, ourForces = reinterpret_cast<DWORD>(planeForces);
        ok &= poke(0xab0e14, &ourForces, &ownForces, 4, "plane steering") &&
              poke(0xab0e28, &ourStep, &ownStep, 4, "plane steering") && poke(0x4abcf5, lossNow, lossWas, 12, "plane steering");
        // fldz / fcom [esi+d0]  ->  call driftSpringHook
        const BYTE springWas[] = {0xd9, 0xee, 0xd8, 0x96, 0xd0, 0, 0, 0};
        BYTE springNow[] = {0xe8, 0, 0, 0, 0, 0x90, 0x90, 0x90};
        rel = reinterpret_cast<DWORD>(driftSpringHook) - (0x4a8fe7 + 5);
        memcpy(springNow + 1, &rel, 4);
        ok &= poke(0x4a8fe7, springNow, springWas, 8, "boat drift");
        ok &= redirect(0x7d4c75, 0x05d9, 0xb90db0, &g_assistRamps[0].now, "flight assist") &
              redirect(0x7d589b, 0x05d9, 0xb90db4, &g_assistRamps[1].now, "flight assist") &
              redirect(0x7d5940, 0x05d9, 0xb90db4, &g_assistRamps[1].now, "flight assist") &
              redirect(0x7d58b2, 0x05d9, 0xb90db8, &g_assistRamps[2].now, "flight assist") &
              redirect(0x7d5948, 0x05d9, 0xb90db8, &g_assistRamps[2].now, "flight assist");
    }
    ok &= patchAnimations();
    g_ratePatched = ok;
    logf("frame rate %d: %s", cfg.fps, ok ? "ok" : "INCOMPLETE");

    detour(0x558b90, reinterpret_cast<void*>(fillDeviceParams), {0x8b, 0x15, 0x28, 0x3e, 0xbc}, "render scale");

    if (cfg.shadowSize > 1024) {
        int size = cfg.shadowSize >= 4096 ? 4096 : 2048, was = 1024;
        if (poke(0x55b43f, &size, &was, 4, "shadow map size")) logf("shadow maps %d", g_shadowSize = size);
    }
    patchShadowDistance();
    if (cfg.highDetail) {
        // Two or more players normally force the low-detail track; leave that to the model detail setting.
        const BYTE was[] = {0x7f, 0x0c}, now[] = {0x90, 0x90};
        if (poke(0x72c12f, now, was, 2, "split-screen detail")) logf("split-screen: full detail track");
    }
    patchAspect();
    patchSplitScreen();
    patchDetail();
    if (cfg.trackDecals) {
        // Track objects are created hidden, and shown when their group is switched on. Decals are created visible, so
        // those of a later lap's group (Rogue's Landing's scorch marks) show from the start. Leave their mask at 0 too.
        // mov edx, 4000003f / cmp [eax+8], edx / je -> jmp
        const BYTE was[] = {0xba, 0x3f, 0, 0, 0x40, 0x39, 0x50, 0x08, 0x74, 0x03};
        const BYTE now[] = {0xba, 0x3f, 0, 0, 0x40, 0x39, 0x50, 0x08, 0xeb, 0x03};
        if (poke(0x53bc3c, now, was, 10, "track decals")) logf("track decals: ok");
    }
    logf("players' controllers: %s", pads::install(hookCall, logf) ? "ok" : "INCOMPLETE");
    logf("skipping the intro: %s, %s", std::string(tl::skipIntroName(cfg.skipIntro)).c_str(),
         intro::install(intro::Skip(cfg.skipIntro), {poke, hookCall, redirect}, logf, cfg.trace) ? "ok" : "INCOMPLETE");
    if (iniInt(L"Input", L"SteamInput", 0)) {
        const int gyro = std::max(tl::gyroFromName(iniWord(L"Input", L"Gyro")), 0);
        const bool ok = controls::install({poke, hookCall}, controls::Gyro(gyro), (std::wstring(g_dir) + L"TransformedPatch\\SteamInput").c_str(), logf, cfg.trace);
        logf("controls: gyro %s, %s", std::string(tl::gyroName(gyro)).c_str(), ok ? "ok" : "INCOMPLETE");
    }
    if (!iniInt(L"Debug", L"OwnMenus", 0)) logf("display options: %s", display_page::install({hdrOffered, displayNow, displayApply, displayKeep}, poke) ? "ok" : "unexpected code, left out");
    if (!iniInt(L"Debug", L"OwnBrightness", 0)) patchBrightness();
    const bool smooths = cfg.temporal || cfg.upscaler || cfg.between;
    const bool follows = (cfg.motion || cfg.wheelBlur) && motion::install({poke, hookCall}, logf), camera = follows && (smooths || cfg.wheelBlur) && temporal::install({poke, hookCall}, logf);
    motion::want(cfg.motion && follows);
    if (cfg.wheelBlur) logf("wheel blur: %s", camera && wheels::install({poke, hookCall}, logf) ? "ok" : "INCOMPLETE");
    if (smooths && camera) {
        temporal::want(cfg.temporal && !cfg.upscaler && !cfg.between);
        upscale::install((std::wstring(g_dir) + L"upscalers").c_str(), logf);
        upscale::preset(dlssPreset());
        upscale::fsrVersion(cfg.fsr);
        upscale::onTrial(trial_note::put);
        upscale::debugPicture(iniInt(L"Debug", L"GeneratorView", 0));
        cfg.ownContact = iniInt(L"Debug", L"OwnContact", 0);
        cfg.ownParticles = iniInt(L"Debug", L"OwnParticles", 0); // 2: in turn, like Motion
        contact::leaveOut(cfg.ownContact, cfg.ownParticles);
        contact::effectsAt(iniInt(L"Debug", L"EffectsAt", 50), iniInt(L"Debug", L"EffectsAlone", 0));
        particles::install({poke, hookCall}, logf);
        temporal::wantMipBias(iniInt(L"Debug", L"MipBias", -100) / 100.f); // log2(drawn / shown) - 1
        upscale::want(kMethods[cfg.upscaler], kMethods[cfg.between]);
    }
    if (!iniInt(L"Debug", L"OwnLayers", 0)) {
        bool layers = hookCall(0x49dd0f, 0x493a90, reinterpret_cast<void*>(drawInterfaceList), "interface list") &&
                      hookCall(0x697b2f, 0x493a90, reinterpret_cast<void*>(drawInterfaceList), "interface list 2");
        logf("title screen: %s", layers ? "ok" : "INCOMPLETE");
    }
    if (!iniInt(L"Debug", L"OwnFlares", 0)) {
        bool flares = hookCall(0x533903, 0x530c10, reinterpret_cast<void*>(sunSeen), "sun answer") &&
                      hookCall(0x533910, 0x530bd0, reinterpret_cast<void*>(sunBegin), "sun begin") &&
                      hookCall(0x533bd5, 0x530bf0, reinterpret_cast<void*>(sunEnd), "sun end");
        logf("lens flares: %s", flares ? "ok" : "INCOMPLETE");
    }
    if (!iniInt(L"Debug", L"OwnEffects", 0)) {
        bool effects = hookCall(0x6290f3, 0x629060, reinterpret_cast<void*>(openEffects), "effects") &&
                       hookCall(0x6290fc, 0x629060, reinterpret_cast<void*>(openEffects), "effects 2");
        logf("effects: %s", effects ? "ok" : "INCOMPLETE");
    }
    if (HMODULE w = LoadLibraryW(L"winmm.dll"))
        if (auto f = reinterpret_cast<UINT(WINAPI*)(UINT)>(GetProcAddress(w, "timeBeginPeriod"))) f(1);
}

// The game's first use of this is finding settings.xml, after decryption and before anything we change is read.
HRESULT(WINAPI* o_GetFolder)(HWND, int, HANDLE, DWORD, LPWSTR);
HRESULT WINAPI hkGetFolder(HWND w, int id, HANDLE t, DWORD f, LPWSTR path) {
    patchCode();
    const auto real = o_GetFolder;
    if (g_unpatched) {
        // Online play couldn't be blocked: put the game's own imports back, so it runs as shipped.
        hookImport("SHGetFolderPathW", reinterpret_cast<void*>(o_GetFolder));
        hookImport("Direct3DCreate9", reinterpret_cast<void*>(o_Direct3DCreate9));
        data_folder::remove(hookImport);
    }
    return real(w, id, t, f, path);
}

void beDpiAware() {
    HMODULE u = GetModuleHandleW(L"user32.dll");
    using Ctx = BOOL(WINAPI*)(HANDLE);
    if (auto f = reinterpret_cast<Ctx>(GetProcAddress(u, "SetProcessDpiAwarenessContext")))
        if (f(HANDLE(-4)) || f(HANDLE(-3))) { logf("dpi: per monitor"); return; }
    const DWORD why = GetLastError(); // 5: already set, by a compatibility setting of Windows' for the exe
    if (auto f = reinterpret_cast<BOOL(WINAPI*)()>(GetProcAddress(u, "SetProcessDPIAware"))) f();
    logf("dpi: system (per monitor refused, error %lu)", why);
}

// ---------------------------------------------------------------- the log's first and last lines

// The launcher finds its game's log by the process number (core/launch_check).
void logStart() {
    SYSTEMTIME t;
    GetLocalTime(&t);
    logf("Transformed Fix %s, pid %lu, %04u-%02u-%02u %02u:%02u:%02u", TL_VERSION, GetCurrentProcessId(), t.wYear, t.wMonth, t.wDay,
         t.wHour, t.wMinute, t.wSecond);
    char app[32] = "", layer[128] = "";
    GetEnvironmentVariableA("SteamAppId", app, sizeof app);
    GetEnvironmentVariableA("__COMPAT_LAYER", layer, sizeof layer);
    logf("settings and racers: %s", user_folder::named().empty() ? "the game's folder" : "Documents\\SART\\TransformedPatch");
    logf("SteamAppId %s%s%s", *app ? app : "not set: Steam may start the game again without the patch", *layer ? ", compatibility settings " : "", layer);
}

// The file a function is in, "dxvk\d3d9.dll" for one in the game's folder, else its name alone.
struct ModuleOf {
    char name[64] = "nowhere";
    explicit ModuleOf(const void* at) {
        HMODULE m;
        wchar_t path[MAX_PATH] = L"";
        if (!at || !GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                                       reinterpret_cast<LPCWSTR>(at), &m)) return;
        if (!GetModuleFileNameW(m, path, MAX_PATH)) return;
        const size_t n = wcslen(g_dir);
        const wchar_t* last = wcsrchr(path, L'\\');
        const wchar_t* s = !_wcsnicmp(path, g_dir, n) ? path + n : last ? last + 1 : path;
        size_t i = 0;
        for (; s[i] && i < sizeof name - 1; i++) name[i] = s[i] < 128 ? char(s[i]) : '?';
        name[i] = 0;
    }
};

// The process ends. A log that stops at "hooks" is a game that never came to them, and this says why: its DRM wrapper quit
// for Steam to start it again, or something took the hooks out.
void logEnd() {
    if (g_unpatched || !o_GetFolder) return;
    if (g_reached == Reached::Device) { logf("the game quit"); return; }
    if (g_reached == Reached::Settings) { logf("the game quit before making its Direct3D device"); return; }
    const DWORD* folder = importSlot("SHGetFolderPathW");
    const DWORD* d3d = importSlot("Direct3DCreate9");
    const bool ours = folder && d3d && *folder == reinterpret_cast<DWORD>(hkGetFolder) && *d3d == reinterpret_cast<DWORD>(hkDirect3DCreate9);
    logf("the game quit before reading its settings, with the hooks %s", ours ? "in place" : "taken out");
}

} // namespace

BOOL WINAPI DllMain(HINSTANCE inst, DWORD reason, LPVOID) {
    if (reason == DLL_PROCESS_DETACH) trial_note::quit(), logEnd();
    if (reason != DLL_PROCESS_ATTACH) return TRUE;
    DisableThreadLibraryCalls(inst);
    GetModuleFileNameW(nullptr, g_dir, MAX_PATH); // the game's folder: this file is in TransformedPatch
    if (wchar_t* s = wcsrchr(g_dir, L'\\')) s[1] = 0;
    // Another exe, such as the launcher, may sit elsewhere: look at its header only once it's known to be there.
    if (GetModuleHandleW(nullptr) != HMODULE(0x400000)) return TRUE;
    auto nt = reinterpret_cast<IMAGE_NT_HEADERS*>(0x400000 + reinterpret_cast<IMAGE_DOS_HEADER*>(0x400000)->e_lfanew);
    if (nt->FileHeader.TimeDateStamp != 0x52d66954) return TRUE;
    const user_folder::Places places = user_folder::find(g_dir);
    wcsncpy(g_ini, places.ini.c_str(), MAX_PATH * 2 - 1);
    g_trial = places.trial;
    g_log = user_folder::openLog(places.logs, L"TransformedFix");
    logStart();
    if (!iniInt(L"Patch", L"Enabled", 1)) {
        logf("switched off in TransformedFix.ini");
        return TRUE;
    }
    loadConfig();
    replaceShaders();
    QueryPerformanceFrequency(&g_freq);
    if (cfg.dpi) beDpiAware();
    o_GetFolder = reinterpret_cast<decltype(o_GetFolder)>(hookImport("SHGetFolderPathW", reinterpret_cast<void*>(hkGetFolder)));
    o_Direct3DCreate9 = reinterpret_cast<decltype(o_Direct3DCreate9)>(hookImport("Direct3DCreate9", reinterpret_cast<void*>(hkDirect3DCreate9)));
    if (cfg.padIcons) pad_icons::install(logf);
    data_folder::install(g_dir, places, hookImport, iniInt(L"Debug", L"Files", 0), logf);
    logf("hooks: settings %p in %s, d3d9 %p in %s", (void*)o_GetFolder, ModuleOf((void*)o_GetFolder).name,
         (void*)o_Direct3DCreate9, ModuleOf((void*)o_Direct3DCreate9).name);
    return TRUE;
}
