// The game makes one object per DirectInput device and keeps its instance GUID, the identity the launcher
// writes to controllers.xml. Each player has a menu pad, which maps one gamepad and, for player 1, the keyboard.
#include "pads.h"
#include "platform/steam_pads.h"

// The GUIDs come from here, as in the launcher (platform/controllers.cpp).
#include <initguid.h>
#define DIRECTINPUT_VERSION 0x0800
#include <windows.h>
#include <dinput.h>
#include <string.h>

namespace pads {
namespace {

// Addresses in the game's build of 15 Jan 2014.
constexpr DWORD kMenuPads = 0xbc5ea4;     // the players' four menu pads
constexpr DWORD kRacePads = 0xbc5e64;     // pointer to {begin, end} of the pads they drive with, from controllers.xml
constexpr DWORD kDevices = 0xbc5e6c;      // pointer to {begin, end} of the device objects
constexpr DWORD kDirectInput = 0xbc5e90;  // its IDirectInput8A
constexpr DWORD kStarted = 0xbd0f38, kLead = 0xbd0f3c; // whether someone pressed start, and who
constexpr DWORD kMenuPadClass = 0x9ef118, kRawPadClass = 0x9efa60, kXInputPadClass = 0x9efcb8;
constexpr int kXInputNumber = 0x598;      // in an XInput pad
constexpr int kKeyboard = 2;  // the game's name for that kind of device; 3 is a gamepad

template <class T> T at(const void* p, int off = 0) { return *reinterpret_cast<const T*>(static_cast<const BYTE*>(p) + off); }
template <class T> T global(DWORD a) { return *reinterpret_cast<const T*>(a); }

struct Known {
    BYTE* object;
    GUID guid;
    WORD vid, pid;
    int igSlot;
    bool xinput;
    tl::PadFamily family;
};
Known g_known[16];
int g_count;
std::vector<tl::SteamVirtualPad> g_steam;
unsigned long long g_stamp;
DWORD g_checked;
bool g_started;
Player g_players[4];

bool gameDevices(BYTE**& first, int& n) {
    const DWORD list = global<DWORD>(kDevices);
    if (!list) return false;
    first = at<BYTE**>(reinterpret_cast<void*>(list));
    n = int(at<BYTE**>(reinterpret_cast<void*>(list), 4) - first);
    return first && n >= 0 && n <= 64;
}

bool isPad(const BYTE* o) { return o && (at<DWORD>(o) == kRawPadClass || at<DWORD>(o) == kXInputPadClass); }

// The same questions the launcher asks (platform/controllers.cpp), of the game's own DirectInput.
void identify(Known& k) {
    IDirectInputDevice8A* dev = nullptr;
    auto* di = global<IDirectInput8A*>(kDirectInput);
    if (!di || FAILED(di->CreateDevice(k.guid, &dev, nullptr)) || !dev) return;
    DIPROPDWORD v{};
    v.diph.dwSize = sizeof v;
    v.diph.dwHeaderSize = sizeof(DIPROPHEADER);
    v.diph.dwHow = DIPH_DEVICE;
    if (SUCCEEDED(dev->GetProperty(DIPROP_VIDPID, &v.diph))) {
        k.vid = LOWORD(v.dwData);
        k.pid = HIWORD(v.dwData);
    }
    DIPROPGUIDANDPATH p{};
    p.diph.dwSize = sizeof p;
    p.diph.dwHeaderSize = sizeof(DIPROPHEADER);
    p.diph.dwHow = DIPH_DEVICE;
    if (SUCCEEDED(dev->GetProperty(DIPROP_GUIDANDPATH, &p.diph))) {
        char path[MAX_PATH] = "";
        WideCharToMultiByte(CP_UTF8, 0, p.wszPath, -1, path, sizeof path - 1, nullptr, nullptr);
        k.igSlot = tl::igSlotFromPath(path);
    }
    dev->Release();
}

bool sameDevices(BYTE** first, int n) {
    int seen = 0;
    for (int i = 0; i < n; i++) {
        if (!isPad(first[i])) continue;
        if (seen == 16) break;
        if (seen >= g_count || g_known[seen].object != first[i] || g_known[seen].guid != at<GUID>(first[i], 0x56c)) return false;
        seen++;
    }
    return seen == g_count;
}

void scan(BYTE** first, int n, void (*log)(const char*, ...)) {
    g_steam = tl::readSteamPads(&g_stamp);
    g_count = 0;
    for (int i = 0; i < n && g_count < 16; i++) {
        if (!isPad(first[i])) continue;
        Known k{first[i], at<GUID>(first[i], 0x56c), 0, 0, -1, at<DWORD>(first[i]) == kXInputPadClass, tl::PadFamily::Xbox};
        identify(k);
        const tl::SteamVirtualPad* s = tl::steamPadFor(k.vid, k.pid, k.igSlot, g_steam);
        k.family = tl::padFamily(k.vid, k.pid, s);
        log("controller %d: %04x:%04x, %s path, %s%s%s", g_count + 1, k.vid, k.pid, k.xinput ? "XInput" : "DirectInput",
            tl::padFamilyName(k.family), s ? ", Steam Input: " : "", s ? s->name.c_str() : "");
        g_known[g_count++] = k;
    }
    if (!g_count) log("controllers: none");
}

Player look(int i) {
    const BYTE* menu = global<BYTE*>(kMenuPads + i * 4);
    if (!menu || at<DWORD>(menu) != kMenuPadClass) return {};
    if (at<int>(menu, 0x5a8) == kKeyboard) return {Input::Keyboard};
    const BYTE* map = at<BYTE*>(menu, 0x598); // {button, device, ...} entries of 0x14 bytes
    if (!map) return {};
    const BYTE *e = at<BYTE*>(map, 0x5a8), *end = at<BYTE*>(map, 0x5ac);
    if (!e || e >= end) return {};
    const BYTE* device = at<BYTE*>(e, 4);
    for (int k = 0; k < g_count; k++)
        if (g_known[k].object == device) return {Input::Pad, g_known[k].family, g_known[k].xinput ? at<int>(device, kXInputNumber) : -1};
    return {};
}

} // namespace

void update(void (*log)(const char*, ...)) {
    BYTE** first;
    int n;
    if (!gameDevices(first, n)) return;
    bool stale = !g_started || !sameDevices(first, n);
    if (!stale && GetTickCount() - g_checked >= 3000) { // as often as SDL looks
        g_checked = GetTickCount();
        stale = tl::steamPadsStamp() != g_stamp;
    }
    if (stale) {
        g_started = true;
        g_checked = GetTickCount();
        scan(first, n, log);
    }
    for (int i = 0; i < 4; i++) {
        const Player p = look(i);
        const bool same = p.input == g_players[i].input && p.family == g_players[i].family;
        g_players[i] = p;
        if (same) continue;
        log("player %d: %s", i + 1, p.input == Input::Pad ? tl::padFamilyName(p.family) : p.input == Input::Keyboard ? "keyboard" : "none");
    }
}

Player lead() { return player(global<BYTE>(kStarted) ? global<int>(kLead) : 0); }

int raceSlot(int player) {
    const DWORD list = global<DWORD>(kRacePads);
    if (!list || player < 0) return -1;
    BYTE** const first = at<BYTE**>(reinterpret_cast<void*>(list));
    if (!first || player >= at<BYTE**>(reinterpret_cast<void*>(list), 4) - first || !first[player]) return -1;
    const BYTE *e = at<BYTE*>(first[player], 0x5a8), *end = at<BYTE*>(first[player], 0x5ac);
    for (; e && e < end; e += 0x14)
        if (const BYTE* device = at<BYTE*>(e, 4); device && at<DWORD>(device) == kXInputPadClass) return at<int>(device, kXInputNumber);
    return -1;
}

Player player(int i) { return i >= 0 && i < 4 ? g_players[i] : Player{}; }

} // namespace pads
