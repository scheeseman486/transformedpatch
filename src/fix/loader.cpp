// The patch's loader. It loads every *.asi in TransformedPatch\ and beside the game, and is used one of two ways:
// - As TransformedPatch\TransformedPatch.dll (the launcher's way): the launcher starts the game suspended and adds
//   this file to the game's import list, in memory. Loaded that way, it first puts the exe's import directory back
//   as it is on disk, and on Windows points the game's Direct3D 9 imports at the bundled DXVK. A game started
//   without the launcher's step loads nothing of ours.
// - As d3d9.dll beside the game (older installs, and the tests): it chains to DXVK or the system Direct3D 9. Proton already
//   prefers a d3d9.dll in the game folder, so no launch options are needed there.
#include "user_folder.h"

#include <windows.h>
#include <string.h>
#include <wchar.h>

namespace {

HMODULE g_real;
INIT_ONCE g_once = INIT_ONCE_STATIC_INIT;

bool isWine() { return GetProcAddress(GetModuleHandleW(L"ntdll.dll"), "wine_get_version") != nullptr; }

void gameFolder(wchar_t* out) {
    GetModuleFileNameW(nullptr, out, MAX_PATH);
    if (wchar_t* s = wcsrchr(out, L'\\')) s[1] = 0;
}

// The folder with the player's files, if the launcher named one (user_folder.h).
bool userFolder(wchar_t (&out)[MAX_PATH * 2]) {
    const DWORD n = GetEnvironmentVariableW(user_folder::kVariable, out, MAX_PATH);
    return n && n < MAX_PATH;
}

bool patchOn() {
    wchar_t path[MAX_PATH * 2];
    if (!userFolder(path)) gameFolder(path);
    wcscat(path, user_folder::kIni);
    return GetPrivateProfileIntW(L"Patch", L"Enabled", 1, path) != 0;
}

// Whether the player's own dxvk.conf (or the file they named instead) says something about `key`.
bool confHas(const char* key) {
    wchar_t path[MAX_PATH * 2];
    if (!GetEnvironmentVariableW(L"DXVK_CONFIG_FILE", path, MAX_PATH)) {
        gameFolder(path);
        wcscat(path, L"dxvk.conf");
    }
    HANDLE f = CreateFileW(path, GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, 0, nullptr);
    if (f == INVALID_HANDLE_VALUE) return false;
    static char text[65536];
    DWORD got = 0;
    if (!ReadFile(f, text, sizeof text - 1, &got, nullptr)) got = 0;
    CloseHandle(f);
    text[got] = 0;
    return strstr(text, key) != nullptr;
}

// DXVK writes its log beside the game unless told otherwise. The previous run's is kept.
void logToUserFolder() {
    wchar_t dir[MAX_PATH * 2], was[MAX_PATH * 3], prev[MAX_PATH * 3];
    if (GetEnvironmentVariableW(L"DXVK_LOG_PATH", dir, 1) || !userFolder(dir)) return;
    wcscat(dir, L"logs");
    wcscat(wcscpy(was, dir), L"\\ASN_App_PcDx9_Final_d3d9.log");
    wcscat(wcscpy(prev, dir), L"\\ASN_App_PcDx9_Final_d3d9.prev.log");
    MoveFileExW(was, prev, MOVEFILE_REPLACE_EXISTING);
    SetEnvironmentVariableW(L"DXVK_LOG_PATH", dir);
}

// The bundled DXVK. From 2.5.2 on DXVK blocks exclusive fullscreen on Windows unless told otherwise, and there HDR10 needs it
// (a white screen without). So allow it, as 2.5.1 did. What the player set in dxvk.conf or DXVK_CONFIG wins.
HMODULE loadBundled() {
    if (!confHas("dxvk.allowFse")) {
        static wchar_t all[32768];
        wcscpy(all, L"dxvk.allowFse = True;"); // first: of two values for one setting DXVK takes the later
        const DWORD n = DWORD(wcslen(all)), room = DWORD(sizeof all / sizeof *all) - n;
        const DWORD theirs = GetEnvironmentVariableW(L"DXVK_CONFIG", all + n, room);
        if (theirs < room) SetEnvironmentVariableW(L"DXVK_CONFIG", all);
    }
    logToUserFolder();
    wchar_t path[MAX_PATH * 2];
    gameFolder(path);
    wcscat(path, L"dxvk\\d3d9.dll");
    return LoadLibraryW(path);
}

BOOL CALLBACK loadReal(PINIT_ONCE, PVOID, PVOID*) {
    wchar_t path[MAX_PATH * 2];
    // Proton brings its own DXVK. On Windows use the bundled one, unless the patch is switched off.
    if (!isWine() && patchOn()) g_real = loadBundled();
    if (!g_real) {
        GetSystemDirectoryW(path, MAX_PATH);
        wcscat(path, L"\\d3d9.dll");
        g_real = LoadLibraryW(path);
    }
    return TRUE;
}

FARPROC real(const char* name) {
    InitOnceExecuteOnce(&g_once, loadReal, nullptr, nullptr);
    return g_real ? GetProcAddress(g_real, name) : nullptr;
}

IMAGE_NT_HEADERS32* headersOf(BYTE* image) {
    return reinterpret_cast<IMAGE_NT_HEADERS32*>(image + reinterpret_cast<IMAGE_DOS_HEADER*>(image)->e_lfanew);
}

// The launcher pointed the exe's import directory at a copy with this DLL added. Put the file's own entries back,
// so the headers in memory match the file again before any of the game's code runs.
void restoreImportDirectory() {
    wchar_t path[MAX_PATH * 2];
    GetModuleFileNameW(nullptr, path, MAX_PATH);
    HANDLE f = CreateFileW(path, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_DELETE, nullptr, OPEN_EXISTING, 0, nullptr);
    if (f == INVALID_HANDLE_VALUE) return;
    static BYTE disk[4096];
    DWORD got = 0;
    const BOOL read = ReadFile(f, disk, sizeof disk, &got, nullptr);
    CloseHandle(f);
    const LONG at = reinterpret_cast<IMAGE_DOS_HEADER*>(disk)->e_lfanew;
    if (!read || got != sizeof disk || at < 0 || at > LONG(sizeof disk - sizeof(IMAGE_NT_HEADERS32))) return;
    IMAGE_DATA_DIRECTORY* from = headersOf(disk)->OptionalHeader.DataDirectory;
    IMAGE_DATA_DIRECTORY* to = headersOf(reinterpret_cast<BYTE*>(GetModuleHandleW(nullptr)))->OptionalHeader.DataDirectory;
    DWORD old;
    if (!VirtualProtect(to, sizeof(IMAGE_DATA_DIRECTORY) * IMAGE_NUMBEROF_DIRECTORY_ENTRIES, PAGE_READWRITE, &old)) return;
    to[IMAGE_DIRECTORY_ENTRY_IMPORT] = from[IMAGE_DIRECTORY_ENTRY_IMPORT];
    to[IMAGE_DIRECTORY_ENTRY_BOUND_IMPORT] = from[IMAGE_DIRECTORY_ENTRY_BOUND_IMPORT];
    VirtualProtect(to, sizeof(IMAGE_DATA_DIRECTORY) * IMAGE_NUMBEROF_DIRECTORY_ENTRIES, old, &old);
}

// On Windows, the game's Direct3D 9 imports go to the bundled DXVK, unless the patch is switched off. Under Proton
// the system's d3d9.dll already is DXVK. Runs before the patch, which hooks Direct3DCreate9 through the same slots.
void useBundledDxvk() {
    if (isWine() || !patchOn()) return;
    HMODULE dxvk = loadBundled();
    if (!dxvk) return;
    auto* exe = reinterpret_cast<BYTE*>(GetModuleHandleW(nullptr));
    const IMAGE_DATA_DIRECTORY dir = headersOf(exe)->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_IMPORT];
    for (auto* d = reinterpret_cast<IMAGE_IMPORT_DESCRIPTOR*>(exe + dir.VirtualAddress); d->Name; ++d) {
        if (lstrcmpiA(reinterpret_cast<char*>(exe + d->Name), "d3d9.dll") || !d->OriginalFirstThunk) continue;
        auto* name = reinterpret_cast<IMAGE_THUNK_DATA32*>(exe + d->OriginalFirstThunk);
        auto* slot = reinterpret_cast<IMAGE_THUNK_DATA32*>(exe + d->FirstThunk);
        for (; name->u1.AddressOfData; ++name, ++slot) {
            if (IMAGE_SNAP_BY_ORDINAL32(name->u1.Ordinal)) continue;
            const auto* by = reinterpret_cast<IMAGE_IMPORT_BY_NAME*>(exe + name->u1.AddressOfData);
            FARPROC to = GetProcAddress(dxvk, reinterpret_cast<const char*>(by->Name));
            DWORD old;
            if (!to || !VirtualProtect(&slot->u1.Function, sizeof(DWORD), PAGE_READWRITE, &old)) continue;
            slot->u1.Function = reinterpret_cast<DWORD>(to);
            VirtualProtect(&slot->u1.Function, sizeof(DWORD), old, &old);
        }
    }
}

// Loaded through the launcher's import entry rather than as the game's d3d9.dll.
bool listedByLauncher(HINSTANCE self) {
    wchar_t path[MAX_PATH * 2];
    GetModuleFileNameW(self, path, MAX_PATH);
    const wchar_t* name = wcsrchr(path, L'\\');
    return _wcsicmp(name ? name + 1 : path, L"d3d9.dll") != 0;
}

// Every *.asi in TransformedPatch\ and beside the game, in the order of their names, as when all were beside the game.
// The patch's own win: an older copy of one left beside the game stays out.
void loadPlugins() {
    constexpr const wchar_t* kFrom[] = {L"TransformedPatch\\", L""};
    struct Plugin {
        const wchar_t* from;
        wchar_t name[MAX_PATH];
    };
    static Plugin all[64];
    int n = 0;
    wchar_t dir[MAX_PATH * 2], file[MAX_PATH * 3];
    gameFolder(dir);
    for (const wchar_t* from : kFrom) {
        wcscpy(file, dir);
        wcscat(file, from);
        wcscat(file, L"*.asi");
        WIN32_FIND_DATAW fd;
        HANDLE h = FindFirstFileW(file, &fd);
        if (h == INVALID_HANDLE_VALUE) continue;
        do {
            int at = 0;
            while (at < n && _wcsicmp(all[at].name, fd.cFileName) < 0) at++;
            if (n == 64 || (at < n && !_wcsicmp(all[at].name, fd.cFileName))) continue;
            for (int i = n++; i > at; i--) all[i] = all[i - 1];
            all[at].from = from;
            wcscpy(all[at].name, fd.cFileName);
        } while (FindNextFileW(h, &fd));
        FindClose(h);
    }
    for (int i = 0; i < n; i++) {
        wcscpy(file, dir);
        wcscat(file, all[i].from);
        wcscat(file, all[i].name);
        LoadLibraryW(file);
    }
}

} // namespace

#define FORWARD(ret, name, args, call, fail)                         \
    extern "C" ret WINAPI name args {                                \
        static auto f = reinterpret_cast<ret(WINAPI*) args>(real(#name)); \
        if (!f) return fail;                                         \
        return f call;                                               \
    }
#define NOTHING

FORWARD(void*, Direct3DCreate9, (UINT v), (v), nullptr)
FORWARD(HRESULT, Direct3DCreate9Ex, (UINT v, void** o), (v, o), E_NOTIMPL)
FORWARD(int, D3DPERF_BeginEvent, (DWORD c, LPCWSTR n), (c, n), -1)
FORWARD(int, D3DPERF_EndEvent, (), (), -1)
FORWARD(DWORD, D3DPERF_GetStatus, (), (), 0)
FORWARD(BOOL, D3DPERF_QueryRepeatFrame, (), (), FALSE)
FORWARD(void, D3DPERF_SetMarker, (DWORD c, LPCWSTR n), (c, n), NOTHING)
FORWARD(void, D3DPERF_SetOptions, (DWORD o), (o), NOTHING)
FORWARD(void, D3DPERF_SetRegion, (DWORD c, LPCWSTR n), (c, n), NOTHING)
FORWARD(void*, Direct3DShaderValidatorCreate9, (), (), nullptr)

BOOL WINAPI DllMain(HINSTANCE inst, DWORD reason, LPVOID) {
    if (reason == DLL_PROCESS_ATTACH) {
        DisableThreadLibraryCalls(inst);
        if (listedByLauncher(inst)) {
            restoreImportDirectory();
            useBundledDxvk();
        }
        loadPlugins();
    }
    return TRUE;
}
