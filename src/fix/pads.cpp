// The game makes one object per DirectInput device and keeps its instance GUID, the identity the launcher
// writes to controllers.xml. Each player has a menu pad, which maps one gamepad and, for player 1, the keyboard.
//
// An XInput pad is read from the slot with its number, which is only its place in DirectInput's list. If the pad is in
// another slot, it does nothing, or another pad plays for it. So the players' pads get the number of the slot they're in.
//
// The game looks for the pads in controllers.xml once, by their GUIDs. A player whose pad isn't in its list has none, and
// all others follow after that player. In the game the list can be another one than in the launcher, as Steam's overlay is
// only here: it adds virtual pads and hides others. So the launcher also hands over which pad it meant, and the choice is
// made again here, with what the game has. The same controller listed again gets no player.
#include "pads.h"
#include "core/binder.h"
#include "core/pad_slots.h"
#include "platform/steam_pads.h"
#include "platform/xinput_slots.h"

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
constexpr DWORD kXInputGetState = 0x9bb3f0; // the game's import
constexpr int kNumber = 0x598, kConnected = 0x1b8; // of an XInput pad: the slot it's read from, and whether one was there

constexpr DWORD kSetups = 0xbc5e64;     // pointer to {begin, end} of the players' controls in a race
constexpr DWORD kFindDevice = 0x6100c0, kHandOut = 0x4154e0; // by its GUID, and what's left to the next players
constexpr DWORD kPadControls = 0x60fd10; // gives controls the usual buttons of a pad

template <class T> T at(const void* p, int off = 0) { return *reinterpret_cast<const T*>(static_cast<const BYTE*>(p) + off); }
template <class T> T global(DWORD a) { return *reinterpret_cast<const T*>(a); }

struct Known {
    BYTE* object;
    GUID guid;
    WORD vid, pid;
    int igSlot;
    std::string path;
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
int g_held[4] = {-1, -1, -1, -1}; // the players' XInput pads, in g_known
tl::XInputSlots g_slots;
std::string g_slotNote;
DWORD g_slotsAsked;
bool g_slotsLogged;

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
        k.path = tl::pathModel(path);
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
        Known k{first[i], at<GUID>(first[i], 0x56c), 0, 0, -1, {}, at<DWORD>(first[i]) == kXInputPadClass, tl::PadFamily::Xbox};
        identify(k);
        const tl::SteamVirtualPad* s = tl::steamPadFor(k.vid, k.pid, k.igSlot, g_steam);
        k.family = tl::padFamily(k.vid, k.pid, s);
        char slot[32] = "";
        if (k.xinput) wsprintfA(slot, ", reads slot %d", at<int>(k.object, kNumber));
        log("controller %d: %04x:%04x, %s path%s, %s%s%s; %s", g_count + 1, k.vid, k.pid, k.xinput ? "XInput" : "DirectInput", slot,
            tl::padFamilyName(k.family), s ? ", Steam Input: " : "", s ? s->name.c_str() : "", k.path.empty() ? "no device path" : k.path.c_str());
        g_known[g_count++] = k;
    }
    if (!g_count) log("controllers: none");
}

// The XInput pad of player i, in g_known, or -1. It's there while the player uses the keyboard, too.
int heldPad(int i) {
    const BYTE* menu = global<BYTE*>(kMenuPads + i * 4);
    if (!menu || at<DWORD>(menu) != kMenuPadClass) return -1;
    const BYTE* map = at<BYTE*>(menu, 0x598);
    if (!map) return -1;
    const BYTE *e = at<BYTE*>(map, 0x5a8), *end = at<BYTE*>(map, 0x5ac);
    if (!e || e >= end) return -1;
    const BYTE* device = at<BYTE*>(e, 4);
    for (int k = 0; k < g_count; k++)
        if (g_known[k].object == device) return g_known[k].xinput ? k : -1;
    return -1;
}

void askSlots(void (*log)(const char*, ...)) {
    g_slotsAsked = GetTickCount();
    std::string note;
    const tl::XInputSlots slots = tl::readXInputSlots(global<tl::XInputGetStateFn>(kXInputGetState), &note);
    if (!g_slotsLogged || slots != g_slots || note != g_slotNote) {
        log("XInput slots: %s%s%s%s", tl::slotsText(slots).c_str(), note.empty() ? "" : "; ", note.c_str(),
            !g_slotsLogged && tl::steamOverlayHere() ? "; Steam's overlay is in the game" : "");
        g_slotsLogged = true;
        g_slots = slots;
        g_slotNote = note;
    }
}

// Asks the game's XInput for one slot, the next each time: whether that one came or went. An empty slot can take it a while.
bool nextSlotChanged() {
    static DWORD next;
    g_slotsAsked = GetTickCount();
    next = (next + 1) % 4;
    alignas(8) BYTE state[32]{};
    return (global<tl::XInputGetStateFn>(kXInputGetState)(next, state) == ERROR_SUCCESS) != g_slots.slot[next].connected;
}

void correctSlots(void (*log)(const char*, ...)) {
    askSlots(log);
    std::vector<tl::SlotPad> players, listed;
    std::vector<int> who;
    for (int k = 0; k < g_count; k++)
        if (g_known[k].xinput) listed.push_back({g_known[k].vid, g_known[k].pid, at<int>(g_known[k].object, kNumber)});
    for (int i = 0; i < 4; i++) {
        const int k = g_held[i];
        if (k < 0) continue;
        who.push_back(i);
        players.push_back({g_known[k].vid, g_known[k].pid, at<int>(g_known[k].object, kNumber)});
    }
    const std::vector<int> to = tl::slotsToRead(players, listed, g_slots);
    for (size_t n = 0; n < to.size(); n++) {
        if (to[n] == players[n].number) continue;
        log("player %d: controller %d is read from slot %d now, not %d", who[n] + 1, g_held[who[n]] + 1, to[n], players[n].number);
        *reinterpret_cast<int*>(g_known[g_held[who[n]]].object + kNumber) = to[n];
    }
}

// ---------------------------------------------------------------- who gets which pad, as the game reads controllers.xml

void (*g_log)(const char*, ...);
bool g_chosen;
std::vector<tl::PlannedPad> g_planned;
std::vector<tl::PadDevice> g_pads; // g_known, as the launcher sees pads
std::vector<tl::PadChoice> g_choice;

void choose() {
    g_chosen = true;
    g_planned.clear();
    g_pads.clear();
    g_choice.clear();
    BYTE** first;
    int n;
    if (!gameDevices(first, n)) return;
    g_started = true;
    g_checked = GetTickCount();
    scan(first, n, g_log);
    askSlots(g_log);
    char text[1024] = "";
    const DWORD got = GetEnvironmentVariableA(tl::kPlannedPadsVar, text, sizeof text);
    g_planned = tl::parsePlanned(got < sizeof text ? text : "");
    for (int i = 0; i < g_count; i++) {
        tl::PadDevice p;
        static_assert(sizeof p.instance == sizeof(GUID));
        memcpy(static_cast<void*>(&p.instance), &g_known[i].guid, sizeof(GUID));
        p.vid = g_known[i].vid;
        p.pid = g_known[i].pid;
        p.xinputPath = g_known[i].xinput;
        p.igSlot = g_known[i].igSlot;
        p.igPath = p.igSlot >= 0;
        g_pads.push_back(p);
    }
    tl::assignSlots(g_pads, g_slots);
    g_choice = tl::choosePads(g_planned, g_pads);
    for (size_t i = 0; i < g_choice.size(); i++) {
        const tl::PlannedPad& p = g_planned[i];
        const int c = g_choice[i].pad;
        if (p.keyboard && c < 0) g_log("player %d: the keyboard, as planned", int(i) + 1);
        else if (p.keyboard) g_log("player %d: controller %d in place of the keyboard, with the usual controls", int(i) + 1, c + 1);
        else if (c < 0) g_log("player %d: %04x:%04x isn't in the game, and there's no other for it", int(i) + 1, p.vid, p.pid);
        else if (g_pads[c].instance == p.id) g_log("player %d: controller %d, as planned", int(i) + 1, c + 1);
        else g_log("player %d: controller %d in place of the launcher's %04x:%04x, with %s controls", int(i) + 1, c + 1, p.vid, p.pid, g_choice[i].ownBindings ? "its" : "the usual");
    }
}

// The device that `id` in controllers.xml stands for, or null.
BYTE* chosenFor(const GUID& id, bool forMenus) {
    if (!g_chosen) choose();
    for (size_t i = 0; i < g_choice.size(); i++) {
        if (memcmp(&g_planned[i].id, &id, sizeof id) || g_choice[i].pad < 0) continue;
        // Controls made for another kind of pad aren't taken. handOut gives it the usual ones.
        return forMenus || g_choice[i].ownBindings ? g_known[g_choice[i].pad].object : nullptr;
    }
    return reinterpret_cast<BYTE*(__cdecl*)(GUID)>(kFindDevice)(id);
}
BYTE* __cdecl findForMenus(GUID id) { return chosenFor(id, true); }
BYTE* __cdecl findForRaces(GUID id) { return chosenFor(id, false); }

struct Left { BYTE **first, **last; }; // the devices no player has yet

void __stdcall handOut(Left* left) {
    if (!g_chosen) choose();
    BYTE** const* setups = global<BYTE** const*>(kSetups);
    for (size_t i = 0; i < g_choice.size(); i++)
        if (g_choice[i].pad >= 0 && !g_choice[i].ownBindings && setups && setups[0] + i < setups[1])
            reinterpret_cast<void(__cdecl*)(BYTE*, BYTE*)>(kPadControls)(setups[0][i], g_known[g_choice[i].pad].object);
    // The pads that are left, in order, and everything that isn't a pad. The list only gets shorter.
    BYTE** to = left->first;
    for (BYTE** d = left->first; d < left->last; d++) {
        bool known = false;
        for (int k = 0; k < g_count; k++) known |= g_known[k].object == *d;
        if (!known) *to++ = *d;
    }
    for (const int k : tl::padsLeft(g_choice, g_pads))
        if (to < left->last) *to++ = g_known[k].object;
    for (size_t k = 0; k < g_pads.size(); k++)
        if (g_pads[k].duplicate) g_log("controller %d: no player, as it's another one's again", int(k) + 1);
    left->last = to;
    reinterpret_cast<void(__stdcall*)(Left*)>(kHandOut)(left);
    g_chosen = false; // it may read the file again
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

bool install(bool (*hookCall)(DWORD, DWORD, const void*, const char*), void (*log)(const char*, ...)) {
    g_log = log;
    return hookCall(0x4167e5, kFindDevice, reinterpret_cast<void*>(findForMenus), "players' pads") &&
           hookCall(0x415968, kFindDevice, reinterpret_cast<void*>(findForRaces), "players' buttons") &&
           hookCall(0x415d18, kFindDevice, reinterpret_cast<void*>(findForRaces), "players' sticks") &&
           hookCall(0x41646f, kHandOut, reinterpret_cast<void*>(handOut), "other pads");
}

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
    bool moved = stale, lost = false;
    for (int i = 0; i < 4; i++) {
        const int k = heldPad(i);
        moved |= k != g_held[i];
        g_held[i] = k;
        lost |= k >= 0 && !at<int>(g_known[k].object, kConnected);
    }
    // Slots can change with no word from DirectInput, but then a pad goes missing.
    if (moved || (lost && GetTickCount() - g_slotsAsked >= 500 && nextSlotChanged())) correctSlots(log);
    for (int i = 0; i < 4; i++) {
        const Player p = look(i);
        const bool same = p.input == g_players[i].input && p.family == g_players[i].family;
        g_players[i] = p;
        if (same) continue;
        char slot[48] = "";
        if (g_held[i] >= 0) wsprintfA(slot, ", controller %d, slot %d", g_held[i] + 1, at<int>(g_known[g_held[i]].object, kNumber));
        log("player %d: %s%s", i + 1, p.input == Input::Pad ? tl::padFamilyName(p.family) : p.input == Input::Keyboard ? "keyboard" : "none", slot);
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
