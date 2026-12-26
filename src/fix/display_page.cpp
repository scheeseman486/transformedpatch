#include "display_page.h"

#include <math.h>
#include <stdio.h>
#include <string.h>
#include <algorithm>
#include <string>

namespace display_page {
namespace {

Host g_host;
constexpr DWORD kHelp2 = 0x740bb5; // where the prompts look their help line up again, as they come in

// ---- The game's functions and objects

template <class R = int, class... A> R member(DWORD f, void* self, A... a) { return reinterpret_cast<R(__thiscall*)(void*, A...)>(f)(self, a...); }
template <class R = int, class... A> R plain(DWORD f, A... a) { return reinterpret_cast<R(__cdecl*)(A...)>(f)(a...); }
template <class T> T& at(void* p, int offset) { return *reinterpret_cast<T*>(static_cast<BYTE*>(p) + offset); }

DWORD hash(const char* s) { return plain<DWORD>(0x493530, s); }
void sound(int n) { plain(0x721870, n, 0); }
void* menus() { return *reinterpret_cast<void**>(0xe9a410); } // the scene manager
void* list() { return at<void*>(menus(), 0x1e84); }           // the one list of rows, which every page fills anew
void* header() { return at<void*>(menus(), 0x1e88); }
void* prompts() { return at<void*>(menus(), 0xf4); }

// What the menus show as text: the game's own kind of string, never freed because we hold it.
struct Text {
    const void* functions = reinterpret_cast<const void*>(0x9f99bc);
    int unused = 0, users = 1, size = sizeof chars;
    char* s = chars;
    char chars[64] = "";
};

void* ui() {
    void* screen = *reinterpret_cast<void**>(0xe9a3fc);
    return reinterpret_cast<void*(__thiscall*)(void*)>((*static_cast<DWORD**>(screen))[0x13c / 4])(screen);
}
void show(DWORD element, Text* t) { member(0x493d40, ui(), element, t); }

// ---- Words

enum Row { kHdr, kPeak, kScene, kInterface, kView, kRows };
enum { kTitle = kRows, kAbout, kNoHdr, kHdrFirst, kHelp, kWords = kHelp + kRows };

// English, French, German, Italian, Spanish, as the game numbers them from 2. Its text is UTF-8.
constexpr const char* kText[5][kWords] = {
    {"HDR", "PEAK BRIGHTNESS", "GAME BRIGHTNESS", "INTERFACE BRIGHTNESS", "BRIGHTNESS VIEW", "DISPLAY OPTIONS", "Adjust HDR",
     "HDR isn't available on this display", "Turn on HDR first", "For HDR displays", "Raise until the inner square disappears",
     "White in the game, in nits", "White in menus and the race display, in nits", "Shows brightness as colours, in nits"},
    {"HDR", "LUMINOSITÉ MAXIMALE", "LUMINOSITÉ DU JEU", "LUMINOSITÉ DE L'INTERFACE", "VUE DE LA LUMINOSITÉ", "OPTIONS D'AFFICHAGE", "Règle le HDR.",
     "Le HDR n'est pas disponible sur cet écran", "Active d'abord le HDR", "Pour les écrans HDR", "Augmente jusqu'à ce que le carré intérieur disparaisse",
     "Le blanc du jeu, en nits", "Le blanc des menus et de l'affichage en course, en nits", "Montre la luminosité en couleurs, en nits"},
    {"HDR", "SPITZENHELLIGKEIT", "SPIELHELLIGKEIT", "INTERFACE-HELLIGKEIT", "HELLIGKEITSANSICHT", "ANZEIGE", "Passe HDR an.",
     "HDR ist auf diesem Bildschirm nicht verfügbar", "Schalte zuerst HDR ein", "Für HDR-Bildschirme", "Erhöhe, bis das innere Quadrat verschwindet",
     "Weiß im Spiel, in Nits", "Weiß in Menüs und Rennanzeige, in Nits", "Zeigt die Helligkeit in Farben, in Nits"},
    {"HDR", "LUMINOSITÀ MASSIMA", "LUMINOSITÀ DEL GIOCO", "LUMINOSITÀ DELL'INTERFACCIA", "VISTA LUMINOSITÀ", "OPZIONI SCHERMO", "Regola l'HDR.",
     "L'HDR non è disponibile su questo schermo", "Attiva prima l'HDR", "Per schermi HDR", "Aumenta finché il quadrato interno scompare",
     "Il bianco del gioco, in nit", "Il bianco dei menu e degli indicatori, in nit", "Mostra la luminosità a colori, in nit"},
    {"HDR", "BRILLO MÁXIMO", "BRILLO DEL JUEGO", "BRILLO DE LA INTERFAZ", "VISTA DE BRILLO", "OPCIONES DE PANTALLA", "Ajusta el HDR.",
     "El HDR no está disponible en esta pantalla", "Activa primero el HDR", "Para pantallas HDR", "Súbelo hasta que desaparezca el cuadrado interior",
     "El blanco del juego, en nits", "El blanco de los menús y el marcador, en nits", "Muestra el brillo en colores, en nits"},
};
// Rows hold 50 bytes, the rest what Text does. Cutting one short could split a letter.
constexpr bool textsFit() {
    for (const auto& language : kText)
        for (int i = 0; i < kWords; i++) {
            if (!language[i]) return false;
            if (std::char_traits<char>::length(language[i]) >= (i <= kTitle ? 50u : sizeof Text::chars)) return false;
        }
    return true;
}
static_assert(textsFit());
const char* word(int i) {
    const int language = at<int>(plain<void*>(0x4173c0), 0x2e8);
    return kText[language >= 2 && language <= 6 ? language - 2 : 0][i];
}

// ---- Settings and rows. Sliders are the game's, 0 to 100, in equal ratios so that every step looks alike.

Settings g_now, g_before;

bool slider(int row) { return row == kPeak || row == kScene || row == kInterface; }
float& level(int row) { return row == kPeak ? g_now.levels.peak : row == kScene ? g_now.levels.scene : g_now.levels.menus; }
struct Range { float least, most, step, usual; }; // usual: the default, which the slider has to stop at
const Range& range(int row) {
    static constexpr Range kPeaks = {hdr::kPeakLeast, hdr::kPeakMost, 10, hdr::kPeakUsual}, kWhites = {hdr::kWhiteLeast, hdr::kWhiteMost, 1, hdr::kWhiteUsual};
    return row == kPeak ? kPeaks : kWhites;
}
int place(const Range& r, float n) { return std::clamp(int(lroundf(logf(n / r.least) / logf(r.most / r.least) * 100)), 0, 100); }
float nits(int row, int position) {
    const Range& r = range(row);
    if (position == place(r, r.usual)) return r.usual;
    return roundf(r.least * powf(r.most / r.least, position / 100.f) / r.step) * r.step;
}
int position(int row) { return place(range(row), level(row)); }
int value(int row) { return row == kHdr ? g_now.hdr : row == kView ? g_now.view : position(row); }
int rows() { return g_host.offered() ? kRows : 1; }

void set(int row, int v) {
    if (slider(row)) level(row) = nits(row, v);
    else (row == kHdr ? g_now.hdr : g_now.view) = v && g_host.offered();
    g_host.apply(g_now);
}
void open() { g_now = g_before = g_host.now(); }
void close(bool keep) {
    if (keep) g_host.keep(g_now, g_before);
    else g_host.apply(g_now = g_before);
}

// ---- The line of help under the rows, in both places

constexpr DWORD kName = 0x7d150000; // + a word's number: names for our texts, which the game's own don't use

// In place of the game's look-up of the line's text.
bool __thiscall helpText(void* ui, DWORD element, DWORD name, DWORD scene) {
    int i = int(name - kName);
    if (i < 0 || i >= kWords) return member<bool>(0x493de0, ui, element, name, scene);
    if (i == int(kHelp) && !g_host.offered()) i = kNoHdr;
    if (slider(i - kHelp) && !g_now.hdr) i = kHdrFirst;
    static Text line;
    strcpy(line.s, word(i));
    show(element, &line);
    return true;
}

// ---- In Options: a page object like cOptionsAudio's (0x8de980), which does the opening, closing and going back

struct Page {
    void** functions;
    void* pointer; // what the mouse talks to
    int state;     // 2 while it is in use
    int built, busy, closing, unused;
    int audio[7];
    bool cancelled;
};
static_assert(sizeof(Page) == 0x3c);

Page* g_page; // while it is open
int g_row;

void explain() { member(0x73e610, prompts(), kName + kHelp + g_row, hash("MENUSCENE")); }

void __thiscall hover(Page* p, int row) {
    if (p->state != 2 || p->busy || row == g_row) return;
    g_row = row;
    explain();
    sound(2);
}

void change(int row, int v) {
    if (v == value(row) || v < 0 || v > (slider(row) ? 100 : 1)) return;
    set(row, v);
    if (slider(row)) {
        member(0x74aa70, list(), row, v);
        plain(0x7218a0, 2, 0);
        sound(2);
    } else {
        member(0x74acc0, list(), row, value(row));
        sound(0x10);
    }
}
// The mouse: a slider dragged, or a side of a switch clicked, which the list flips by itself right after this.
void __thiscall pointed(Page* p, int row, int v) {
    if (p->state == 2 && !p->busy && slider(row)) {
        if (row != g_row) member(0x74a9d0, list(), row); // a tap that never hovered
        return change(row, v);
    }
    if (p->state == 2 && !p->busy && row >= 0 && row < rows() && v != value(row)) {
        set(row, v);
        sound(0x10);
    }
    if (!slider(row) && value(row) != v) member(0x74ac00, list(), row); // not taken, so flip it back
}

// The game tries a row's own area before the switch or slider on it, and a press ends at the first area it hits, so neither can be clicked on
// its own pages. On ours the rows are tried last.
struct Area {
    DWORD element, a[3];
    int kind; // 3 is a button prompt
    DWORD state, id, b[22]; // the row, plus 0x100 to 0x400 for a part of it
};
static_assert(sizeof(Area) == 0x74);
void rowsLast(void* l) {
    DWORD* const count = at<DWORD*>(l, 0x1d0);
    if (!count) return;
    Area* const first = reinterpret_cast<Area*>(count + 1);
    std::stable_partition(first, first + *count, [](const Area& a) { return a.id > 0xff || a.kind == 3; });
}

void __thiscall build(Page* p) {
    if (!p->built) {
        open();
        g_page = p;
        g_row = 0;
        struct Item { int plainText; const char* label; int type, value; } r[kRows];
        for (int i = 0; i < kRows; i++) r[i] = {1, word(i), slider(i) ? 4 : 1, value(i)};
        const DWORD scene = hash("MENUSCENE");
        plain(0x74ba60, list(), 0, 0, 0, 0, scene, rows(), g_row, r[0], r[1], r[2], r[3], r[4]);
        rowsLast(list());
        at<void*>(list(), 0x1bc) = p;
        at<void*>(list(), 0x1c0) = &p->pointer;
        member(0x74cad0, list(), 1, 1);
        at<BYTE>(list(), 0x1d8) = 0;

        const DWORD some = hash("OPTIONS");
        member(0x740e90, header(), scene, some, some, 1, 0);
        static Text title, about;
        strcpy(title.s, word(kTitle));
        strcpy(about.s, word(kAbout));
        show(*reinterpret_cast<DWORD*>(0xbdf7fc), &title);
        show(*reinterpret_cast<DWORD*>(0xbdf800), &about);
        member(0x741580, header());

        plain(0x740590, prompts(), scene, kName + kHelp + g_row, 1, 2, 0, "{A}", hash("CONFIRM"), "{B}", hash("CANCEL"), 0);
        member(0x740950, prompts(), 0, 1, 1, 1, 0, 0);
        sound(0x16);
        p->built = 1;
    }
    if (!member<bool>(0x73e6e0, prompts()) || !member<bool>(0x741280, header()) || !member<bool>(0x74a3f0, list())) return; // still moving in
    at<BYTE>(list(), 0x1d8) = 1;
    member(0x74a490, list(), g_row, 1, 1, 1, 0, 0);
    member(0x7218d0, p); // on to the next state
}

void __thiscall update(Page* p) {
    if (*reinterpret_cast<BYTE*>(0xbe0458)) return;
    member(0x74b5a0, list());
    if (p->state != 2) return;
    const DWORD keys = member<DWORD>(0x68cf30, menus(), *reinterpret_cast<DWORD*>(0xbc7b68));
    if (keys & 0x60) {
        close(keys & 0x20);
        g_page = nullptr;
        p->cancelled = true; // so that the audio page's own closing has nothing to save
        sound(keys & 0x20 ? 4 : 9);
        member(0x7218d0, p);
    } else if (keys & 6) {
        const int to = g_row + (keys & 4 ? 1 : -1);
        if (to < 0 || to >= rows()) return;
        g_row = to;
        explain();
        sound(2);
        member(0x74a490, list(), g_row, 0, keys & 4 ? 1 : 0, 0, 0, 0);
    } else if (keys & 0x18) {
        if (slider(g_row)) change(g_row, value(g_row) + (keys & 0x10 ? 1 : -1));
        else change(g_row, keys & 8 ? 1 : 0); // on is the left one
    }
}

void* g_functions[16]; // the audio page's, with ours in place of some

// The options list has room for ten rows; ours goes in after Audio Options.
constexpr int kAt = 2;
struct Item { int plainText; const char* label; int type, value; };
void __cdecl optionsList(void* l, int a, int b, int c, int d, DWORD scene, int count, int selected, Item r0, Item r1, Item r2, Item r3) {
    plain(0x74ba60, l, a, b, c, d, scene, count + 1, selected, r0, r1, Item{1, word(kTitle), 0, 0}, r2, r3);
}
void(__thiscall* g_optionsNext)(BYTE*);
void __thiscall optionsNext(BYTE* options) {
    int& row = *reinterpret_cast<int*>(0xc567e0);
    if (options[0x1c] || row < kAt) return g_optionsNext(options); // going back, or a page before ours
    if (row > kAt) {
        row--;
        g_optionsNext(options);
        row++;
        return;
    }
    void**& heap = *reinterpret_cast<void***>(0xbc58c0);
    if (!heap) heap = plain<void**>(0x602d50);
    auto p = reinterpret_cast<Page*(__cdecl*)(size_t, size_t, int, int)>(heap[0])(sizeof(Page), 4, 0, 0);
    if (!p) return;
    member(0x8de980, p);
    p->functions = g_functions;
    member(0x695690, menus(), "cOptionsDisplay", p, 3);
}

// ---- In the pause menu: a page of the kind its Audio Options is (0x7295d0), reached from the same list

alignas(16) BYTE g_pause[0x400];
void* g_pauseMenus;
bool g_pauseOpen;

bool pauseUp() { return g_pauseOpen && g_pauseMenus && at<void*>(g_pauseMenus, 0x1c58) == g_pause; }

// What darkens the race behind the pause menu: the blue tint, the shade behind the rows, and the soft edge of the controller panel,
// which waits one screen to the right. Off on our page, so that the race looks as it will.
constexpr const char* kShades[] = {"GRADS\\MAINGROUP", "VERTICAL_MENU\\PAUSE_MENU_BACKER", "CONTROLLER_OPTIONS\\MAINGROUP"};
bool g_hidden[std::size(kShades)];
bool g_shaded = true;
void shade(bool on) {
    if (g_shaded == on) return;
    g_shaded = on;
    for (size_t i = 0; i < std::size(kShades); i++) { // only the layer itself (0), so that its parts keep their own state
        const DWORD layer = hash(kShades[i]);
        if (!on) g_hidden[i] = member<BYTE>(0x493c00, ui(), layer) != 0;
        if (g_hidden[i]) member(on ? 0x493b10 : 0x493b60, ui(), layer, 0);
    }
}

void __thiscall pauseOpened(void*, BYTE* page, int filled) {
    if (!filled) {
        open();
        g_pauseOpen = true;
        for (int i = rows(); i < kRows; i++) member(0x723ca0, page, kName + i); // hide it
        return;
    }
    for (int i = 0; i < rows(); i++) member(0x723700, page, kName + i, value(i));
    shade(false);
}
void __thiscall pauseClosed(void*, BYTE*, int cancelled) {
    if (g_pauseOpen) {
        close(!cancelled);
        shade(true);
    }
    g_pauseOpen = false;
}
template <int R> void __thiscall pauseChanged(void*, const int* v) {
    if (g_pauseOpen) set(R, *v);
}

// A slider dragged or a side of a switch clicked. The game hands on the value of the row in use, whichever was clicked, so a tap that never
// hovered has to move there first.
void __thiscall pausePointed(void* page, int row, int v) {
    if (at<int>(list(), 8) != row) member(0x74a9d0, list(), row);
    member(0x7286d0, page, row, v);
}

void addToPause(void* m) {
    memset(g_pause, 0, sizeof g_pause);
    member(0x723570, g_pause);
    static void* functions[9];
    memcpy(functions, at<void*>(g_pause, 0), sizeof functions);
    functions[7] = reinterpret_cast<void*>(pausePointed);
    at<void*>(g_pause, 0) = functions;
    void* const changed[kRows] = {reinterpret_cast<void*>(pauseChanged<0>), reinterpret_cast<void*>(pauseChanged<1>), reinterpret_cast<void*>(pauseChanged<2>),
                                  reinterpret_cast<void*>(pauseChanged<3>), reinterpret_cast<void*>(pauseChanged<4>)};
    for (int i = 0; i < kRows; i++) member(0x7238b0, g_pause, changed[i], 0, 0, 0, kName + i, slider(i) ? 100 : 1, slider(i) ? 4 : 1, kName + kHelp + i);
    at<void*>(g_pause, 0x2e8) = reinterpret_cast<void*>(pauseOpened);
    at<void*>(g_pause, 0x2f8) = reinterpret_cast<void*>(pauseClosed);
    at<int>(g_pause, 0x2ec) = at<int>(g_pause, 0x2f0) = at<int>(g_pause, 0x2f4) = 0;
    at<int>(g_pause, 0x2fc) = at<int>(g_pause, 0x300) = at<int>(g_pause, 0x304) = 0;
    at<int>(g_pause, 0x2cc) = 1; // confirm and cancel, like the audio page
    member(0x7237d0, static_cast<BYTE*>(m) + 0x998, kName + kTitle, g_pause, kName + kAbout);
    g_pauseMenus = m;
    g_pauseOpen = false;
}
void* __thiscall pauseMade(void* m) {
    void* const r = member<void*>(0x7295d0, m);
    addToPause(m);
    return r;
}

// Its rows only take the names of texts, so ours are written over them.
void __thiscall pauseRow(void* l, int row, DWORD name, int type, int v) {
    member(0x74c2e0, l, row, name, type, v);
    if (name < kName || name > kName + kTitle) {
        if (!g_shaded) shade(true); // another page, whichever way ours was left
        return;
    }
    rowsLast(l);
    Text* t = at<Text*>(l, 0xbc + row * 4);
    char element[100];
    snprintf(t->s, 50, "%s", word(name - kName));
    snprintf(element, sizeof element, "%s\\TEXT_%d", static_cast<char*>(l) + 0xc, row + 1);
    show(hash(element), t);
}

// ---- Numbers on sliders: nits on ours

void __cdecl sliderText(char* s, int v) {
    int row = -1;
    if (g_page || pauseUp())
        for (int i = 0; i < 10; i++)
            if (at<Text*>(list(), 0x94 + i * 4)->s == s) row = i;
    if (row >= 0 && !g_page) row += rows() - 9; // the pause menu's rows end at the ninth
    if (row < 0 || row >= rows() || !slider(row)) snprintf(s, 10, "%d", v);
    else snprintf(s, 10, "%.0f", v == position(row) ? level(row) : nits(row, v));
}

} // namespace

Place choosingPeak() {
    if (!g_now.hdr) return Place::No;
    if (g_page) return g_row == kPeak ? Place::Below : Place::No;
    return pauseUp() && at<int>(g_pause, 0x2bc) == kPeak ? Place::Above : Place::No;
}

bool install(const Host& host, Poke poke) {
    g_host = host;
    const auto call = [](DWORD from, const void* to, BYTE* out) {
        const DWORD rel = reinterpret_cast<DWORD>(to) - (from + 5);
        out[0] = 0xe8;
        memcpy(out + 1, &rel, 4);
    };
    // push "%d" / push 10 / push text / call sprintf_s  ->  push text / call sliderText / push eax twice, so the stack stays as it was
    BYTE one[10] = {0x51, 0, 0, 0, 0, 0, 0x50, 0x50, 0x90, 0x90}, two[14] = {0x52, 0, 0, 0, 0, 0, 0x50, 0x50, 0x90, 0x90, 0x90, 0x90, 0x90, 0x90};
    const BYTE oneWas[] = {0x68, 0x04, 0x8c, 0xaa, 0, 0x6a, 0x0a, 0x51, 0xff, 0xd5};
    const BYTE twoWas[] = {0x68, 0x04, 0x8c, 0xaa, 0, 0x6a, 0x0a, 0x52, 0xff, 0x15, 0xc8, 0xb2, 0x9b, 0};
    call(0x74a767, reinterpret_cast<void*>(sliderText), one + 1);
    call(0x74ab2d, reinterpret_cast<void*>(sliderText), two + 1);
    BYTE help1[5], help1Was[5], help2[5], help2Was[5], listCall[5], listWas[5], rowCall[5], rowWas[5], madeCall[5], madeWas[5];
    call(0x73e682, reinterpret_cast<void*>(helpText), help1);
    call(0x73e682, reinterpret_cast<void*>(0x493de0), help1Was);
    call(kHelp2, reinterpret_cast<void*>(helpText), help2);
    call(kHelp2, reinterpret_cast<void*>(0x493de0), help2Was);
    call(0x8c62ce, reinterpret_cast<void*>(optionsList), listCall);
    call(0x8c62ce, reinterpret_cast<void*>(0x74ba60), listWas);
    call(0x72665f, reinterpret_cast<void*>(pauseRow), rowCall);
    call(0x72665f, reinterpret_cast<void*>(0x74c2e0), rowWas);
    call(0x6766b1, reinterpret_cast<void*>(pauseMade), madeCall);
    call(0x6766b1, reinterpret_cast<void*>(0x7295d0), madeWas);
    g_optionsNext = reinterpret_cast<decltype(g_optionsNext)>(0x8c6770);
    const auto next = optionsNext;
    const BYTE three = 3, four = 4; // the last row of the options list
    const struct { DWORD at; const void *now, *was; size_t n; } changes[] = {
        {0x74a766, one, oneWas, 10}, {0x74ab2c, two, twoWas, 14}, {0x72665f, rowCall, rowWas, 5}, {0x6766b1, madeCall, madeWas, 5}, {0x73e682, help1, help1Was, 5}, {kHelp2, help2, help2Was, 5},
        {0x8c62ce, listCall, listWas, 5}, {0x8c6540, &four, &three, 1}, {0x8c64ef, &four, &three, 1}, {0xa39dac + 13 * 4, &next, &g_optionsNext, 4},
    };
    for (const auto& c : changes) // all or nothing
        if (memcmp(reinterpret_cast<void*>(c.at), c.was, c.n)) return false;
    memcpy(g_functions, reinterpret_cast<void*>(0xa3ba1c), sizeof g_functions);
    g_functions[6] = reinterpret_cast<void*>(hover);
    g_functions[7] = reinterpret_cast<void*>(pointed);
    g_functions[9] = reinterpret_cast<void*>(build);
    g_functions[10] = reinterpret_cast<void*>(update);
    for (const auto& c : changes) poke(c.at, c.now, c.was, c.n, "display options");
    if (void* race = *reinterpret_cast<void**>(0xe9a408)) addToPause(static_cast<BYTE*>(race) + 0xe0); // it was made before we came
    return true;
}

} // namespace display_page
