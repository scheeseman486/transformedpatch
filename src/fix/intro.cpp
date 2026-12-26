#include "intro.h"

#include <math.h>

namespace intro {
namespace {

Skip g_skip;
bool g_trace;
void (*g_log)(const char*, ...);

template <class R = int, class... A> R member(DWORD f, void* self, A... a) { return reinterpret_cast<R(__thiscall*)(void*, A...)>(f)(self, a...); }
template <class R = int, class... A> R plain(DWORD f, A... a) { return reinterpret_cast<R(__cdecl*)(A...)>(f)(a...); }
template <class T> T& at(void* p, int offset) { return *reinterpret_cast<T*>(static_cast<BYTE*>(p) + offset); }

BYTE* menus() { return *reinterpret_cast<BYTE**>(0xe9a410); } // the scene manager
constexpr DWORD kButtonsOf = 0x68cf30;                         // a player's menu buttons, pressed in this frame
constexpr DWORD kAccept = 0x20, kStart = 0x200;

// What the game itself takes to skip the opening movie, from any player. A click comes in as Accept.
bool pressed() {
    const DWORD players = plain<DWORD>(0x415340);
    for (DWORD i = 0; i < players; i++)
        if (member<DWORD>(kButtonsOf, menus(), i) & (kAccept | kStart)) return true;
    return plain<DWORD>(0x700640) & 0xff; // an invitation to a lobby waits
}

// A click on the game since the last call. The game's menus have no mouse until everything is loaded.
bool clicked() {
    static bool was = true;
    const bool down = GetAsyncKeyState(GetSystemMetrics(SM_SWAPBUTTON) ? VK_RBUTTON : VK_LBUTTON) < 0;
    const bool click = down && !was;
    was = down;
    DWORD owner = 0;
    return click && GetWindowThreadProcessId(GetForegroundWindow(), &owner) && owner == GetCurrentProcessId();
}

bool moviePlays() { return *reinterpret_cast<BYTE*>(0xbd6b79); }
void endMovie() {
    plain(0x722d50);
    plain(0x722d70);
}
void fadeToBlack(float seconds) { plain(0x49d990, 0, 0, 0, 0xff, seconds, 0); }

void trace(const char* scene, int& was, int now) {
    if (g_trace && was != now) g_log("%s: step %d", scene, now);
    was = now;
}

// ---- The first scene, up to the title screen. Its step is at +10, the time in it at +1c.

enum Step { kLogos, kLicence, kLoading, kLoaded, kMovieStarts, kMovie, kMovieEnds };
constexpr float kLicenceTime = 5; // the game's

void __fastcall startUpdate(BYTE* scene, void*) {
    int& step = at<int>(scene, 0x10);
    float& time = at<float>(scene, 0x1c);
    static int was = -1;
    trace("start", was, step);
    const bool click = step <= kLoading && clicked();
    if (g_skip == Skip::Auto || (g_skip == Skip::Allow && (click || pressed()))) switch (step) {
        case kLogos:
            endMovie();
            step = kLicence;
            break;
        case kLoading: // the game goes on as soon as this time is up and it has loaded, and until then shows that it loads
            if (time < kLicenceTime) time = nextafterf(kLicenceTime, 0);
            break;
        case kMovieStarts: // the screen is still black
            step = kMovieEnds;
            break;
        case kMovie:
            fadeToBlack(0.25f);
            step = kMovieEnds;
            break;
    }
    member(0x756860, scene);
}

// Skipped by itself, no movie is started in the first place, so none is ever seen or heard.
void __cdecl noMovieScreen(int) {}
int __cdecl noMovie(const char*, int) { return 1; }

// ---- The title screen. Its step is at +10, the time in it at +28.

enum TitleStep { kWaits, kFades, kOpeningMovie, kChosen };
bool g_pressForPlayer1; // the title screen's button, once
bool g_hideTitle;       // black until that title screen is gone

void stayBlack() { // the cover's colour now and the one it fades to; black already is left alone, so that the game sees its fades end
    constexpr DWORD kBlack = 0xff000000;
    if (!g_hideTitle || (*reinterpret_cast<DWORD*>(0xec1f58) == kBlack && *reinterpret_cast<DWORD*>(0xec1f60) == kBlack)) return;
    plain(0x49d9f0, kBlack, 0);
    fadeToBlack(0.01f); // a fade that takes no time at all ends in 0 / 0, and in no cover
}
void showAgain() {
    if (g_hideTitle) plain(0x49d990, 0, 0, 0, 0, 0.25f, 0);
    g_hideTitle = false;
}

void __fastcall titleEnters(BYTE* scene, void*) {
    member(0x753a50, scene);
    stayBlack();
}

void __fastcall titleUpdate(BYTE* scene, void*) {
    int& step = at<int>(scene, 0x10);
    static int was = -1;
    trace("title", was, step);
    // Left alone, it plays the opening movie again, and takes no button for 2 s.
    if (float& time = at<float>(scene, 0x28); step == kOpeningMovie && time <= 2 && g_skip != Skip::Off && pressed()) time = nextafterf(2, 3);
    static const DWORD first = GetTickCount();
    const bool pressing = g_pressForPlayer1;
    member(0x7544d0, scene);
    if (pressing && step == kChosen) {
        g_pressForPlayer1 = false;
        menus()[0x1f28] = 1; // the note that the game saves by itself: seen
    } else if (pressing && GetTickCount() - first > 2000) { // not taken: leave it to the player
        g_pressForPlayer1 = false;
        showAgain();
    }
    stayBlack();
}

void __fastcall titleLeaves(BYTE* scene, void*) { // in every frame, while its logo flies off
    member(0x753280, scene);
    stayBlack();
}
void __fastcall titleGone(BYTE* scene, void*) { // opens the main menu
    showAgain();
    member(0x7538a0, scene);
}

DWORD __fastcall titleButtons(BYTE* manager, void*, DWORD player) {
    const DWORD real = member<DWORD>(kButtonsOf, manager, player);
    return g_pressForPlayer1 && player == 0 ? real | kAccept : real;
}
void __cdecl titleSound(int n, int with) {
    if (!g_pressForPlayer1) plain(0x721870, n, with);
}

// ---- The credits, in Options and after the World Tour: any button leaves them, after 2 s.

float g_creditsWait = 2;
void __fastcall creditsUpdate(BYTE* scene, void*) {
    g_creditsWait = moviePlays() ? 0.51f : 2; // the game lifts the black screen at 0.5 s, once the movie plays
    member(0x8bf960, scene);
}

} // namespace

bool install(Skip skip, const Hooks& h, void (*log)(const char*, ...), bool trace) {
    g_skip = skip;
    g_log = log;
    g_trace = trace;
    if (skip == Skip::Off && !trace) return true;
    const auto scene = [&](DWORD table, DWORD own, void* ours, const char* what) { return h.poke(table, &ours, &own, 4, what); };
    if (!scene(0xa1998c, 0x756860, reinterpret_cast<void*>(startUpdate), "start") || !scene(0xa195a4, 0x7544d0, reinterpret_cast<void*>(titleUpdate), "title")) return false;
    if (skip == Skip::Off) return true;
    bool ok = scene(0xa397e4, 0x8bf960, reinterpret_cast<void*>(creditsUpdate), "credits") &&
              h.redirect(0x8bf8f9, 0x05d9, 0xa2da50, &g_creditsWait, "credits click") && h.redirect(0x8bf99d, 0x05d9, 0xa2da50, &g_creditsWait, "credits button");
    if (skip == Skip::Auto) {
        ok &= h.hookCall(0x756766, 0x722da0, reinterpret_cast<void*>(noMovieScreen), "logos") && h.hookCall(0x756771, 0x722cc0, reinterpret_cast<void*>(noMovie), "logos") &&
              h.hookCall(0x756c54, 0x722da0, reinterpret_cast<void*>(noMovieScreen), "opening movie") && h.hookCall(0x756c60, 0x722cc0, reinterpret_cast<void*>(noMovie), "opening movie");
        g_pressForPlayer1 = h.hookCall(0x7548f7, kButtonsOf, reinterpret_cast<void*>(titleButtons), "title button") && h.hookCall(0x754a5d, 0x721870, reinterpret_cast<void*>(titleSound), "title sound");
        g_hideTitle = g_pressForPlayer1 && scene(0xa195a8, 0x753280, reinterpret_cast<void*>(titleLeaves), "title leaves") &&
                      scene(0xa195b0, 0x7538a0, reinterpret_cast<void*>(titleGone), "title gone") && scene(0xa195a0, 0x753a50, reinterpret_cast<void*>(titleEnters), "title enters");
        ok &= g_hideTitle;
    }
    return ok;
}

} // namespace intro
