#include "platform/process.h"

#include "core/cmdline.h"
#include "core/launch_check.h"
#include "platform/log.h"
#include "platform/system_info.h"
#include "platform/win.h"

#include <shellapi.h>
#include <tlhelp32.h>
#include <winternl.h>

#include <algorithm>
#include <cstddef>
#include <cstring>

namespace tl {

namespace {
HANDLE g_game = nullptr;
DWORD g_gameId = 0;
bool g_patched = false;
ULONGLONG g_gameStart = 0;

// Steam takes a while to start the game again, and may first ask which way.
constexpr ULONGLONG kSteamRestartMs = 30000;

const char* exitCodeName(DWORD code) {
    switch (code) {
    case 0: return "a normal exit";
    case 3: return "the game's normal quit";
    case 0xC0000005: return "a crash (access violation)";
    case 0xC000001D: return "a crash (illegal instruction)";
    case 0xC0000094: return "a crash (divide by zero)";
    case 0xC00000FD: return "a crash (stack overflow)";
    case 0xC0000374: return "a crash (heap corruption)";
    case 0xC0000409: return "a crash (stack buffer overrun)";
    default: return (code & 0xF0000000) == 0xC0000000 ? "a crash" : "an exit code the game chose";
    }
}
// Adds an import of `function` from `dll` to the suspended process's main image, in its memory
// only. The game's import directory is copied, with one more descriptor, into memory above the
// image, and the header points at the copy. Windows' loader then loads the DLL with the game's
// own imports, before any of the game's code (and Steam's DRM wrapper) runs. The patch's
// loader puts the header back as it is on disk. Returns "" or what went wrong.
std::string addImport(HANDLE process, const char* dll, const char* function) {
    auto read = [process](DWORD at, void* to, SIZE_T n) {
        SIZE_T got = 0;
        return ReadProcessMemory(process, reinterpret_cast<LPCVOID>(static_cast<ULONG_PTR>(at)), to, n, &got) && got == n;
    };
    auto write = [process](DWORD at, const void* from, SIZE_T n) {
        SIZE_T got = 0;
        return WriteProcessMemory(process, reinterpret_cast<LPVOID>(static_cast<ULONG_PTR>(at)), from, n, &got) && got == n;
    };
    using Query = LONG(WINAPI*)(HANDLE, PROCESSINFOCLASS, PVOID, ULONG, PULONG);
    const auto query = reinterpret_cast<Query>(
        reinterpret_cast<void*>(GetProcAddress(GetModuleHandleW(L"ntdll.dll"), "NtQueryInformationProcess")));
    PROCESS_BASIC_INFORMATION pbi{};
    ULONG len = 0;
    if (!query || query(process, ProcessBasicInformation, &pbi, sizeof pbi, &len) != 0)
        return "no process information";
    DWORD base = 0;  // PEB.ImageBaseAddress
    if (!read(static_cast<DWORD>(reinterpret_cast<ULONG_PTR>(pbi.PebBaseAddress)) + 8, &base, sizeof base) || !base)
        return "no image base";
    IMAGE_DOS_HEADER dos{};
    IMAGE_NT_HEADERS32 nt{};
    if (!read(base, &dos, sizeof dos) || dos.e_magic != IMAGE_DOS_SIGNATURE ||
        !read(base + static_cast<DWORD>(dos.e_lfanew), &nt, sizeof nt) || nt.Signature != IMAGE_NT_SIGNATURE)
        return "unreadable headers";
    const IMAGE_DATA_DIRECTORY imports = nt.OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_IMPORT];
    std::vector<IMAGE_IMPORT_DESCRIPTOR> descs;
    for (;;) {
        IMAGE_IMPORT_DESCRIPTOR d{};
        if (descs.size() > 256 ||
            !read(base + imports.VirtualAddress + static_cast<DWORD>(descs.size() * sizeof d), &d, sizeof d))
            return "unreadable import table";
        if (!d.Name && !d.FirstThunk)
            break;
        descs.push_back(d);
    }

    // The block: the descriptors (the game's, ours, an empty one), our name table and address
    // table (one entry each), the function's hint and name, the DLL's name.
    const auto descBytes = static_cast<DWORD>((descs.size() + 2) * sizeof(IMAGE_IMPORT_DESCRIPTOR));
    const DWORD names = descBytes, slots = names + 8, byName = slots + 8;
    const DWORD dllName = (byName + 2 + static_cast<DWORD>(std::strlen(function)) + 1 + 1) & ~1u;
    const DWORD total = dllName + static_cast<DWORD>(std::strlen(dll)) + 1;
    // The first free stretch above the image, found by walking the memory map.
    DWORD at = 0;
    for (DWORD a = base + nt.OptionalHeader.SizeOfImage; !at && a < 0x7fff0000u;) {
        MEMORY_BASIC_INFORMATION m{};
        if (!VirtualQueryEx(process, reinterpret_cast<LPCVOID>(static_cast<ULONG_PTR>(a)), &m, sizeof m))
            break;
        const auto from = static_cast<DWORD>(reinterpret_cast<ULONG_PTR>(m.BaseAddress));
        const auto end = from + static_cast<DWORD>(m.RegionSize);
        const DWORD start = (std::max(a, from) + 0xffff) & ~0xffffu;  // allocation granularity
        if (m.State == MEM_FREE && start + total <= end)
            at = static_cast<DWORD>(reinterpret_cast<ULONG_PTR>(VirtualAllocEx(
                process, reinterpret_cast<LPVOID>(static_cast<ULONG_PTR>(start)), total, MEM_RESERVE | MEM_COMMIT, PAGE_READWRITE)));
        if (end <= a)
            break;
        a = end;
    }
    if (!at)
        return "no memory above the game";
    const DWORD rva = at - base;
    std::vector<BYTE> block(total);
    std::memcpy(block.data(), descs.data(), descs.size() * sizeof(IMAGE_IMPORT_DESCRIPTOR));
    IMAGE_IMPORT_DESCRIPTOR ours{};
    ours.OriginalFirstThunk = rva + names;
    ours.FirstThunk = rva + slots;
    ours.Name = rva + dllName;
    std::memcpy(block.data() + descs.size() * sizeof ours, &ours, sizeof ours);
    const DWORD entry = rva + byName;
    std::memcpy(block.data() + names, &entry, sizeof entry);
    std::memcpy(block.data() + slots, &entry, sizeof entry);
    std::memcpy(block.data() + byName + 2, function, std::strlen(function));  // hint 0
    std::memcpy(block.data() + dllName, dll, std::strlen(dll));
    if (!write(at, block.data(), total))
        return "couldn't write the import block";

    const IMAGE_DATA_DIRECTORY dirs[2] = {{rva, descBytes}, {0, 0}};  // imports; no bound imports
    const DWORD dirAt = base + static_cast<DWORD>(dos.e_lfanew) +
                        static_cast<DWORD>(offsetof(IMAGE_NT_HEADERS32, OptionalHeader.DataDirectory));
    DWORD old = 0;
    if (!VirtualProtectEx(process, reinterpret_cast<LPVOID>(static_cast<ULONG_PTR>(base)), 4096, PAGE_READWRITE, &old))
        return "couldn't unprotect the header";
    const bool ok = write(dirAt + IMAGE_DIRECTORY_ENTRY_IMPORT * sizeof dirs[0], &dirs[0], sizeof dirs[0]) &&
                    write(dirAt + IMAGE_DIRECTORY_ENTRY_BOUND_IMPORT * sizeof dirs[0], &dirs[1], sizeof dirs[1]);
    VirtualProtectEx(process, reinterpret_cast<LPVOID>(static_cast<ULONG_PTR>(base)), 4096, old, &old);
    return ok ? std::string() : "couldn't write the header";
}

// How far the patch got in the game, by its own log. That one says whose it is, as an older one may still be there.
void logPatch(const Paths& paths) {
    std::string text;
    if (!win::readFile(paths.patchLog(), text) || !logIsFrom(text, g_gameId))
        text.clear();
    const std::string last = lastLogLine(text);
    log::write("patch: %s%s%s", patchReachText(patchReach(text)), last.empty() ? "" : "; its log ends with: ", last.c_str());
}

// What is loaded in the game besides Windows' own: the patch, and overlays and such that may get in its way. Names only.
void logModules() {
    HANDLE snap = INVALID_HANDLE_VALUE;
    for (int i = 0; i < 5 && snap == INVALID_HANDLE_VALUE; ++i) {  // it fails while the game is loading something
        snap = CreateToolhelp32Snapshot(TH32CS_SNAPMODULE, g_gameId);
        if (snap == INVALID_HANDLE_VALUE && GetLastError() != ERROR_BAD_LENGTH)
            break;
    }
    if (snap == INVALID_HANDLE_VALUE) {
        log::write("loaded in the game: can't tell (%lu)", static_cast<unsigned long>(GetLastError()));
        return;
    }
    wchar_t windows[MAX_PATH] = {};
    const UINT n = GetSystemWindowsDirectoryW(windows, MAX_PATH);
    std::string names;
    MODULEENTRY32W m{};
    m.dwSize = sizeof m;
    for (BOOL more = Module32FirstW(snap, &m); more; more = Module32NextW(snap, &m))
        if (_wcsnicmp(m.szExePath, windows, n) != 0 && _wcsicmp(m.szModule, kGameExeName) != 0)
            names += (names.empty() ? "" : ", ") + win::u8(m.szModule);
    CloseHandle(snap);
    log::write("loaded in the game: %s", names.empty() ? "nothing but Windows' own" : names.c_str());
}

// Another copy of the game, started after ours, and not by a launcher: that's the player trying again. Logs who started it.
bool startedAgain(const FILETIME& ours) {
    const HANDLE snap = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
    if (snap == INVALID_HANDLE_VALUE)
        return false;
    bool found = false;
    PROCESSENTRY32W e{};
    e.dwSize = sizeof e;
    for (BOOL more = Process32FirstW(snap, &e); more && !found; more = Process32NextW(snap, &e)) {
        if (e.th32ProcessID == g_gameId || _wcsicmp(e.szExeFile, kGameExeName) != 0)
            continue;
        const HANDLE p = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, e.th32ProcessID);
        if (!p)
            continue;
        FILETIME theirs{}, x{};
        const std::string by = parentOf(p);
        found = GetProcessTimes(p, &theirs, &x, &x, &x) && CompareFileTime(&theirs, &ours) > 0 && _stricmp(by.c_str(), "Launcher.exe") != 0;
        if (found)
            log::write("the game was started again without the patch, pid %lu, by %s", static_cast<unsigned long>(e.th32ProcessID),
                       by.empty() ? "a program that's gone" : by.c_str());
        CloseHandle(p);
    }
    CloseHandle(snap);
    return found;
}

} // namespace

bool startGame(const Paths& paths, const std::vector<std::wstring>& args,
               const std::vector<std::pair<std::wstring, std::wstring>>& env, const std::wstring& listedDll,
               std::string& error) {
    const std::wstring exe = paths.gameExe();
    if (!win::fileExists(exe)) {
        error = "Game not found: " + win::u8(exe);
        return false;
    }
    // For the game only: a launch that fails leaves the launcher as it was.
    std::vector<std::pair<std::wstring, std::wstring>> was;
    for (const auto& [name, value] : env) {
        if (name != user_folder::kVariable)  // it has the player's name in it, and logs get posted
            log::write("launch: %s=%s for the game", win::u8(name).c_str(), win::u8(value).c_str());
        was.emplace_back(name, win::envVar(name.c_str()));
        SetEnvironmentVariableW(name.c_str(), value.c_str());
    }

    std::wstring cmd = buildCommandLine(exe, args);
    STARTUPINFOW si{};
    si.cb = sizeof si;
    PROCESS_INFORMATION pi{};
    const ULONGLONG t0 = GetTickCount64();
    const DWORD flags = listedDll.empty() ? 0 : CREATE_SUSPENDED;
    const BOOL started = CreateProcessW(exe.c_str(), cmd.data(), nullptr, nullptr, FALSE, flags, nullptr, paths.gameDir.c_str(), &si, &pi);
    const DWORD code = started ? ERROR_SUCCESS : GetLastError();
    for (const auto& [name, value] : was)
        SetEnvironmentVariableW(name.c_str(), value.empty() ? nullptr : value.c_str());
    if (!started) {
        // Windows XP mode asks for an administrator too, though its Properties page doesn't say so.
        const std::string set = compatibilityOf(exe);
        if (code == ERROR_ELEVATION_REQUIRED)
            log::write("launch: the game needs an administrator; compatibility settings: %s", set.empty() ? "none" : set.c_str());
        error = code != ERROR_ELEVATION_REQUIRED ? "Couldn't start the game (error " + std::to_string(code) + ")"
                : set.empty()                    ? "Windows is set to run the game as administrator"
                                                 : "Turn off compatibility mode in the game's Properties in Windows, then launch again.";
        return false;
    }
    const ULONGLONG t1 = GetTickCount64();
    if (!listedDll.empty()) {
        // An import name is ANSI; the relative path is plain ASCII, whatever the game folder is called.
        // The name it imports is any export the loader has; the game never calls it.
        const std::string why = addImport(pi.hProcess, win::u8(listedDll).c_str(), "Direct3DCreate9");
        if (!why.empty()) {
            TerminateProcess(pi.hProcess, 1);
            CloseHandle(pi.hThread);
            CloseHandle(pi.hProcess);
            log::write("launch: couldn't add %s to the game's imports: %s", win::u8(listedDll).c_str(), why.c_str());
            error = "Couldn't load the patch into the game (" + why + ")";
            return false;
        }
        ResumeThread(pi.hThread);
    }
    log::write("game started, pid %lu%s (%llu + %llu ms): %s", static_cast<unsigned long>(pi.dwProcessId),
               listedDll.empty() ? ", unpatched" : ", with the patch's loader listed", t1 - t0, GetTickCount64() - t1,
               win::u8(cmd).c_str());
    CloseHandle(pi.hThread);
    g_game = pi.hProcess;
    g_gameId = pi.dwProcessId;
    g_patched = !listedDll.empty();
    g_gameStart = GetTickCount64();
    return true;
}

bool watchGame(const Paths& paths, unsigned ms) {
    if (!g_game)
        return false;
    bool again = false;
    const ULONGLONG waited = GetTickCount64() - g_gameStart;
    if (waited < ms && WaitForSingleObject(g_game, static_cast<DWORD>(ms - waited)) == WAIT_OBJECT_0) {
        DWORD code = 0;
        GetExitCodeProcess(g_game, &code);
        log::write("game quit after %.1f s: exit code 0x%08lx, %s", static_cast<double>(GetTickCount64() - g_gameStart) / 1000.0,
                   static_cast<unsigned long>(code), exitCodeName(code));
        if (g_patched) {
            logPatch(paths);
            FILETIME ours{}, x{};
            GetProcessTimes(g_game, &ours, &x, &x, &x);
            // Only a game that Steam didn't start is worth waiting for. Under Wine it has no way back.
            const ULONGLONG until = GetTickCount64() + (steamState().started || win::isWine() ? 0 : kSteamRestartMs);
            while (!(again = startedAgain(ours)) && GetTickCount64() < until)
                Sleep(500);
        }
    } else {
        log::write("game still running after %u s", ms / 1000);
        if (g_patched) {
            logPatch(paths);
            logModules();
        }
    }
    CloseHandle(g_game);
    g_game = nullptr;
    return again;
}

namespace {

void openOutside(const std::wstring& what) {
    if (win::isWine()) {
        // winebrowser hands it to the host's xdg-open.
        std::wstring cmd = L"winebrowser.exe " + quoteArg(what);
        STARTUPINFOW si{};
        si.cb = sizeof si;
        PROCESS_INFORMATION pi{};
        if (CreateProcessW(nullptr, cmd.data(), nullptr, nullptr, FALSE, CREATE_NO_WINDOW, nullptr, nullptr, &si, &pi)) {
            CloseHandle(pi.hThread);
            CloseHandle(pi.hProcess);
            log::write("opened %s with winebrowser", win::u8(what).c_str());
            return;
        }
        log::write("winebrowser failed (%lu); using the shell", static_cast<unsigned long>(GetLastError()));
    }
    ShellExecuteW(nullptr, L"open", what.c_str(), nullptr, nullptr, SW_SHOWNORMAL);
}

} // namespace

void openFolder(const std::wstring& folder) { openOutside(folder); }
void openPage(const std::wstring& url) { openOutside(url); }

} // namespace tl
