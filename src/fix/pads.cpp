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

#include "platform/pad_reader.h"

namespace pads {
namespace {

// Addresses in the game's build of 15 Jan 2014.
constexpr DWORD kMenuPads = 0xbc5ea4;     // the players' four menu pads
constexpr DWORD kRaceControls = 0xbc5e64; // pointer to {begin, end} of what they drive with, from controllers.xml
constexpr DWORD kDevices = 0xbc5e6c;      // pointer to {begin, end} of the device objects
constexpr DWORD kDirectInput = 0xbc5e90;  // its IDirectInput8A
constexpr DWORD kStarted = 0xbd0f38, kLead = 0xbd0f3c; // whether someone pressed start, and who
constexpr DWORD kMenuPadClass = 0x9ef118, kRawPadClass = 0x9efa60, kXInputPadClass = 0x9efcb8;
constexpr int kKeyboard = 2;  // the game's name for that kind of device; 3 is a gamepad
constexpr DWORD kXInputGetState = 0x9bb3f0; // the game's import
constexpr int kNumber = 0x598, kConnected = 0x1b8; // of an XInput pad: the slot it's read from, and whether one was there

constexpr int kId = 0x56c;              // of a device: its instance GUID
constexpr DWORD kFindDevice = 0x6100c0, kHandOut = 0x4154e0; // by its GUID, and what's left to the next players
constexpr DWORD kPadControls = 0x60fd10; // empties a player's controls and gives them the usual ones of a pad

// A player's controls, for menus and races alike, are two lists of these: buttons and sticks. Each has its own way to add one.
struct Control { int channel; BYTE* device; int button, kind, way; };
constexpr struct { int list; DWORD add; } kLists[] = {{0x5a8, 0x611b20}, {0x598, 0x611c80}};

template <class T> T at(const void* p, int off = 0) { return *reinterpret_cast<const T*>(static_cast<const BYTE*>(p) + off); }
template <class T> T global(DWORD a) { return *reinterpret_cast<const T*>(a); }

// The game's pads: what the launcher knows of one too, and beside it the game's object and the kind of icons.
std::vector<tl::PadDevice> g_pads;
struct Known { BYTE* object; tl::PadFamily family; };
std::vector<Known> g_known;
std::vector<tl::SteamVirtualPad> g_steam;
unsigned long long g_stamp;
DWORD g_checked;
bool g_started;
Player g_players[4];
int g_held[4] = {-1, -1, -1, -1}; // the players' XInput pads, in g_pads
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

tl::Guid idOf(const BYTE* device) {
    static_assert(sizeof(tl::Guid) == sizeof(GUID));
    return at<tl::Guid>(device, kId);
}

// As the launcher asks (platform/controllers.cpp), of the game's own DirectInput.
void identify(const BYTE* object, tl::PadDevice& p) {
    IDirectInputDevice8A* dev = nullptr;
    auto* di = global<IDirectInput8A*>(kDirectInput);
    if (!di || FAILED(di->CreateDevice(at<GUID>(object, kId), &dev, nullptr)) || !dev) return;
    tl::readIdentity(dev, p);
    dev->Release();
}

constexpr size_t kMost = 16;

bool sameDevices(BYTE** first, int n) {
    size_t seen = 0;
    for (int i = 0; i < n && seen < kMost; i++) {
        if (!isPad(first[i])) continue;
        if (seen >= g_known.size() || g_known[seen].object != first[i] || g_pads[seen].instance != idOf(first[i])) return false;
        seen++;
    }
    return seen == g_known.size();
}

void scan(BYTE** first, int n, void (*log)(const char*, ...)) {
    g_steam = tl::readSteamPads(&g_stamp);
    const std::vector<tl::PadDevice> was = std::move(g_pads);
    g_known.clear();
    g_pads.clear();
    for (int i = 0; i < n && g_known.size() < kMost; i++) {
        if (!isPad(first[i])) continue;
        tl::PadDevice p;
        p.instance = idOf(first[i]);
        p.xinputPath = at<DWORD>(first[i]) == kXInputPadClass;
        p.number = p.xinputPath ? at<int>(first[i], kNumber) : -1;
        for (const tl::PadDevice& old : was)
            if (old.instance == p.instance) p.slot = old.slot;
        identify(first[i], p);
        const tl::SteamVirtualPad* s = tl::steamPadFor(p.vid, p.pid, p.igSlot, g_steam);
        const tl::PadFamily family = tl::padFamily(p.vid, p.pid, s);
        char slot[32] = "";
        if (p.xinputPath) wsprintfA(slot, ", reads slot %d", p.number);
        g_known.push_back({first[i], family});
        log("controller %d: %04x:%04x, %s path%s, %s%s%s; %s", int(g_known.size()), p.vid, p.pid, p.xinputPath ? "XInput" : "DirectInput", slot,
            tl::padFamilyName(family), s ? ", Steam Input: " : "", s ? s->name.c_str() : "", p.pathModel.empty() ? "no device path" : p.pathModel.c_str());
        g_pads.push_back(std::move(p));
    }
    if (g_known.empty()) log("controllers: none");
}

// The first pad among a player's controls, or null. The keyboard can be there too.
const BYTE* padIn(const BYTE* controls) {
    if (!controls) return nullptr;
    const auto *e = at<const Control*>(controls, kLists[0].list), *end = at<const Control*>(controls, kLists[0].list + 4);
    for (; e && e < end; e++)
        if (isPad(e->device)) return e->device;
    return nullptr;
}
// The pad of player i in the menus, in g_pads, or -1. It's there while the player uses the keyboard, too.
int menuPad(int i) {
    const BYTE* menu = global<BYTE*>(kMenuPads + i * 4);
    if (!menu || at<DWORD>(menu) != kMenuPadClass) return -1;
    if (const BYTE* pad = padIn(at<BYTE*>(menu, 0x598)))
        for (size_t k = 0; k < g_known.size(); k++)
            if (g_known[k].object == pad) return int(k);
    return -1;
}
// What player i drives with, or null.
BYTE* raceControls(int i) {
    const auto* list = global<const BYTE*>(kRaceControls);
    if (!list || i < 0) return nullptr;
    BYTE** const first = at<BYTE**>(list);
    return first && i < at<BYTE**>(list, 4) - first ? first[i] : nullptr;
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

// Has the game read each pad from the slot it's in.
void correctSlots(void (*log)(const char*, ...)) {
    askSlots(log);
    for (size_t k = 0; k < g_pads.size(); k++) {
        if (g_pads[k].xinputPath) g_pads[k].number = at<int>(g_known[k].object, kNumber);
        g_pads[k].held = false;
        for (const int held : g_held) g_pads[k].held |= held == int(k);
    }
    tl::assignSlots(g_pads, g_slots);
    const std::vector<int> to = tl::slotsToRead(g_pads, g_slots);
    for (size_t k = 0; k < to.size(); k++) {
        if (!g_pads[k].xinputPath || to[k] == g_pads[k].number) continue;
        log("controller %d is read from slot %d now, not %d", int(k) + 1, to[k], g_pads[k].number);
        *reinterpret_cast<int*>(g_known[k].object + kNumber) = g_pads[k].number = to[k];
    }
}

// ---------------------------------------------------------------- who gets which pad, as the game reads controllers.xml

void (*g_log)(const char*, ...);
bool g_chosen;
std::vector<tl::PlannedPad> g_planned;
std::vector<tl::PadChoice> g_choice;

void choose() {
    g_chosen = true;
    g_planned.clear();
    g_choice.clear();
    for (int& held : g_held) held = -1;
    BYTE** first;
    int n;
    if (!gameDevices(first, n)) return;
    g_started = true;
    g_checked = GetTickCount();
    scan(first, n, g_log);
    correctSlots(g_log);
    char text[1024] = "";
    const DWORD got = GetEnvironmentVariableA(tl::kPlannedPadsVar, text, sizeof text);
    g_planned = tl::parsePlanned(got < sizeof text ? text : "");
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
        if (g_planned[i].id != at<tl::Guid>(&id) || g_choice[i].pad < 0) continue;
        if (g_planned[i].keyboard && !forMenus) break; // it keeps its keys, next to the pad
        // Controls made for another kind of pad aren't taken. handOut gives it the usual ones.
        return forMenus || g_choice[i].ownBindings ? g_known[g_choice[i].pad].object : nullptr;
    }
    return reinterpret_cast<BYTE*(__cdecl*)(GUID)>(kFindDevice)(id);
}
BYTE* __cdecl findForMenus(GUID id) { return chosenFor(id, true); }
BYTE* __cdecl findForRaces(GUID id) { return chosenFor(id, false); }

struct Left { BYTE **first, **last; }; // the devices no player has yet

// Gives a player the usual controls of a pad next to what isn't a pad's, the keyboard's.
void giveUsual(BYTE* controls, BYTE* pad) {
    std::vector<Control> keys[2];
    for (int l = 0; l < 2; l++) {
        const auto *e = at<const Control*>(controls, kLists[l].list), *end = at<const Control*>(controls, kLists[l].list + 4);
        for (; e && e < end; e++)
            if (e->device && !isPad(e->device)) keys[l].push_back(*e);
    }
    reinterpret_cast<void(__cdecl*)(BYTE*, BYTE*)>(kPadControls)(controls, pad);
    for (int l = 0; l < 2; l++)
        for (const Control& k : keys[l])
            reinterpret_cast<int(__thiscall*)(BYTE*, BYTE*, int, int, int, int)>(kLists[l].add)(controls, k.device, k.button, k.channel, k.kind, k.way);
}

void __stdcall handOut(Left* left) {
    if (!g_chosen) choose();
    for (size_t i = 0; i < g_choice.size(); i++)
        if (BYTE* controls = raceControls(int(i)); controls && g_choice[i].pad >= 0 && !g_choice[i].ownBindings)
            giveUsual(controls, g_known[g_choice[i].pad].object);
    // The pads that are left, in order, and everything that isn't a pad. The list only gets shorter.
    BYTE** to = left->first;
    for (BYTE** d = left->first; d < left->last; d++) {
        bool known = false;
        for (const Known& k : g_known) known |= k.object == *d;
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
    const int k = menuPad(i);
    return k < 0 ? Player{} : Player{Input::Pad, g_known[k].family, g_pads[k].number};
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
        int k = menuPad(i);
        if (k >= 0 && !g_pads[k].xinputPath) k = -1;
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
        if (g_held[i] >= 0) wsprintfA(slot, ", controller %d, slot %d", g_held[i] + 1, g_pads[g_held[i]].number);
        log("player %d: %s%s", i + 1, p.input == Input::Pad ? tl::padFamilyName(p.family) : p.input == Input::Keyboard ? "keyboard" : "none", slot);
    }
}

Player lead() { return player(global<BYTE>(kStarted) ? global<int>(kLead) : 0); }

int raceSlot(int player) {
    const BYTE* pad = padIn(raceControls(player));
    return pad && at<DWORD>(pad) == kXInputPadClass ? at<int>(pad, kNumber) : -1;
}

Player player(int i) { return i >= 0 && i < 4 ? g_players[i] : Player{}; }

} // namespace pads
