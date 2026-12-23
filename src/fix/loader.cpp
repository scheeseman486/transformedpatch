// d3d9.dll: chains to DXVK (or the system Direct3D 9) and loads every *.asi beside the game.
// Proton already prefers a d3d9.dll in the game folder, so no launch options are needed there.
#include <windows.h>
#include <wchar.h>

namespace {

HMODULE g_real;
INIT_ONCE g_once = INIT_ONCE_STATIC_INIT;

bool isWine() { return GetProcAddress(GetModuleHandleW(L"ntdll.dll"), "wine_get_version") != nullptr; }

void gameFolder(wchar_t* out) {
    GetModuleFileNameW(nullptr, out, MAX_PATH);
    if (wchar_t* s = wcsrchr(out, L'\\')) s[1] = 0;
}

BOOL CALLBACK loadReal(PINIT_ONCE, PVOID, PVOID*) {
    wchar_t path[MAX_PATH * 2];
    // Proton brings its own DXVK. On Windows use the bundled one, unless the patch is switched off.
    gameFolder(path);
    wcscat(path, L"TransformedFix.ini");
    if (!isWine() && GetPrivateProfileIntW(L"Patch", L"Enabled", 1, path)) {
        gameFolder(path);
        wcscat(path, L"dxvk\\d3d9.dll");
        g_real = LoadLibraryW(path);
    }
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

void loadPlugins() {
    wchar_t dir[MAX_PATH * 2], pat[MAX_PATH * 2];
    gameFolder(dir);
    wcscpy(pat, dir);
    wcscat(pat, L"*.asi");
    WIN32_FIND_DATAW fd;
    HANDLE h = FindFirstFileW(pat, &fd);
    if (h == INVALID_HANDLE_VALUE) return;
    do {
        wchar_t file[MAX_PATH * 2];
        wcscpy(file, dir);
        wcscat(file, fd.cFileName);
        LoadLibraryW(file);
    } while (FindNextFileW(h, &fd));
    FindClose(h);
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
        loadPlugins();
    }
    return TRUE;
}
