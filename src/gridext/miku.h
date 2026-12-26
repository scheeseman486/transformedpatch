// Hatsune Miku as an extra racer, in memory only. She takes the place of Charmy Bee, a racer the PC version lists but has
// no files for (racers/miku.cpp puts hers in the patch's own data folder, and its switch turns the entry on). The mod she comes from is made over
// Danica Patrick, so she drives as Danica does: same handling, same engine. Danica herself stays as she is.
#pragma once
#include <windows.h>
#include <string.h>
#include <stdlib.h>
#include <string>
#include <vector>
#include "miku_sounds.h"

namespace miku {
typedef DWORD u32;
static void (*say)(const char*, ...);
static void (*put)(u32 at, const void* p, size_t n);
static u32 hash(const char* s) { return ((u32(__cdecl*)(const char*))0x493530)(s); }

static bool on;                                                                       // she is switched on in the racer list
static u32 me, her, ask[kLineCount], hers[kLineCount];                                // racers, then announcer lines
static volatile LONG mine[kLineCount + 2];                                            // whose sound was asked for last, per line
static char chant[] = "Play_Danica_Chant";                                            // told apart from Danica's by its address

// ---- The racer list: Charmy's row becomes a copy of Danica's, with her own name, files and colours.
struct Field { u32 name, type, value; };
struct Row { u32 count, hash; char name[64]; Field f[1]; };
struct Sheet { u32 hash; char name[64]; u32 count; Row* row[1]; };
static Field* field(Row* r, const char* name) { u32 h = hash(name); for (u32 i = 0; i < r->count; i++) if (r->f[i].name == h) return &r->f[i]; return nullptr; }

static Sheet* __fastcall racers(void* table, void*, const char* name) {
    Sheet* s = ((Sheet*(__thiscall*)(void*, const char*))0x6d4ae0)(table, name);
    Row *a = nullptr, *b = nullptr; on = false;
    for (u32 i = 0; s && i < s->count; i++) { if (s->row[i]->hash == me) a = s->row[i]; if (s->row[i]->hash == her) b = s->row[i]; }
    Field* open = a ? field(a, "AvailableOnPc") : nullptr;
    if (!a || !b || a->count != b->count || !open || !open->value) { say("Miku: off"); return s; }
    static const char* const keep[] = {"CharacterName", "CharacterMayaFile", "CharacterEntity", "CarAnimationFilePrefix", "BoatAnimationFilePrefix",
        "PlaneAnimationFilePrefix", "TransformAnimationFilePrefix", "BrakeLightMaterial", "GridOrder", "NetworkId", "AvailableOnPc", "Unlocked", "Rival",
        "CharSelectIconHash", "CharSelectIconGlowHash", "CharSelectBigIconHash", "MiniMapIcon_Car"};
    std::vector<u32> own; for (auto k : keep) own.push_back(hash(k));
    own.push_back(0x3500bc68);                                                        // the row's own name
    for (u32 i = 0; i < a->count; i++) {
        Field &x = a->f[i], &y = b->f[i]; if (x.name != y.name || x.type != y.type) { say("Miku: unexpected racer list, left alone"); return s; }
    }
    for (u32 i = 0; i < a->count; i++) { bool mineToo = false; for (u32 h : own) mineToo |= a->f[i].name == h; if (!mineToo) a->f[i].value = b->f[i].value; }
    static const struct { const char* name; const char* text; } texts[] = {{"DisplayName", "Hatsune Miku"}, {"RootFEEntity", "charmybeecar"}, {"AudienceChant", chant}};
    for (auto& t : texts) if (Field* f = field(a, t.name)) f->value = (u32)t.text;
    static const struct { const char* name; u32 bits; } colours[] = {{"AllStarEffectColourMulR", 1039726841}, {"AllStarEffectColourMulG", 1062524117}, {"AllStarEffectColourMulB", 1062326738},
        {"AllStarEffectColourAddR", 0}, {"AllStarEffectColourAddG", 0}};               // as the mod sets them
    for (auto& c : colours) if (Field* f = field(a, c.name)) f->value = c.bits;
    if (Field* f = field(a, "ImageListHash")) f->value = hash("charmybee_ImageList");
    if (Field* f = field(a, "ImageUnlockHash")) f->value = hash("charmybee_RaceResults");   // as racers/miku.cpp names it
    if (Field* f = field(a, "CharUnlockAudioHash")) f->value = hash("charmybee_Unlocked");
    if (Field* f = field(a, "Unlocked")) f->value = 1;
    on = true; say("Miku: on");
    return s;
}

// ---- Cars, boats, planes, cameras and weapons: these tables name each racer. Danica's entries are given to Miku as well.
static std::string withMiku(const char* text, u32 size) {
    std::string t(text, size), out; size_t from = 0;
    if (t.find("<charmybee") != std::string::npos) return {};
    for (size_t at = 0; (at = t.find("<danicapatrick", at)) != std::string::npos;) {
        size_t end = t.find_first_of(" >", at); if (end == std::string::npos) return {};
        const std::string tag = t.substr(at + 1, end - at - 1), close = "</" + tag + ">"; size_t stop = t.find(close, end); if (stop == std::string::npos) return {};
        stop += close.size(); const std::string rest = tag.substr(13);
        out.append(t, from, stop - from); out += "<charmybee" + rest; out.append(t, end, stop - close.size() - end); out += "</charmybee" + rest + ">";
        from = at = stop;
    }
    if (!from) return {};
    out.append(t, from, std::string::npos); return out;
}
static void __fastcall parse(void* doc, void*, const char* text, u32 size) {
    auto real = (void(__thiscall*)(void*, const char*, u32))0x42a330; std::string t;
    if (text && size) t = withMiku(text, size);
    if (t.empty()) return real(doc, text, size);
    real(doc, t.data(), t.size());                                                    // every name and value is copied out of the text
    ((const char**)doc)[0x4c / 4] = text; ((u32*)doc)[0x50 / 4] = ((u32*)doc)[0x54 / 4] = size;
}

// ---- Sound rows, found by racer.
static BYTE* seek(u32 range, u32 stride, u32 key) { for (BYTE *p = *(BYTE**)range, *e = *(BYTE**)(range + 4); p < e; p += stride) if (*(u32*)p == key) return p; return nullptr; }
static BYTE* __cdecl engine(u32 racer) { return seek(0xbd0660, 0x20c, on && racer == me ? her : racer); }
static BYTE* __cdecl allStar(u32 racer) { return seek(0xbd0680, 0x60, on && racer == me ? her : racer); }
static BYTE* __cdecl voice(u32 racer) {                                                // her own bank: a copy of Danica's under new numbers
    BYTE* r = seek(0xbd06b0, 0x78, on && racer == me ? her : racer); if (!r || !on || racer != me) return r;
    static u32 v[0x78 / 4]; memcpy(v, r, sizeof v); v[0] = me; v[0x1c] = (u32) "Cvo_CharmyBee"; v[0x1d] = (u32) "CHVO_CharmyBee"; return (BYTE*)v;
}
static BYTE* __cdecl line(u32 name) {                                                  // an announcer line
    for (int i = 0; on && i < kLineCount; i++) { if (name == ask[i]) { mine[i] = 1; name = hers[i]; break; } if (name == hers[i]) mine[i] = 0; }
    return seek(0xbd06d0, 0x1c, name);
}
static BYTE* __cdecl music(u32 racer) { if (racer == me || racer == her) mine[kMusic] = on && racer == me; return engine(racer); }
static u32 __cdecl chantLength(const char* s) { if (!strcmp(s, chant)) mine[kChant] = s == chant; return strlen(s); }
// Lines the game keeps by racer: Danica's stands for Miku's.
static u32 toMine(u32 name) { for (int i = 0; i < kLineCount; i++) if (name == hers[i]) return ask[i]; return name; }
static u32* __fastcall byRacer(void* map, void*, const u32* racer) {
    auto real = (u32*(__thiscall*)(void*, const u32*))0x774200; if (!on || *racer != me) return real(map, racer);
    static u32 name; name = toMine(*real(map, &her)); return &name;
}
extern "C" __attribute__((used)) void __cdecl mikuCrushed(const u32* racer) {
    const u32(*t)[2] = (const u32(*)[2])0xb8aca0; const u32 r = on && *racer == me ? her : *racer;
    for (int i = 0; i < 0x21; i++) if (t[i][0] == r) { if (u32 n = r == *racer ? t[i][1] : toMine(t[i][1])) ((void(__cdecl*)(u32, int, int, int))0x748290)(n, 1, 0, 2000); return; }
}

// ---- Her sounds: sound\miku\ in that folder, her voice bank by name and the rest by number. The announcer lines, chant and All-Star music sit
// in banks she shares with Danica, so hers open in place of Danica's when they were asked for Miku.
static int(__thiscall* openReal)(void*, u32, int, u32*, bool*, void*);
static int(__thiscall* openNamedReal)(void*, const wchar_t*, int, u32*, bool*, void*);
static int openHers(void* io, const wchar_t* name, int mode, u32* flags, bool* sync, void* out) {
    wchar_t path[96]; swprintf(path, 96, L"miku\\%ls", name);
    BYTE* local = (BYTE*)(flags + 4); const BYTE was = *local; *local = 0;             // hers are not filed by language
    // The game's own way to open a loose sound. Asked for it at once it would only say so, without opening it; asked for it later, it opens it now.
    bool s = false; const int r = ((int(__thiscall*)(void*, const wchar_t*, int, u32*, bool*, void*))0x5a0430)(io, path, mode, flags, &s, out);
    *local = was; if (r == 1) *sync = true;
    say("Miku: sound %ls: %s", path, r == 1 ? "ok" : "not opened"); return r;
}
static int __fastcall openSound(void* io, void*, u32 id, int mode, u32* flags, bool* sync, void* out) {
    if (!on || mode || !flags || !sync || flags[0] || !flags[1]) return openReal(io, id, mode, flags, sync, out);
    wchar_t name[24];
    for (auto& s : kSounds) if (s.id == id && mine[s.line]) { swprintf(name, 24, L"%lu.wem", s.file); if (openHers(io, name, mode, flags, sync, out) == 1) return 1; break; }
    bool s = false; const int r = openReal(io, id, mode, flags, &s, out); if (r == 1) { *sync = true; return r; }
    swprintf(name, 24, L"%lu.wem", id); return openHers(io, name, mode, flags, sync, out);   // in none of the game's packs
}
static int __fastcall openNamed(void* io, void*, const wchar_t* name, int mode, u32* flags, bool* sync, void* out) {
    if (on && !mode && name && flags && sync && !_wcsicmp(name, L"Cvo_CharmyBee.bnk")) return openHers(io, name, mode, flags, sync, out);
    return openNamedReal(io, name, mode, flags, sync, out);
}

// ---- Menu pictures. Every sheet that has Danica's gets Miku's as well, under Charmy's names, each on a small texture of its own.
struct Element { u32 name; float uv[8]; u32 texture; };                                // four corners
struct Texture { BYTE* dds; u32 size; };
struct Pictures { u32 count, textures; Texture* texture; Element element[1]; };
struct Cell { u32 like; WORD x, y, w, h; u32 at, size; };                              // in racers/miku.cpp's file: a DDS and the picture's place on it
static std::vector<BYTE> cells;
static struct Added { Pictures *was, *now; std::vector<BYTE> data; }* added[32];
static const struct { u32 like, name; } kPictures[] = {{0x6dc641af, 0xdd99413e}, {0x9fd60e97, 0x01582afd}, {0xa5c6f172, 0x8abf09ce}, {0x4fc6be9c, 0x2048bd9f}, {0xce01a923, 0}};

static void readCells() {
    static bool once; if (once) return; once = true;
    HANDLE f = CreateFileW(data_folder::find(L"fecharacters\\charmybee_fe\\pictures.dat").c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, 0, nullptr); if (f == INVALID_HANDLE_VALUE) { say("Miku: no pictures"); return; }
    DWORD n = GetFileSize(f, nullptr), got = 0; if (n < 8 || n > 4000000) { CloseHandle(f); return; }
    std::vector<BYTE> b(n); const bool ok = ReadFile(f, b.data(), n, &got, nullptr) && got == n; CloseHandle(f);
    const u32* h = (u32*)b.data(); if (!ok || h[0] != 0x554b494d || h[1] > 16 || 8 + h[1] * sizeof(Cell) > n) return;
    const Cell* c = (Cell*)(h + 2); for (u32 i = 0; i < h[1]; i++) if (c[i].size < 128 || c[i].at > n || c[i].size > n - c[i].at || memcmp(&b[c[i].at], "DDS ", 4)) return;
    cells = std::move(b);
}
static void __stdcall addPictures(void* sheet, Pictures* p) {
    auto real = (void(__stdcall*)(void*, Pictures*))0x4a0f70; if (!on) return real(sheet, p);
    readCells(); struct Hit { const Element* from; const Cell* cell; u32 name; }; std::vector<Hit> hits;
    if (!cells.empty()) for (u32 i = 0; i < p->count; i++) for (auto& k : kPictures) if (p->element[i].name == k.like) {
        const u32* h = (u32*)cells.data(); const Cell* c = (Cell*)(h + 2);
        for (u32 j = 0; j < h[1]; j++) if (c[j].like == k.like) hits.push_back({&p->element[i], &c[j], k.name ? k.name : hash("charmybee_ImageList")}); }
    Added** room = nullptr; for (auto& a : added) { if (a && a->was == p) return real(sheet, a->now); if (!a && !room) room = &a; }
    if (hits.empty() || !room) return real(sheet, p);
    Added* a = new Added; a->was = p; const u32 n = p->count + hits.size(), m = p->textures + hits.size(); size_t size = 12 + n * sizeof(Element) + m * sizeof(Texture), at = size; for (auto& h : hits) size += h.cell->size;
    a->data.resize(size); a->now = (Pictures*)a->data.data(); Texture* t = (Texture*)(a->data.data() + 12 + n * sizeof(Element));
    a->now->count = n; a->now->textures = m; a->now->texture = t; memcpy(a->now->element, p->element, p->count * sizeof(Element)); memcpy(t, p->texture, p->textures * sizeof(Texture));
    for (size_t i = 0; i < hits.size(); i++) {
        const Cell& c = *hits[i].cell; BYTE* dds = a->data.data() + at; memcpy(dds, &cells[c.at], c.size); at += c.size; t[p->textures + i] = {dds, c.size};
        Element& e = a->now->element[p->count + i]; e = *hits[i].from; e.name = hits[i].name; e.texture = p->textures + i;
        const float high = ((u32*)dds)[3], wide = ((u32*)dds)[4];
        for (int k = 0; k < 2; k++) { float lo = e.uv[k]; for (int q = 0; q < 4; q++) if (e.uv[q * 2 + k] < lo) lo = e.uv[q * 2 + k];
            for (int q = 0; q < 4; q++) { float& v = e.uv[q * 2 + k]; v = k ? (v == lo ? c.y : c.y + c.h) / high : (v == lo ? c.x : c.x + c.w) / wide; } }
    }
    *room = a; say("Miku: %u pictures added to a sheet of %lu", (unsigned)hits.size(), p->count); real(sheet, a->now);
}
static void __stdcall dropPictures(void* sheet, Pictures* p) {
    auto real = (void(__stdcall*)(void*, Pictures*))0x4a13b0;
    for (auto& a : added) if (a && a->was == p) { real(sheet, a->now); delete a; a = nullptr; return; }
    real(sheet, p);
}

static bool calls(u32 at, u32 to) { return *(BYTE*)at == 0xe8 && *(u32*)(at + 1) == to - (at + 5); }
static void call(u32 at, void* to) { const u32 d = (u32)to - (at + 5); put(at + 1, &d, 4); }
static void jump(u32 at, void* to) { BYTE j[5] = {0xe9}; *(u32*)(j + 1) = (u32)to - (at + 5); put(at, j, 5); }

static void install(void (*log)(const char*, ...), void (*poke)(u32, const void*, size_t)) {
    say = log; put = poke;
    static const struct { u32 at, to; void* mine; } sites[] = {{0x6decf5, 0x6d4ae0, (void*)racers}, {0x42a09b, 0x42a330, (void*)parse}, {0x6df005, 0x42a330, (void*)parse}, {0x6df185, 0x42a330, (void*)parse},
        {0x81047a, 0x6dabf0, (void*)music}, {0x6bba35, 0x6038c0, (void*)chantLength}, {0x775c66, 0x774200, (void*)byRacer}, {0x775edc, 0x774200, (void*)byRacer}, {0x7765d8, 0x774200, (void*)byRacer},
        {0x7765f3, 0x774200, (void*)byRacer}, {0x7a6a45, 0x774200, (void*)byRacer}, {0x7a6c61, 0x774200, (void*)byRacer}, {0x7a6dfc, 0x774200, (void*)byRacer},
        {0x4a0c89, 0x4a0f70, (void*)addPictures}, {0x4a0ca9, 0x4a13b0, (void*)dropPictures}};
    static const struct { u32 at, end; void* mine; } whole[] = {{0x6dabf0, 0xbd0664, (void*)engine}, {0x6dad40, 0xbd0684, (void*)allStar}, {0x6dac90, 0xbd06b4, (void*)voice}, {0x6dad90, 0xbd06d4, (void*)line}};
    static const BYTE crushedWas[12] = {0x8b, 0x4e, 0x20, 0x8b, 0x09, 0x33, 0xc0, 0xeb, 0x03, 0x8d, 0x49, 0x00}; const u32 openSlots = 0x9d2084;    // by number, by name
    bool ok = !memcmp((void*)0x7a0354, crushedWas, 12) && ((u32*)openSlots)[0] == 0x57f790 && ((u32*)openSlots)[1] == 0x57f930 && *(BYTE*)0x5a0430 == 0x6a;
    for (auto& s : sites) ok = ok && calls(s.at, s.to);
    for (auto& w : whole) ok = ok && *(BYTE*)w.at == 0x8b && *(u32*)(w.at + 2) == w.end;
    if (!ok) { say("Miku: unexpected code, nothing patched"); return; }
    me = hash("charmybee"); her = hash("danicapatrick");
    for (int i = 0; i < kLineCount; i++) { const std::string l = kLines[i]; ask[i] = hash(("charmybee_" + l).c_str()); hers[i] = hash(((l == "ChaoScored" ? "danica_" : "danicapatrick_") + l).c_str()); }
    for (auto& s : sites) call(s.at, s.mine);
    for (auto& w : whole) jump(w.at, w.mine);
    BYTE c[12] = {0x8b, 0x4e, 0x20, 0x51, 0xe8, 0, 0, 0, 0, 0x59, 0xeb, 0x2e}; *(u32*)(c + 5) = (u32)mikuCrushed - 0x7a035d; put(0x7a0354, c, 12);  // on to 0x7a038e
    openReal = (decltype(openReal))0x57f790; openNamedReal = (decltype(openNamedReal))0x57f930;
    const u32 o[2] = {(u32)openSound, (u32)openNamed}; put(openSlots, o, 8);
    say("Miku: ready");
}
}  // namespace miku
