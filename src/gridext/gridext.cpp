// Character select: room for every tile the menu code can handle (34 racers + random), in memory only.
//
// The code counts tiles up to 35 but the menu layout stops at CHAR_30, has no 2- or 3-wide random tile for the last
// row, and no cursor positions there. Before the game builds the menu, this registers the missing elements next to
// its own. Each new one is an existing one from the row above, moved by the step the layout itself uses between those
// two rows, so nothing is hard-coded per language or per screen. A layout that already has them is left alone.
#include <windows.h>
#include <wchar.h>
#include <stdio.h>
#include <string.h>
#include <algorithm>
#include <map>
#include "../fix/block_online.h"
#include "../fix/data_folder.h"
#include <string>
#include <vector>
#include "miku.h"
typedef DWORD u32;
const u32 CALLSITE = 0x4937d0;                                                      // the one call that builds a menu screen

struct Key { u32 label, time; int f2; float x, y, sx, sy; u32 a, b, c; };             // one keyframe, 0x28 bytes
struct Anim { u32 name; Key* keys; u32 count; float w, h; };                          // one element's keyframes, sorted by name
struct Scene;
struct Object { u32 name, type; u32* rec; Scene* owner; };
struct Table { Table *next, *prev; u32 count; u32* disp; Object* obj; };              // hash table of elements; a scene has a list of them
struct Scene { BYTE pad[0x2b4]; u32 animCount; Anim* anims; Table *first, *last; };
static_assert(sizeof(Key) == 0x28 && sizeof(Anim) == 0x14 && offsetof(Scene, first) == 0x2bc);
const u32 GROUP = 0x504f5247, TEXTURE = 0x52545854;                                   // "GROP", "TXTR"

static FILE* logFile;
#define LOG(...) do { if (logFile) { fprintf(logFile, __VA_ARGS__); fputc('\n', logFile); fflush(logFile); } } while (0)

static u32 hashOf(const char* s) { return ((u32(__cdecl*)(const char*))0x493530)(s); }
static u32 id(const std::string& screen, const char* fmt, int n = 0) { char b[96]; snprintf(b, 96, fmt, n); return hashOf((screen + "\\" + b).c_str()); }

static Object* find(Scene* s, u32 h) {
    for (Table* t = s->first; t; t = t->next) if (t->count) { Object* o = t->obj + (t->disp[h % t->count] ^ h) % t->count; if (o->name == h) return o; }
    return nullptr;
}
static const Anim* anim(const Scene* s, u32 h) {
    const Anim* e = s->anims + s->animCount; const Anim* a = std::lower_bound((const Anim*)s->anims, e, h, [](const Anim& x, u32 v) { return x.name < v; });
    return a != e && a->name == h ? a : nullptr;
}

struct Extra { Scene* scene; Table table; std::vector<BYTE*> blocks; };                // everything added to one scene
static std::vector<Extra*> live, retired;
static BYTE* block(Extra* e, size_t n) { BYTE* p = (BYTE*)calloc(1, n + 16); e->blocks.push_back(p); return p; }

struct Build {
    Scene* s; Extra* e; std::map<u32, Object> objects; std::map<u32, Anim> anims;

    bool tree(u32 h, std::vector<Object*>& out) {
        Object* o = find(s, h); if (!o || (o->type != GROUP && o->type != TEXTURE) || !anim(s, h)) return false;
        out.push_back(o); if (o->type != GROUP) return true;
        for (u32 i = 0; i < o->rec[7]; i++) if (!tree(((u32*)o->rec[8])[i], out)) return false;
        return true;
    }
    // Adds a copy of `src`, moved by the difference between `from` and `to`. names: old hash -> new hash where code looks them up.
    bool clone(u32 src, u32 from, u32 to, std::map<u32, u32> names, u32 salt) {
        std::vector<Object*> a, b, c;
        if (!tree(src, a) || !tree(from, b) || !tree(to, c) || a.size() != b.size() || a.size() != c.size()) return false;
        for (auto* o : a) if (!names.count(o->name)) { u32 h = (o->name ^ salt * 0x9e3779b1u) * 0x01000193u; while (!h || find(s, h) || objects.count(h)) h++; names[o->name] = h; }
        std::vector<Anim> made;
        for (size_t i = 0; i < a.size(); i++) {
            const Anim *x = anim(s, a[i]->name), *y = anim(s, b[i]->name), *z = anim(s, c[i]->name);
            if (a[i]->type != b[i]->type || a[i]->type != c[i]->type || x->count != y->count || x->count != z->count || x->count > 1000) return false;
            Key* k = (Key*)block(e, x->count * sizeof(Key));
            for (u32 j = 0; j < x->count; j++) {
                k[j] = x->keys[j]; k[j].label = z->keys[j].label; k[j].time += z->keys[j].time - y->keys[j].time;
                k[j].x += z->keys[j].x - y->keys[j].x; k[j].y += z->keys[j].y - y->keys[j].y;
            }
            made.push_back({names[a[i]->name], k, x->count, x->w, x->h});
        }
        for (size_t i = 0; i < a.size(); i++) {
            u32 words = a[i]->type == GROUP ? 10 : 15, *r = (u32*)block(e, words * 4); memcpy(r, a[i]->rec, words * 4);
            for (u32 j = 0; j < words; j++) if (!(a[i]->type == GROUP && j == 8)) { auto n = names.find(r[j]); if (n != names.end()) r[j] = n->second; }
            if (a[i]->type == GROUP) { u32* kids = (u32*)block(e, r[7] * 4 + 4); for (u32 j = 0; j < r[7]; j++) kids[j] = names[((u32*)a[i]->rec[8])[j]]; r[8] = (u32)kids; }
            u32 h = names[a[i]->name]; objects[h] = {h, a[i]->type, r, s}; anims[h] = made[i];
        }
        return true;
    }
    // Adds keyframes to an existing element (the cursor's stops).
    void stops(u32 h, const std::vector<Key>& add) {
        const Anim* a = anim(s, h); if (!a || add.empty()) return; Key* k = (Key*)block(e, (a->count + add.size()) * sizeof(Key));
        memcpy(k, a->keys, a->count * sizeof(Key)); memcpy(k + a->count, add.data(), add.size() * sizeof(Key));
        anims[h] = {h, k, u32(a->count + add.size()), a->w, a->h};
    }
};
static const Key* key(const Anim* a, u32 label) { for (u32 i = 0; a && i < a->count; i++) if (a->keys[i].label == label) return a->keys + i; return nullptr; }
static u32 pos(int n) { char b[16]; snprintf(b, 16, "POS_%d", n); return hashOf(b); }

static bool screen(Build& b, const std::string& q, std::vector<u32>& kids) {
    static const char* cell[] = {"CHAR_%d_MOVE", "CHAR_%d", "CHAR_STATE_%d", "CHAR_GLOW_%d", "MAXED_ICON_%d", "PROGRESS_%d", "FLARE_%d"};
    static const char* wide[] = {"CHAR_%s_COL_MOVE", "CHAR_%s_COL", "FLARE_%s_COL", "BUTTON_%s_COL_SPEC"};
    for (int i = 31; i < 35; i++) {
        std::map<u32, u32> n; for (auto f : cell) n[id(q, f, i - 5)] = id(q, f, i);
        if (!b.clone(id(q, "CHAR_%d_MOVE", i - 5), id(q, "CHAR_25_MOVE"), id(q, "CHAR_30_MOVE"), n, i)) return false;
        kids.push_back(id(q, "CHAR_%d_MOVE", i));
    }
    for (int w = 2; w < 4; w++) {
        std::map<u32, u32> n; char from[16], to[16], x[48], y[48]; snprintf(from, 16, "BOTTOM_%d", w); snprintf(to, 16, "EXTRA_%d", w);
        for (auto f : wide) { snprintf(x, 48, f, from); snprintf(y, 48, f, to); n[id(q, x)] = id(q, y); }
        snprintf(x, 48, wide[0], from); snprintf(y, 48, wide[0], to);
        if (!b.clone(id(q, x), id(q, "CHAR_BOTTOM_4_COL_MOVE"), id(q, "CHAR_EXTRA_4_COL_MOVE"), n, 40 + w)) return false;
        kids.push_back(id(q, y));
    }
    static const char* cursor[] = {"HILITE_P1_1_POS", "HILITE_P1_2_POS", "HILITE_P1_3_POS", "HILITE_P1_4_POS", "HILITE_P2_1_POS", "HILITE_P2_2_POS", "HILITE_P3_POS", "HILITE_P4_POS"};
    for (auto f : cursor) {
        const Anim* a = anim(b.s, id(q, f)); if (!a) continue; const Key* row = key(a, pos(30)); if (!row) continue;
        u32 t = 0; for (u32 i = 0; i < a->count; i++) t = std::max(t, a->keys[i].time); std::vector<Key> add;
        for (int i = 31; i < 35; i++) { const Key* k = key(a, pos(i - 5)); if (key(a, pos(i)) || !k) continue; Key n = *k; n.label = pos(i); n.time = ++t; n.y = row->y; add.push_back(n); }
        b.stops(id(q, f), add);
    }
    for (int p = 1; p < 5; p++) {
        char f[32]; sprintf(f, "HILITE_P%d_4_COL_POS", p); const Anim* a = anim(b.s, id(q, f)); const Key *k1 = key(a, pos(1)), *k3 = key(a, pos(3)); if (!k1 || !k3) continue;
        for (int w = 2; w < 4; w++) { sprintf(f, "HILITE_P%d_%d_COL_POS", p, w); const Anim* c = anim(b.s, id(q, f)); const Key* k = key(c, pos(1)); if (!k || key(c, pos(3))) continue;
            Key n = *k; n.label = pos(3); n.time = k3->time; n.x += k3->x - k1->x; n.y += k3->y - k1->y; b.stops(id(q, f), {n}); }
    }
    return true;
}

// A hash table the game's own lookup can read: slot = (disp[h % n] ^ h) % n, every name in its own slot.
static bool makeTable(Extra* e, const std::map<u32, Object>& all) {
    for (u32 n = all.size() * 2 + 1; n < all.size() * 2 + 400; n += 2) {
        std::vector<std::vector<const Object*>> bucket(n); for (auto& o : all) bucket[o.first % n].push_back(&o.second);
        std::vector<u32> order(n), disp(n); for (u32 i = 0; i < n; i++) order[i] = i;
        std::stable_sort(order.begin(), order.end(), [&](u32 x, u32 y) { return bucket[x].size() > bucket[y].size(); });
        std::vector<const Object*> slot(n); bool ok = true;
        for (u32 i : order) { if (bucket[i].empty()) break; bool placed = false;
            for (u32 d = 0; d < 0x20000 && !placed; d++) { std::vector<u32> at; for (auto* o : bucket[i]) { u32 p = (d ^ o->name) % n; if (slot[p] || std::count(at.begin(), at.end(), p)) break; at.push_back(p); }
                if (at.size() == bucket[i].size()) { for (size_t j = 0; j < at.size(); j++) slot[at[j]] = bucket[i][j]; disp[i] = d; placed = true; } }
            if (!placed) { ok = false; break; } }
        if (!ok) continue;
        e->table.count = n; e->table.disp = (u32*)block(e, n * 4); memcpy(e->table.disp, disp.data(), n * 4); e->table.obj = (Object*)block(e, n * sizeof(Object));
        for (u32 i = 0; i < n; i++) if (slot[i]) e->table.obj[i] = *slot[i];                // empty slots keep name 0, which no element has
        return true;
    }
    return false;
}
static void destroy(Extra* e) { for (auto* p : e->blocks) free(p); delete e; }

// The group under `h` that directly holds element `kid`.
static Object* holder(Scene* s, u32 h, u32 kid) {
    Object* o = find(s, h); if (!o || o->type != GROUP) return nullptr;
    for (u32 i = 0; i < o->rec[7]; i++) if (((u32*)o->rec[8])[i] == kid) return o;
    for (u32 i = 0; i < o->rec[7]; i++) if (Object* r = holder(s, ((u32*)o->rec[8])[i], kid)) return r;
    return nullptr;
}
// The game is about to build a screen from `piece`; its scene is at +0x34.
extern "C" __attribute__((used)) void __cdecl gridExtend(BYTE* piece) {
    if (piece[0x2c] == 1) return;
    Scene* s = *(Scene**)(piece + 0x34); if (!s || !s->first || !s->anims) return;
    Extra* e = nullptr; Build b{}; std::vector<std::pair<Object*, std::vector<u32>>> grids;
    for (const char* q : {"CHARACTER_SELECT", "CHAR_SELECT_MULTIPLAYER"}) {
        Object* g = holder(s, id(q, "GRID_POS"), id(q, "CHAR_30_MOVE")); if (!g || find(s, id(q, "CHAR_31_MOVE"))) continue;
        if (!e) { for (auto* r : retired) destroy(r); retired.clear(); e = new Extra{}; e->scene = s; b.s = s; b.e = e; }
        std::vector<u32> kids; if (!screen(b, q, kids)) { LOG("%s: layout is not the expected one, left alone", q); destroy(e); return; }
        grids.push_back({g, kids});
    }
    if (!e) return;
    if (!makeTable(e, b.objects)) { LOG("no hash table found, left alone"); destroy(e); return; }
    std::map<u32, Anim> all; for (u32 i = 0; i < s->animCount; i++) all[s->anims[i].name] = s->anims[i];
    if (all.size() != s->animCount) { LOG("duplicate keyframe names, left alone"); destroy(e); return; }
    for (auto& a : b.anims) all[a.first] = a.second;
    Anim* list = (Anim*)block(e, all.size() * sizeof(Anim)); size_t n = 0; for (auto& a : all) list[n++] = a.second;
    // Nothing of the game's was touched up to here.
    for (auto& g : grids) { u32* r = g.first->rec; u32* k = (u32*)block(e, (r[7] + g.second.size()) * 4); memcpy(k, (void*)r[8], r[7] * 4); memcpy(k + r[7], g.second.data(), g.second.size() * 4); r[8] = (u32)k; r[7] += g.second.size(); }
    s->anims = list; s->animCount = n;
    e->table.next = s->first; e->table.prev = nullptr; s->first->prev = &e->table; s->first = &e->table; live.push_back(e);
    LOG("scene %p: %u elements added on %u screens, %u keyframe sets, table of %lu", (void*)s, (unsigned)b.objects.size(), (unsigned)grids.size(), (unsigned)b.anims.size(), e->table.count);
}
// The game drops the layout: take ours out too. Freed at the next build, since elements may still point at it.
extern "C" __attribute__((used)) void __cdecl gridDrop(Table* t, Scene* s) {
    if (!s) return;
    for (size_t i = 0; i < live.size(); i++) { Extra* e = live[i]; if (e->scene != s || e->table.next != t) continue;
        t->prev = e->table.prev; if (e->table.prev) e->table.prev->next = t; else s->first = t;
        retired.push_back(e); live.erase(live.begin() + i); LOG("scene %p dropped", (void*)s); return; }
}
static void show(u32 h, bool on) {
    void* ui = *(void**)0xe9a3fc; void* o = ((void*(__thiscall*)(void*))(*(u32**)ui)[0x13c / 4])(ui);
    ((void(__thiscall*)(void*, u32, int))(on ? 0x493b10 : 0x493b60))(o, h, 1);
}
// Random tile for 32 and 33 racers, as the game does it for 30 and 31.
extern "C" __attribute__((used)) void __cdecl gridWide(const char* prefix, BYTE* screenObj, u32 n) {
    bool both = screenObj[0x49c]; std::string q = prefix; int w = 35 - (int)n;
    for (int i = 2; i < 4; i++) { show(id(q, "CHAR_EXTRA_%d_COL_MOVE", i), i == w); if (both) show(id("CHARACTER_SELECT", "CHAR_EXTRA_%d_COL_MOVE", i), i == w); }
    if (w != 2 && w != 3) return;
    void* buttons = *(void**)(*(BYTE**)0xe9a410 + 0x100);
    ((void(__thiscall*)(void*, u32, u32, int, u32))0x747fb0)(buttons, id(both ? "CHARACTER_SELECT" : q, "BUTTON_EXTRA_%d_COL_SPEC", w), n, 1, 0xa0000000);
}
__attribute__((naked)) static void buildThunk() { asm("pushal; pushl %eax; call _gridExtend; addl $4, %esp; popal; pushl $0x498aa0; ret"); }
__attribute__((naked)) static void dropThunk() { asm("pushal; movl 0x24(%esp), %eax; movl 0x2c(%esp), %ecx; pushl %ecx; pushl %eax; call _gridDrop; addl $8, %esp; popal; pushl $0x4efa50; ret"); }
__attribute__((naked)) static void switchThunk() {                                     // eax = tile count - 0x16
    asm("pushal; addl $0x16, %eax; pushl %eax; pushl %ebx; pushl %edi; call _gridWide; addl $12, %esp; popal;"
        "cmpl $9, %eax; ja 1f; jmp *0x849d4c(,%eax,4); 1: pushl $0x849b7a; ret"); }

static void poke(u32 at, const void* p, size_t n) { DWORD o; VirtualProtect((void*)at, n, PAGE_EXECUTE_READWRITE, &o); memcpy((void*)at, p, n); VirtualProtect((void*)at, n, o, &o); FlushInstructionCache(GetCurrentProcess(), (void*)at, n); }
static bool ready() { static const BYTE sw[9] = {0x83, 0xf8, 0x09, 0x0f, 0x87, 0x70, 0x05, 0, 0}; BYTE* c = (BYTE*)CALLSITE;
    return !memcmp((void*)0x849601, sw, 9) && *c == 0xe8 && *(u32*)(c + 1) == 0x498aa0 - (CALLSITE + 5) && *(u32*)0xab41ec == 0x4efa50; }
// Post-race rewards and versus screens: for the Mii alone, the game swaps the racer's picture for the console player's own
// Mii, or else its minimap icon. Neither is in those screens' sheets on PC, so the layout's placeholder stayed (Wreck-It
// Ralph). Jump over the swap: the usual picture is already loaded there.
static void miiPicture() {
    static const struct { u32 at; BYTE n, old[6], now[6]; } p[] = {
        {0x82087c, 6, {0x0f, 0x85, 0x99, 0, 0, 0}, {0xe9, 0x9a, 0, 0, 0, 0x90}},      // rewards: picture
        {0x81fcaf, 2, {0x75, 0x78}, {0xeb, 0x78}},                                    // rewards: its position, shifted for the swap
        {0x768aed, 2, {0x75, 0x09}, {0xeb, 0x09}}, {0x768fff, 2, {0x75, 0x0b}, {0xeb, 0x0b}}, {0x769095, 2, {0x75, 0x09}, {0xeb, 0x09}} };  // versus
    for (auto& e : p) if (memcmp((void*)e.at, e.old, e.n)) { LOG("Mii picture: unexpected code at %lx, left alone", e.at); return; }
    for (auto& e : p) poke(e.at, e.now, e.n);
    LOG("Mii picture: ok");
}
static void note(const char* f, ...) { if (!logFile) return; va_list a; va_start(a, f); vfprintf(logFile, f, a); va_end(a); fputc('\n', logFile); fflush(logFile); }
static void install() {
    if (!ready()) { LOG("unknown game version, nothing patched"); return; }
    // Online play is off whenever the racers are in, patch on or off (block_online.h).
    if (!online::block()) { LOG("online play: unexpected code, nothing patched"); return; }
    LOG("online play: off");
    BYTE j[9] = {0xe9, 0, 0, 0, 0, 0x90, 0x90, 0x90, 0x90}; *(u32*)(j + 1) = (u32)switchThunk - (0x849601 + 5); poke(0x849601, j, 9);
    u32 d = (u32)dropThunk; poke(0xab41ec, &d, 4);
    u32 r = (u32)buildThunk - (CALLSITE + 5); poke(CALLSITE + 1, &r, 4); LOG("installed"); miiPicture();
    miku::install(note, poke);
}
// Patch from the game's first use of SHGetFolderPathW: on its main thread, after the exe has unpacked itself. From another
// thread, poke() could put back the unpacker's own page protection, and the game then crashed running that page.
// Transformed Fix hooks the same import; whichever comes second calls the first.
static HRESULT(WINAPI* getFolder)(HWND, int, HANDLE, DWORD, LPWSTR);
static HRESULT WINAPI firstCall(HWND w, int id, HANDLE t, DWORD f, LPWSTR path) {
    static bool done; if (!done) { done = true; install(); }
    return getFolder(w, id, t, f, path);
}
static bool hookGetFolder() {
    BYTE* base = (BYTE*)GetModuleHandleW(0); auto nt = (IMAGE_NT_HEADERS*)(base + ((IMAGE_DOS_HEADER*)base)->e_lfanew);
    auto d = (IMAGE_IMPORT_DESCRIPTOR*)(base + nt->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_IMPORT].VirtualAddress);
    for (; d->Name; d++) { if (!d->OriginalFirstThunk) continue;
        auto n = (IMAGE_THUNK_DATA*)(base + d->OriginalFirstThunk), f = (IMAGE_THUNK_DATA*)(base + d->FirstThunk);
        for (; n->u1.AddressOfData; n++, f++) {
            if (IMAGE_SNAP_BY_ORDINAL(n->u1.Ordinal) || strcmp((char*)((IMAGE_IMPORT_BY_NAME*)(base + n->u1.AddressOfData))->Name, "SHGetFolderPathW")) continue;
            getFolder = (decltype(getFolder))f->u1.Function; u32 to = (u32)firstCall; poke((u32)&f->u1.Function, &to, 4); return true; } }
    return false;
}
// Only inside the game: the patch's loader can be loaded by other programs in its folder.
static bool inGame() {
    wchar_t path[MAX_PATH];
    const DWORD n = GetModuleFileNameW(0, path, MAX_PATH);
    if (n == 0 || n >= MAX_PATH) return false;
    const wchar_t* name = wcsrchr(path, L'\\');
    return GetModuleHandleW(0) == (HMODULE)0x400000 && !_wcsicmp(name ? name + 1 : path, L"ASN_App_PcDx9_Final.exe");
}

BOOL WINAPI DllMain(HINSTANCE, DWORD r, LPVOID) {
    if (r != DLL_PROCESS_ATTACH || !inGame()) return TRUE;
#ifdef GRID_LOG
    logFile = user_folder::openLog(user_folder::find(L"").logs, L"gridext");
#endif
    if (!hookGetFolder()) LOG("unknown game version, nothing patched");
    return TRUE;
}
