#include "platform/system_info.h"

#include "core/launch_check.h"
#include "platform/log.h"

#include <psapi.h>
#include <winternl.h>

#include <cstdio>

namespace tl {

namespace {

// The path of a running program, or "". Works across 32 and 64 bits, and for an elevated one.
std::wstring imageOf(HANDLE process) {
    wchar_t path[MAX_PATH * 2] = {};
    DWORD n = static_cast<DWORD>(std::size(path));
    return QueryFullProcessImageNameW(process, 0, path, &n) ? std::wstring(path, n) : std::wstring();
}

std::wstring nameOf(const std::wstring& path) {
    const auto k = path.find_last_of(L"\\/");
    return k == std::wstring::npos ? path : path.substr(k + 1);
}

std::string fileText(const std::wstring& path) {
    WIN32_FILE_ATTRIBUTE_DATA a{};
    if (!GetFileAttributesExW(path.c_str(), GetFileExInfoStandard, &a))
        return "missing";
    return std::to_string(a.nFileSizeLow) + " bytes";  // no version: DXVK gives Windows' own
}

// What Windows says it is. In a compatibility mode that's the old one: "6.1 build 7600" on Windows 11.
WindowsVersion toldWindows() {
    using RtlGetVersionFn = LONG(WINAPI*)(OSVERSIONINFOW*);
    OSVERSIONINFOW info{};
    info.dwOSVersionInfoSize = sizeof info;
    const auto get = reinterpret_cast<RtlGetVersionFn>(reinterpret_cast<void*>(GetProcAddress(GetModuleHandleW(L"ntdll.dll"), "RtlGetVersion")));
    if (!get || get(&info) != 0)
        return {};
    return {info.dwMajorVersion, info.dwMinorVersion, info.dwBuildNumber};
}

// What it is: from KUSER_SHARED_DATA (ntddk.h), which the kernel fills in and every process can read at this address.
// No mode changes it, whereas some do change what the registry says. The build is there since Windows 10, else 0.
WindowsVersion realWindows() {
    const auto at = [](ULONG_PTR offset) { return *reinterpret_cast<const volatile ULONG*>(0x7ffe0000 + offset); };
    return {at(0x26c), at(0x270), at(0x260) & 0xffff};
}

std::string versionText(WindowsVersion v) {
    return std::to_string(v.major) + "." + std::to_string(v.minor) + (v.build ? " build " + std::to_string(v.build) : "");
}

// One of the two places Windows' own Properties window writes to. Both in the 64-bit view.
std::string settingsOf(const std::wstring& exe, bool allUsers) {
    wchar_t value[1024] = {};
    DWORD size = sizeof value;
    if (RegGetValueW(allUsers ? HKEY_LOCAL_MACHINE : HKEY_CURRENT_USER, L"Software\\Microsoft\\Windows NT\\CurrentVersion\\AppCompatFlags\\Layers", exe.c_str(),
                     RRF_RT_REG_SZ | RRF_SUBKEY_WOW6464KEY, nullptr, value, &size) != ERROR_SUCCESS)
        return "";
    return win::u8(value);
}

std::wstring ownFile() {
    wchar_t self[MAX_PATH * 2] = {};
    GetModuleFileNameW(nullptr, self, static_cast<DWORD>(std::size(self)));
    return self;
}

} // namespace

std::string osVersion() {
    HMODULE ntdll = GetModuleHandleW(L"ntdll.dll");
    const WindowsVersion told = toldWindows(), real = realWindows();
    std::string v = told.major ? "Windows " + versionText(told) : "Windows";
    if (told.major && (told.major != real.major || told.minor != real.minor || (real.build && told.build != real.build)))
        v += ", really " + versionText(real);
    using WineVersionFn = const char*(CDECL*)();
    if (const auto wine = reinterpret_cast<WineVersionFn>(reinterpret_cast<void*>(GetProcAddress(ntdll, "wine_get_version"))))
        v += std::string(", Wine ") + wine();
    return v;
}

// The client writes its process here once someone has signed in, and 0 as it quits. After a crash it's out of date. Proton
// puts a number there that no process has, as its Steam is the one outside.
SteamRunning steamRunning() {
    DWORD pid = 0, size = sizeof pid;
    if (RegGetValueW(HKEY_CURRENT_USER, L"Software\\Valve\\Steam\\ActiveProcess", L"pid", RRF_RT_REG_DWORD, nullptr, &pid, &size))
        return SteamRunning::Unknown;
    if (!pid)
        return SteamRunning::No;
    const SteamRunning gone = win::isWine() ? SteamRunning::Unknown : SteamRunning::No;
    const HANDLE p = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid);
    if (!p)
        return GetLastError() == ERROR_ACCESS_DENIED ? SteamRunning::Unknown : gone;
    DWORD code = 0;
    const bool alive = GetExitCodeProcess(p, &code) && code == STILL_ACTIVE;
    const std::wstring name = nameOf(imageOf(p));
    CloseHandle(p);
    if (!alive)
        return gone;
    if (name.empty())
        return SteamRunning::Unknown;
    return _wcsicmp(name.c_str(), L"steam.exe") == 0 ? SteamRunning::Yes : gone;
}

const SteamState& steamState() {
    static const SteamState state = [] {
        SteamState s;
        s.appId = win::u8(win::envVar(L"SteamAppId"));
        s.started = startedBySteam(s.appId);
        return s;
    }();
    return state;
}

std::string steamText() {
    const SteamState& s = steamState();
    std::string t = s.started ? "started by Steam" : "not started by Steam";
    if (!s.started)
        t += s.appId.empty() ? " (no SteamAppId)" : " as this game (SteamAppId " + s.appId + ")";
    const SteamRunning r = steamRunning();
    return t + "; Steam " + (r == SteamRunning::Yes ? "is running" : r == SteamRunning::No ? "isn't running" : "may be running");
}

std::string parentOf(HANDLE process) {
    using Query = LONG(WINAPI*)(HANDLE, PROCESSINFOCLASS, PVOID, ULONG, PULONG);
    const auto query = reinterpret_cast<Query>(
        reinterpret_cast<void*>(GetProcAddress(GetModuleHandleW(L"ntdll.dll"), "NtQueryInformationProcess")));
    PROCESS_BASIC_INFORMATION pbi{};
    ULONG len = 0;
    if (!query || query(process, ProcessBasicInformation, &pbi, sizeof pbi, &len) != 0)
        return {};
    const HANDLE p = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, static_cast<DWORD>(pbi.InheritedFromUniqueProcessId));
    if (!p)
        return {};
    FILETIME theirs{}, ours{}, x{};
    const bool older = GetProcessTimes(p, &theirs, &x, &x, &x) && GetProcessTimes(process, &ours, &x, &x, &x) &&
                       CompareFileTime(&theirs, &ours) <= 0;  // else the number has gone to another program since
    const std::string name = older ? win::u8(nameOf(imageOf(p))) : std::string();
    CloseHandle(p);
    return name;
}

bool elevated() {
    HANDLE token = nullptr;
    if (!OpenProcessToken(GetCurrentProcess(), TOKEN_QUERY, &token))
        return false;
    TOKEN_ELEVATION e{};
    DWORD n = 0;
    const bool yes = GetTokenInformation(token, TokenElevation, &e, sizeof e, &n) && e.TokenIsElevated;
    CloseHandle(token);
    return yes;
}

std::string compatibilityOf(const std::wstring& exe) {
    const std::string mine = settingsOf(exe, false), all = settingsOf(exe, true);
    return mine + (mine.empty() || all.empty() ? "" : "; ") + (all.empty() ? "" : all + " (all users)");
}

CompatibilityModes compatibilityModes(const Paths& paths) {
    CompatibilityFacts f;
    if (!win::isWine()) {  // there a program's version is winecfg's business
        f.told = toldWindows();
        f.real = realWindows();
    }
    f.applied = win::u8(win::envVar(L"__COMPAT_LAYER"));
    f.launcherUser = settingsOf(ownFile(), false);
    f.launcherAll = settingsOf(ownFile(), true);
    f.gameUser = settingsOf(paths.gameExe(), false);
    f.gameAll = settingsOf(paths.gameExe(), true);
    f.parent = parentOf(GetCurrentProcess());
    return compatibilityModes(f);
}

void logSystem(const Paths& paths) {
    const std::string parent = parentOf(GetCurrentProcess());
    log::write("%s%s", osVersion().c_str(), !win::isWine() && elevated() ? ", as administrator" : "");
    log::write("%s; from %s", steamText().c_str(), parent.empty() ? "a program that's gone" : parent.c_str());
    log::write("game folder: %s", win::u8(paths.gameDir).c_str());
    if (const std::string c = compatibilityOf(ownFile()); !c.empty())
        log::write("compatibility settings, launcher: %s", c.c_str());
    if (const std::string c = compatibilityOf(paths.gameExe()); !c.empty())
        log::write("compatibility settings, game: %s", c.c_str());
    if (const std::wstring layer = win::envVar(L"__COMPAT_LAYER"); !layer.empty())
        log::write("compatibility settings, in effect: %s", win::u8(layer).c_str());
}

void logOthers(const Paths& paths) {
    HMODULE m[512];
    DWORD size = 0;
    wchar_t dir[MAX_PATH] = {};
    const UINT n = GetWindowsDirectoryW(dir, MAX_PATH);
    if (!n || n >= MAX_PATH || !K32EnumProcessModules(GetCurrentProcess(), m, sizeof m, &size))
        return;
    const std::wstring windows = dir;
    std::string others;
    for (DWORD i = 0; i < size / sizeof *m && i < std::size(m); ++i) {
        wchar_t path[MAX_PATH] = {};
        GetModuleFileNameW(m[i], path, MAX_PATH);
        const auto in = [&](const std::wstring& folder) { return _wcsnicmp(path, folder.c_str(), folder.size()) == 0; };
        // Not all of Windows' folder: a compatibility setting works through files in its AppPatch.
        if (!*path || in(windows + L"\\System32\\") || in(windows + L"\\SysWOW64\\") || in(windows + L"\\WinSxS\\") || in(paths.gameDir + L"\\") || in(paths.exeDir + L"\\"))
            continue;
        others += (others.empty() ? "" : ", ") + win::u8(nameOf(path));
    }
    log::write("others' files in the launcher: %s", others.empty() ? "none" : others.c_str());
}

void logGameFolder(const Paths& paths) {
    log::write("files: game %s; loader %s; patch %s; DXVK %s", fileText(paths.gameExe()).c_str(), fileText(paths.patchLoader()).c_str(),
               fileText(paths.patchPlugin()).c_str(), fileText(paths.gameDir + L"\\dxvk\\d3d9.dll").c_str());
    // DLLs that other mods and overlays put beside a game to get into it, and other plugins of ours.
    std::string others;
    for (const wchar_t* name : {L"d3d9.dll", L"dinput8.dll", L"dxgi.dll", L"d3d11.dll", L"xinput1_3.dll", L"winmm.dll", L"version.dll",
                                L"dsound.dll", L"steam_appid.txt", L"dxvk.conf"})
        if (win::fileExists(paths.gameDir + L"\\" + name))
            others += (others.empty() ? "" : ", ") + win::u8(name);
    WIN32_FIND_DATAW fd{};
    const HANDLE h = FindFirstFileW((paths.gameDir + L"\\*.asi").c_str(), &fd);
    if (h != INVALID_HANDLE_VALUE) {
        do
            others += (others.empty() ? "" : ", ") + win::u8(fd.cFileName);
        while (FindNextFileW(h, &fd));
        FindClose(h);
    }
    if (!others.empty())
        log::write("also in the game folder: %s", others.c_str());
}

} // namespace tl
