#include "pad_icons.h"
#include "icon_sheet.h"
#include "pads.h"

#include <atomic>
#include <string.h>

namespace pad_icons {
namespace {

using icons::Set;
Log g_log;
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
    IDirect3DTexture9* made[4] = {}; // by Set, less one
    bool tried[4] = {};
    int knew[4] = {-1, -1, -1, -1}; // for a copy with Nintendo icons missing: how many were known then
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
            if (!e->tried[k] || (e->knew[k] >= 0 && e->knew[k] != icons::learned())) {
                e->tried[k] = true;
                if (e->made[k]) e->made[k]->Release();
                bool all = true;
                e->made[k] = make(dev, static_cast<IDirect3DTexture9*>(t), set, all);
                e->knew[k] = all ? -1 : icons::learned();
            }
            if (e->made[k]) use = e->made[k];
        }
        LeaveCriticalSection(&g_lock);
        return use;
    }
    return t;
}

void update() {
    static const char* const names[] = {"the game's own", "PlayStation 4", "PlayStation 5", "Nintendo", "Nintendo, Steam layout"};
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
    if (s == g_set) return;
    g_set = s;
    g_log("button icons: %s", names[int(s)]);
}

} // namespace pad_icons
