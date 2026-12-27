#include "controls.h"
#include "pads.h"

#include "core/tilt.h"

#include <xinput.h>

#include <algorithm>
#include <cmath>
#include <cstdlib>

namespace controls {
namespace {

using tl::steam::Action;
using tl::steam::Controller;
using tl::steam::Set;

void (*g_log)(const char*, ...);
bool g_trace;
Gyro g_gyro;
std::wstring g_folder;
tl::steam::Client g_steam;
Set g_set = Set::Menu;

template <class T> T global(DWORD a) { return *reinterpret_cast<const T*>(a); }
template <class T> T& at(void* p, int offset) { return *reinterpret_cast<T*>(static_cast<BYTE*>(p) + offset); }
template <class R = int, class... A> R member(DWORD f, void* self, A... a) { return reinterpret_cast<R(__thiscall*)(void*, A...)>(f)(self, a...); }

double now() {
    static LARGE_INTEGER rate;
    if (!rate.QuadPart) QueryPerformanceFrequency(&rate);
    LARGE_INTEGER t;
    QueryPerformanceCounter(&t);
    return double(t.QuadPart) / double(rate.QuadPart);
}

// ---- Which controls count: the racing ones from the countdown on, but not in the pause menu or once every player here is in.
// The game calls the race complete then, while the phase is still kRacing for a time.

constexpr DWORD kRacers = 0xbce920, kRacerCount = 0xbce924, kRaceManager = 0xbce92c, kPhase = 0xbce944, kComplete = 0xbce930, kRaceMenus = 0xe9a408;
constexpr int kCountdown = 3, kRacing = 4; // phases; after them the race is over
constexpr int kProfile = 0x24, kPlayer = 0xc878, kNeutralPitch = 0xeb78, kVehicle = 0xc148; // in a racer
constexpr int kBoat = 2; // a car is 0, a plane 1

bool racing() {
    if (const int phase = global<int>(kPhase); !global<DWORD>(kRaceManager) || phase < kCountdown || phase > kRacing || global<int>(kComplete)) return false;
    if (BYTE* menus = global<BYTE*>(kRaceMenus); menus && at<void*>(menus, 0xe0 + 0x1c58)) return false; // a page of the pause menu
    BYTE** const racers = global<BYTE**>(kRacers);
    const int n = racers ? global<int>(kRacerCount) : 0;
    for (int i = 0; i < n && i < 16; i++)
        if (BYTE* r = racers[i]; r && at<void*>(r, kProfile) && at<DWORD>(r, kPlayer) < 4 &&
                                 reinterpret_cast<int(__cdecl*)(int)>(0x6a7e40)(i) < 0) // its place, once it's in
            return true;
    return false;
}

// ---- The motion sensors

struct Tilt {
    std::uint64_t controller = 0;
    tl::tilt::Pose pose;
    tl::tilt::Flicks flicks;
    float level = 0; // the roll that steers straight
    bool centre = false, held = false;
    tl::tilt::Flick flick = tl::tilt::Flick::None; // the last one, which the game sees until `flickEnd`: long enough to come just
    double flickEnd = 0;                           // before leaving the ground, too short to do two
};
Tilt g_tilt[4];

const Action* centreAction() {
    for (const Action& a : tl::steam::actions())
        if (a.part == tl::steam::Part::CentreGyro) return &a;
    return nullptr;
}

void readTilt(float seconds) {
    static const Action* const centre = centreAction();
    for (int i = 0; i < 4; i++) {
        Tilt& t = g_tilt[i];
        const Controller* c = g_steam.inSlot(pads::raceSlot(i));
        if (!c || c->handle != t.controller) t = {};
        tl::steam::Motion m;
        if (!c || !g_steam.motion(*c, m)) {
            if (!c || !c->away) t = {};
            continue;
        }
        t.controller = c->handle;
        seconds = std::min(seconds, 0.1f);
        t.pose.follow(m.pull, m.turn, seconds);
        if (const auto flick = t.flicks.next(t.pose, seconds); flick != tl::tilt::Flick::None) {
            t.flick = flick;
            t.flickEnd = now() + 0.15;
            if (g_trace) g_log("player %d: flick %d, at %.0f and %.0f degrees a second", i + 1, int(flick), t.pose.rollSpeed, t.pose.pitchSpeed);
        }
        const bool held = c->away ? t.held : c->ours && centre && g_steam.down(*c, *centre);
        if (held && !t.held) t.centre = true;
        t.held = held;
    }
}

// ---- Stunts by flicking. The game's own flicks are switched off in its data, and go by a tablet's raw sensors: ours come in as
// presses of its four stunt controls, so all that it does with those still applies.

int g_driver = -1; // whose controls the game is reading, or -1 without sensors
bool sensors(void* racer) {
    const DWORD p = at<DWORD>(racer, kPlayer);
    g_driver = p < 4 && at<void*>(racer, kProfile) && g_tilt[p].pose.known() ? int(p) : -1;
    return g_driver >= 0;
}

constexpr DWORD kValueOf = 0x75bcb0;
enum { kRollLeft = 8, kRollRight = 9, kPitchUp = 10, kPitchDown = 11, kStunts = 0x2a }; // the game's actions
double __fastcall stunt(void* table, void*, int action, void* device, int when, int more) {
    const double v = member<double>(kValueOf, table, action, device, when, more);
    if (g_driver < 0) return v;
    const Tilt& t = g_tilt[g_driver];
    const bool flicked = t.flick == tl::tilt::Flick(action - kStunts + 1) && now() < t.flickEnd;
    if (static int logged; g_trace && (flicked || v > 0.5) && logged != action + (flicked ? 100 : 0)) {
        logged = action + (flicked ? 100 : 0);
        g_log("player %d: stunt control %#x, %s", g_driver + 1, action, flicked ? "by a flick" : "by hand");
    }
    return flicked ? 1 : v;
}

// ---- The game's tilt steering. It takes two angles: roll steers, pitch climbs and dives. It keeps finding the pitch that the
// player holds the controller at, in a plane only as it takes off. Stock, only a tablet's sensors can feed it, for player 1.

int g_player = -1; // whose angles are being read, or -1: not ours
int playerOf(void* racer) {
    const DWORD p = at<DWORD>(racer, kPlayer);
    return g_gyro == Gyro::Steering && p < 4 && at<void*>(racer, kProfile) && g_tilt[p].pose.known() ? int(p) : -1;
}

// In turns, as the sensors had it.
double __fastcall angle(void* table, void*, int action, void* device, int when, int more) {
    if (g_player < 0) return member<double>(kValueOf, table, action, device, when, more);
    const Tilt& t = g_tilt[g_player];
    const float v = action <= kRollRight ? t.pose.roll - t.level : -t.pose.pitch; // its pitch grows as the far side goes down
    return std::max(0.0f, action == kRollLeft || action == kPitchUp ? v : -v) / 360.0;
}

// The game's first question as it reads a racer's controls.
BOOL __fastcall steersByTilt(void* racer, void*) {
    return sensors(racer) && g_gyro == Gyro::Steering ? TRUE : member<BOOL>(0x6b2190, racer);
}

void __fastcall tiltSteer(BYTE* input, void*, float* pitch, float* steer, int* stunt, float seconds) {
    BYTE* const racer = at<BYTE*>(input, 0x28);
    g_player = playerOf(racer);
    if (g_player >= 0) {
        Tilt& t = g_tilt[g_player];
        if (t.centre) {
            t.level = t.pose.roll;
            at<float>(racer, kNeutralPitch) = -t.pose.pitch;
        }
        t.centre = false;
    }
    member<void>(0x83b140, input, pitch, steer, stunt, seconds);
    if (g_player >= 0) {
        // The game takes this pitch one way for a plane and the other for a boat, while its stick code gives each its own. Tilting
        // it like the stick would be right for both. The stick still counts, on top.
        void* const table = member<void*>(0x6be970, racer);
        void* const device = member<void*>(0x6bc280, racer);
        auto value = [&](int action) { return float(member<double>(kValueOf, table, action, device, 1, 0)); };
        *steer = std::clamp(*steer + value(6) - value(7), -1.0f, 1.0f);
        const float way = at<int>(racer, kVehicle) == kBoat ? -1.0f : 1.0f;
        *pitch = way * std::clamp(*pitch + value(0x1e) - value(0x1f), -1.0f, 1.0f);
        if (static DWORD logged; g_trace && GetTickCount() - logged > 250) {
            logged = GetTickCount();
            const float* t = member<float*>(0x6b58f0, racer);
            const BYTE* profile = at<BYTE*>(racer, kProfile);
            g_log("tilt: vehicle %d, inverted %d, roll %.1f of %.0f, pitch %.1f from %.1f of %.0f -> steer %.2f, pitch %.2f", at<int>(racer, kVehicle), *reinterpret_cast<const int*>(profile + 8), g_tilt[g_player].pose.roll,
                  t[0], g_tilt[g_player].pose.pitch, -at<float>(racer, kNeutralPitch), t[2], *steer, *pitch);
        }
    }
    g_player = -1;
}

int __fastcall tiltKind(void* profile, void*) { return g_player >= 0 ? 1 : member(0x6d3aa0, profile); }
void __fastcall findNeutral(BYTE* racer, void*, float seconds) {
    g_player = playerOf(racer);
    if (g_player >= 0 && global<int>(kPhase) == kCountdown) g_tilt[g_player].level = 0;
    member<void>(0x6bee20, racer, seconds);
    g_player = -1;
}

bool installTilt(const Hooks& h) {
    const auto to = [](auto* f) { return reinterpret_cast<const void*>(f); };
    bool ok = true;
    for (const DWORD a : {0x83beffu, 0x83bf22u, 0x83bf45u, 0x83bf6fu}) ok &= h.hookCall(a, kValueOf, to(stunt), "stunts");
    for (const DWORD a : {0x83b170u, 0x83b182u, 0x83b19eu, 0x83b1b0u, 0x6beef7u, 0x6bef09u}) ok &= h.hookCall(a, kValueOf, to(angle), "tilt angle");
    ok &= h.hookCall(0x6bee41, 0x6d3aa0, to(tiltKind), "tilt kind") && h.hookCall(0x6bee6f, 0x6d3aa0, to(tiltKind), "tilt kind 2");
    ok &= h.hookCall(0x6bfc3e, 0x6bee20, to(findNeutral), "tilt neutral");
    ok &= h.hookCall(0x83b88e, 0x83b140, to(tiltSteer), "tilt steering");
    // Last: without this one the others do nothing.
    return ok && h.hookCall(0x83b839, 0x6b2190, to(steersByTilt), "tilt on");
}

// ---- The pad

// Steam gets asked once for each round of the game's own asking, right before the answers are needed.
void refresh() {
    static double last;
    const double t = now(), since = t - last;
    if (since < 0.002) return;
    last = t;
    const Set set = racing() ? Set::Race : Set::Menu;
    if (set != g_set && g_trace) g_log("controls: %s", tl::steam::setName(set));
    g_set = set;
    g_steam.frame(set);
    if (g_gyro != Gyro::Off) readTilt(float(since));
}

DWORD(WINAPI* o_GetState)(DWORD, XINPUT_STATE*);
DWORD WINAPI getState(DWORD slot, XINPUT_STATE* s) {
    const DWORD result = o_GetState(slot, s);
    if (result || !g_steam.isOpen()) return result;
    refresh();
    const Controller* c = controllerIn(int(slot));
    if (!c) return result;
    // Our layouts can still have an Xbox button on something, if the player wants that: both count.
    const tl::steam::Pad& pad = c->pad;
    XINPUT_GAMEPAD& g = s->Gamepad;
    auto stronger = [](SHORT& to, SHORT v) { if (std::abs(int(v)) > std::abs(int(to))) to = v; };
    g.wButtons |= pad.buttons;
    g.bLeftTrigger = std::max(g.bLeftTrigger, pad.lt);
    g.bRightTrigger = std::max(g.bRightTrigger, pad.rt);
    stronger(g.sThumbLX, pad.lx);
    stronger(g.sThumbLY, pad.ly);
    stronger(g.sThumbRX, pad.rx);
    stronger(g.sThumbRY, pad.ry);
    static XINPUT_GAMEPAD was[XUSER_MAX_COUNT];
    static DWORD changes[XUSER_MAX_COUNT];
    if (slot < XUSER_MAX_COUNT) {
        if (memcmp(&was[slot], &g, sizeof g)) was[slot] = g, changes[slot]++;
        s->dwPacketNumber = changes[slot];
    }
    return result;
}

} // namespace

bool install(const Hooks& hooks, Gyro gyro, const wchar_t* folder, void (*log)(const char*, ...), bool trace) {
    g_log = log;
    g_trace = trace;
    g_folder = folder;
    // The game imports XInputGetState by its number.
    constexpr DWORD kGetState = 0x9bb3f0;
    o_GetState = global<decltype(o_GetState)>(kGetState);
    void* const to = reinterpret_cast<void*>(getState);
    if (!o_GetState || !hooks.poke(kGetState, &to, nullptr, 4, "XInputGetState")) return false;
    const bool ok = gyro == Gyro::Off || installTilt(hooks);
    g_gyro = ok ? gyro : Gyro::Off;
    return ok;
}

void update() {
    // The game starts Steam's interfaces some way into its start.
    static DWORD asked;
    static bool given, told[4];
    if (!g_steam.isOpen()) {
        if (given || !o_GetState || GetTickCount() - asked < 500) return;
        asked = GetTickCount();
        HMODULE api = GetModuleHandleW(L"steam_api.dll");
        std::string why;
        if (!api || g_steam.open(api, g_folder, why)) {
            if (api) g_log("Steam Input: on");
            return;
        }
        given = !g_steam.notYet();
        if (given) g_log("Steam Input: off, %s", why.c_str());
        return;
    }
    refresh();
    for (int i = 0; i < 4; i++) {
        const Controller* c = g_steam.inSlot(i);
        const bool ours = c && c->ours;
        if (ours != told[i]) g_log("Steam Input: pad %d is on %s", i + 1, ours ? "the game's own controls" : c ? "a gamepad layout" : "nothing");
        told[i] = ours;
    }
}

const Controller* controllerIn(int slot) {
    const Controller* c = g_steam.inSlot(slot);
    return c && c->ours ? c : nullptr;
}
const tl::steam::Client& steam() { return g_steam; }
Set set() { return g_set; }

} // namespace controls
