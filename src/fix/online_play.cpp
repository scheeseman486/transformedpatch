// Online play among players of Transformed Patch only, away from VAC.
//
// Both plugins block online play as the game starts (block_online.h). If the player asked for it, allow() then replaces
// the block with this:
// - The host's Steam server asks for sign-in checks without VAC, and gives up if it's VAC secured all the same. The
//   game's own code does the opposite.
// - Lobbies carry our tag instead of "live", in a field the game already has and searches by, so the patch's players
//   and everyone else never find each other. The tag also stands for the added racers and tracks, so only copies of the
//   game with the same ones meet.
// - Nobody joins a lobby without our tag, or signs in to a server that says it's VAC secured.
// - Players mark themselves in the lobby, and a host ignores whoever has no mark. This stops an unpatched friend who
//   accepts an invite: their game doesn't look at the tag.
#include "online_play.h"

#include <windows.h>
#include <stdio.h>
#include <string.h>
#include "block_online.h"
#include "content_id.h"

namespace online {
namespace {

constexpr char kMark[] = "tp";

char g_tag[16]; // content_id::code; the game has room for 15 characters
bool g_allowed;
wchar_t g_dir[MAX_PATH];
content_id::Result* g_content; // the background thread's until g_ready is set
HANDLE g_ready;
DWORD* g_lobby;    // the game's lobby object: +0 state (3 = in it), +8 its Steam ID. Only valid during a session
DWORD g_marked[2]; // the lobby we've marked ourselves in

char* const kLobbyTag = reinterpret_cast<char*>(0xe99908); // empty = "live"

// ISteamMatchmaking, version 009, through the game's own import.
void* matchmaking() { return (*reinterpret_cast<void*(__cdecl**)()>(0x9bb44c))(); }
template <class F> F method(void* o, int i) { return reinterpret_cast<F>((*reinterpret_cast<void***>(o))[i]); }

bool isTag(const char* s) { return s && !strcmp(s, g_tag); }

extern "C" void __cdecl onlineCreating(DWORD* lobby) {
    g_lobby = lobby;
    g_marked[0] = g_marked[1] = 0;
    strcpy(kLobbyTag, g_tag);
}

extern "C" bool __cdecl onlineMayJoin(DWORD* lobby, DWORD lo, DWORD hi) {
    void* m = matchmaking();
    if (!m || !isTag(method<const char*(__thiscall*)(void*, DWORD, DWORD, const char*)>(m, 19)(m, lo, hi, "internal")))
        return false;
    g_lobby = lobby;
    g_marked[0] = g_marked[1] = 0;
    return true;
}

// The joining game asks again every 0.1 s for 20 s, so a mark that is still on its way only costs a moment.
extern "C" bool __cdecl onlineMayEnter(const DWORD* from) {
    void* m = matchmaking();
    if (!m || !g_lobby || g_lobby[0] != 3) return false;
    auto get = method<const char*(__thiscall*)(void*, DWORD, DWORD, DWORD, DWORD, const char*)>(m, 24);
    return isTag(get(m, g_lobby[2], g_lobby[3], from[2], from[3], kMark));
}

extern "C" void onlineCreateHook();
extern "C" void onlineJoinHook();
extern "C" void onlineEnterHook();
extern "C" void onlineDetailsHook();
asm(R"(
.globl _onlineCreateHook
_onlineCreateHook:
    pushal
    pushl 36(%esp)
    call _onlineCreating
    addl $4, %esp
    popal
    pushl %ebp
    movl %esp, %ebp
    andl $-8, %esp
    pushl $0x46fd36
    ret

.globl _onlineJoinHook
_onlineJoinHook:
    pushal
    pushl 40(%esp)
    pushl 40(%esp)
    pushl %edi
    call _onlineMayJoin
    addl $12, %esp
    testb %al, %al
    popal
    jz 1f
    pushl %ebp
    movl %esp, %ebp
    pushl $0x46fde6
    cmpl $3, (%edi)
    ret
1:  movl $4, (%edi)
    ret $8

.globl _onlineEnterHook
_onlineEnterHook:
    pushal
    pushl 40(%esp)
    call _onlineMayEnter
    addl $4, %esp
    testb %al, %al
    popal
    jz 1f
    pushl %ebp
    movl %esp, %ebp
    pushl %ecx
    pushl %ebx
    pushl $0x47fbd5
    ret
1:  xorb %al, %al
    ret $8

.globl _onlineDetailsHook
_onlineDetailsHook:
    cmpb $0, -0x74(%ebp)
    jne 1f
    movl -0x84(%ebp), %ecx
    pushl $0x480b6c
    ret
1:  pushl $0x480c4f
    ret
)");

struct Patch {
    DWORD at;
    unsigned n;
    BYTE was[6];
    BYTE now[6];
    void (*to)(); // a jump there instead of `now`
};

const Patch kPatches[] = {
    {0x481015, 2, {0x6a, 0x03}, {0x6a, 0x02}, nullptr},  // SteamGameServer_Init: sign-in checks and VAC -> sign-in checks
    {0x481350, 2, {0x74, 0x2c}, {0x75, 0x2c}, nullptr},  // Steam's answer: fail if not VAC secured -> fail if it is
    {0x480b66, 6, {0x8b, 0x8d, 0x7c, 0xff, 0xff, 0xff}, {}, onlineDetailsHook},  // the server introduces itself
    {0x47fbd0, 5, {0x55, 0x8b, 0xec, 0x51, 0x53}, {}, onlineEnterHook},          // the host gets a request to join
};

void write(DWORD at, const BYTE* b, unsigned n) {
    void* p = reinterpret_cast<void*>(at);
    DWORD old;
    VirtualProtect(p, n, PAGE_EXECUTE_READWRITE, &old);
    memcpy(p, b, n);
    VirtualProtect(p, n, old, &old);
    FlushInstructionCache(GetCurrentProcess(), p, n);
}

void jump(BYTE (&b)[16], DWORD at, void (*to)()) {
    b[0] = 0xe9;
    DWORD rel = reinterpret_cast<DWORD>(to) - (at + 5);
    memcpy(b + 1, &rel, 4);
}

DWORD WINAPI readContent(void*) {
    *g_content = content_id::compute(g_dir, user_folder::find(g_dir));
    SetEvent(g_ready);
    return 0;
}

void lift(Log log) {
    // Everything must be as expected before anything changes: the block in place, the rest still the game's own.
    bool known = matchmaking() != nullptr;
    for (const Site& s : kSites) known = known && !memcmp(reinterpret_cast<void*>(s.at), s.now, s.n);
    for (const Patch& p : kPatches) known = known && !memcmp(reinterpret_cast<void*>(p.at), p.was, p.n);
    if (!known) {
        log("online play: off (Steam isn't ready, or unexpected code)");
        return;
    }
    snprintf(g_tag, sizeof g_tag, "%s", content_id::code(*g_content).c_str());
    strcpy(kLobbyTag, g_tag);
    for (const Patch& p : kPatches) {
        BYTE b[16];
        memset(b, 0x90, sizeof b);
        if (p.to) jump(b, p.at, p.to);
        else memcpy(b, p.now, p.n);
        write(p.at, b, p.n);
    }
    // Last, the block itself: the game's own code again, except for the jumps to our checks.
    void (*const hooks[])() = {onlineCreateHook, onlineJoinHook};
    for (int i = 0; i < 2; i++) {
        BYTE b[16];
        memcpy(b, kSites[i].was, sizeof b);
        jump(b, kSites[i].at, hooks[i]);
        write(kSites[i].at, b, kSites[i].n);
    }
    g_allowed = true;
    log("online play: patched players only, tag %s", g_tag);
}

}  // namespace

void allow(Log log, const wchar_t* gameDir) {
    wcsncpy(g_dir, gameDir, MAX_PATH - 1);
    g_content = new content_id::Result;
    g_ready = CreateEventW(nullptr, TRUE, FALSE, nullptr);
    HANDLE t = g_ready ? CreateThread(nullptr, 0, readContent, nullptr, 0, nullptr) : nullptr;
    if (t) {
        SetThreadPriority(t, THREAD_PRIORITY_BELOW_NORMAL);
        CloseHandle(t);
    } else {
        log("online play: off (couldn't check the game's content)");
        if (g_ready) CloseHandle(g_ready);
        g_ready = nullptr;
    }
}

bool update(Log log) {
    if (g_ready && WaitForSingleObject(g_ready, 0) == WAIT_OBJECT_0) {
        CloseHandle(g_ready);
        g_ready = nullptr;
        log("content: %s", g_content->parts.c_str());
        if (g_content->ok) lift(log);
        else log("online play: off (some of the game's files couldn't be read)");
    }
    if (!g_allowed) return false;
    if (!reinterpret_cast<bool(__cdecl*)()>(0x6ff5e0)()) { // the game's own "is there a session"
        g_lobby = nullptr;
        return false;
    }
    if (g_lobby && g_lobby[0] == 3 && (g_lobby[2] != g_marked[0] || g_lobby[3] != g_marked[1])) {
        if (void* m = matchmaking()) {
            g_marked[0] = g_lobby[2], g_marked[1] = g_lobby[3];
            auto set = method<void(__thiscall*)(void*, DWORD, DWORD, const char*, const char*)>(m, 25);
            set(m, g_marked[0], g_marked[1], kMark, g_tag);
            log("online play: in a lobby");
        }
    }
    return true;
}

}  // namespace online
