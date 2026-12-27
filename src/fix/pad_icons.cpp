#include "pad_icons.h"
#include "icon_sheet.h"
#include "controls.h"
#include "pads.h"
#include "platform/picture_file.h"

#include <atomic>
#include <string.h>

namespace pad_icons {
namespace {

using icons::Set;
Log g_log;
constexpr int kSets = int(Set::SteamMenu);
std::atomic<Set> g_set{Set::Game};

// A texture that may be one of the game's icon sheets. The game's texture owns it, as private data, so it goes when the texture does.
struct Entry;
CRITICAL_SECTION g_lock;
constexpr int kMax = 256;
std::atomic<IDirect3DBaseTexture9*> g_tex[kMax];
Entry* g_entry[kMax];
std::atomic<int> g_used{0};

const GUID kTag = {0x5d1b3f0a, 0x7c52, 0x4e0e, {0x9a, 0x11, 0x54, 0x46, 0x49, 0x43, 0x4f, 0x4e}};

struct Entry final : IUnknown {
    LONG refs = 1;
    int slot = -1;
    IDirect3DTexture9* made[kSets] = {}; // by Set, less one
    bool tried[kSets] = {};
    int knew[kSets]; // for a copy that may need making again: the state of the pictures then (stateOf), else -1
    Entry() { for (int& k : knew) k = -1; }
    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID, void** out) override { *out = nullptr; return E_NOINTERFACE; }
    ULONG STDMETHODCALLTYPE AddRef() override { return InterlockedIncrement(&refs); }
    ULONG STDMETHODCALLTYPE Release() override {
        const LONG n = InterlockedDecrement(&refs);
        if (n) return n;
        EnterCriticalSection(&g_lock);
        if (slot >= 0) {
            g_tex[slot] = nullptr;
            g_entry[slot] = nullptr;
        }
        LeaveCriticalSection(&g_lock);
        for (IDirect3DTexture9* t : made)
            if (t) t->Release();
        delete this;
        return 0;
    }
};

int g_given[2]; // how often Steam's pictures changed, for either set
bool isSteam(Set s) { return s >= Set::SteamRace; }
int stateOf(Set s) { return icons::learned() + (isSteam(s) ? g_given[int(s) - int(Set::SteamRace)] * 100 : 0); }

IDirect3DTexture9* make(IDirect3DDevice9* dev, IDirect3DTexture9* from, Set set, bool& all) {
    D3DSURFACE_DESC d;
    D3DLOCKED_RECT a, b;
    IDirect3DTexture9* t = nullptr;
    if (FAILED(from->GetLevelDesc(0, &d)) || FAILED(from->LockRect(0, &a, nullptr, D3DLOCK_READONLY))) return nullptr;
    if (set >= Set::Nintendo) icons::learn(static_cast<BYTE*>(a.pBits), a.Pitch, d.Width, d.Height);
    const int sheet = icons::recognise(static_cast<BYTE*>(a.pBits), a.Pitch, d.Width, d.Height);
    if (sheet >= 0 && SUCCEEDED(dev->CreateTexture(d.Width, d.Height, 1, 0, d.Format, D3DPOOL_MANAGED, &t, nullptr))) {
        if (SUCCEEDED(t->LockRect(0, &b, nullptr, 0))) {
            for (UINT y = 0; y < d.Height / 4; y++)
                memcpy(static_cast<BYTE*>(b.pBits) + y * b.Pitch, static_cast<BYTE*>(a.pBits) + y * a.Pitch, d.Width * 4);
            all = icons::repaint(sheet, set, static_cast<BYTE*>(b.pBits), b.Pitch);
            t->UnlockRect(0);
            g_log("icon sheet %d, %ux%u: repainted%s", sheet, d.Width, d.Height, all ? "" : " in part");
        } else {
            t->Release();
            t = nullptr;
        }
    }
    from->UnlockRect(0);
    return t;
}

} // namespace

void install(Log log) {
    InitializeCriticalSection(&g_lock);
    g_log = log;
}

void created(IDirect3DTexture9* t, UINT w, UINT h, D3DFORMAT f, D3DPOOL pool) {
    // Its contents come later, so all that can be told yet is whether it could be a sheet.
    if (f != D3DFMT_DXT3 || pool != D3DPOOL_MANAGED || !icons::isSheetSize(w, h)) return;
    auto* e = new Entry;
    EnterCriticalSection(&g_lock);
    int slot = 0;
    while (slot < kMax && g_entry[slot]) slot++;
    if (slot < kMax && SUCCEEDED(t->SetPrivateData(kTag, static_cast<IUnknown*>(e), sizeof(IUnknown*), D3DSPD_IUNKNOWN))) {
        e->slot = slot;
        g_entry[slot] = e;
        g_tex[slot] = t;
        if (slot >= g_used) g_used = slot + 1;
    }
    LeaveCriticalSection(&g_lock);
    e->Release(); // the texture holds it now, or nobody does
}

IDirect3DBaseTexture9* pick(IDirect3DDevice9* dev, IDirect3DBaseTexture9* t) {
    const Set set = g_set;
    if (!t || set == Set::Game) return t;
    for (int i = 0, n = g_used; i < n; i++) {
        if (g_tex[i] != t) continue;
        EnterCriticalSection(&g_lock);
        IDirect3DBaseTexture9* use = t;
        if (Entry* e = g_tex[i] == t ? g_entry[i] : nullptr) {
            const int k = int(set) - 1;
            if (!e->tried[k] || (e->knew[k] >= 0 && e->knew[k] != stateOf(set))) {
                e->tried[k] = true;
                if (e->made[k]) e->made[k]->Release();
                bool all = true;
                e->made[k] = make(dev, static_cast<IDirect3DTexture9*>(t), set, all);
                e->knew[k] = all && !isSteam(set) ? -1 : stateOf(set);
            }
            if (e->made[k]) use = e->made[k];
        }
        LeaveCriticalSection(&g_lock);
        return use;
    }
    return t;
}

namespace {

using tl::steam::Action;
using tl::steam::Part;

// The action whose button an icon shows. The triggers and the right stick are only ever shown for racing.
const Action* actionFor(icons::Role role, tl::steam::Set set) {
    using namespace tl::steam::xbutton;
    static constexpr struct { Part part; uint16_t button; } kParts[icons::kRoles] = {
        {Part::Button, A}, {Part::Button, B}, {Part::Button, X}, {Part::Button, Y}, {Part::Button, LB}, {Part::Button, RB},
        {Part::LeftTrigger, 0}, {Part::RightTrigger, 0}, {Part::Button, Start}, {Part::Button, Back},
        {Part::LeftStick, 0}, {Part::LeftStick, 0}, {Part::LeftStick, 0}, {Part::LeftStick, 0}, {Part::LeftStick, 0},
        {Part::RightStick, 0}, {Part::LeftStick, 0}, {Part::RightStick, 0}, {Part::Button, L3}};
    if (role == icons::kZL || role == icons::kZR || role == icons::kRAll || role == icons::kRPlain) set = tl::steam::Set::Race;
    for (const Action& a : tl::steam::actions())
        if (a.set == set && a.part == kParts[role].part && a.button == kParts[role].button) return &a;
    return nullptr;
}

// Steam's file for a control has relatives: a stick with one arrow, and a trigger without the mark for pressing it half.
std::string better(const std::string& file, icons::Role role) {
    static const char* const kWay[] = {"_up", "_down", "_left", "_right"};
    const size_t end = file.rfind('_');
    if (end == std::string::npos) return file;
    std::string to = file;
    if (end > 5 && !file.compare(end - 5, 5, "_soft"))
        to.erase(end - 5, 5);
    else if (role >= icons::kLUp && role <= icons::kLRight && end > 5 && !file.compare(end - 5, 5, "stick"))
        to.insert(end, kWay[role - icons::kLUp]);
    else
        return file;
    wchar_t wide[1024];
    const bool there = MultiByteToWideChar(CP_UTF8, 0, to.c_str(), -1, wide, 1024) && GetFileAttributesW(wide) != INVALID_FILE_ATTRIBUTES;
    return there ? to : file;
}

// Asks Steam what player 1's controller has on each icon's action. The player can change that at any time.
void ask(const tl::steam::Controller& c, Set family) {
    if (c.away) return;
    static struct { std::uint64_t controller; Set family; int origin[icons::kRoles]; } was[2];
    static DWORD asked;
    if (was[0].controller == c.handle && was[0].family == family && GetTickCount() - asked < 500) return;
    asked = GetTickCount();
    for (int n = 0; n < 2; n++) {
        const Set to = n ? Set::SteamMenu : Set::SteamRace;
        const bool fresh = was[n].controller != c.handle || was[n].family != family;
        bool changed = fresh;
        for (int r = 0; r < icons::kRoles; r++) {
            const auto role = icons::Role(r);
            const Action* a = actionFor(role, n ? tl::steam::Set::Menu : tl::steam::Set::Race);
            // A trigger can be on its button instead.
            int origin = a ? controls::steam().origin(c, *a) : 0;
            if (!origin && (role == icons::kZL || role == icons::kZR))
                for (const Action& b : tl::steam::actions())
                    if (!origin && b.set == tl::steam::Set::Race && b.part == a->part) origin = controls::steam().origin(c, b);
            if (!fresh && origin == was[n].origin[r]) continue;
            was[n].origin[r] = origin;
            changed = true;
            const std::string file = controls::steam().glyph(origin, tl::steam::Client::Style::Dark);
            const auto mark = tl::steam::ownMark(file); // the drawn icon is better
            const bool drawn = (role == icons::kPlus && mark == tl::steam::OwnMark::Start) || (role == icons::kMinus && mark == tl::steam::OwnMark::Select);
            const tl::PictureFile p = file.empty() || drawn ? tl::PictureFile{} : tl::readPicture(better(file, role));
            icons::give(to, role, p.w, p.h, p.w ? p.bgra.data() : nullptr);
            if (origin && !drawn && !p.w) g_log("Steam's picture %d can't be read: %s", origin, file.c_str());
        }
        if (!changed) continue;
        was[n].controller = c.handle;
        was[n].family = family;
        icons::otherwise(to, family);
        g_given[n]++;
    }
}

} // namespace

void update() {
    static const char* const names[] = {"the game's own", "PlayStation 4", "PlayStation 5", "Nintendo", "Nintendo, Steam layout", "Steam's", "Steam's, for the menus"};
    const pads::Player p = pads::lead();
    Set s = Set::Game;
    if (p.input == pads::Input::Pad)
        switch (p.family) {
        case tl::PadFamily::PlayStation: s = Set::PlayStation5; break;
        case tl::PadFamily::PlayStation4: s = Set::PlayStation4; break;
        case tl::PadFamily::Nintendo: s = Set::Nintendo; break;
        case tl::PadFamily::NintendoSteam: s = Set::NintendoSteam; break;
        case tl::PadFamily::Xbox: break;
        }
    if (p.input == pads::Input::Pad)
        if (const tl::steam::Controller* c = controls::controllerIn(p.slot)) {
            EnterCriticalSection(&g_lock);
            ask(*c, s);
            LeaveCriticalSection(&g_lock);
            s = controls::set() == tl::steam::Set::Race ? Set::SteamRace : Set::SteamMenu;
        }
    if (s == g_set) return;
    g_set = s;
    g_log("button icons: %s", names[int(s)]);
}

} // namespace pad_icons
