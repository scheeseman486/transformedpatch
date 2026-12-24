#include "platform/process.h"

#include "core/cmdline.h"
#include "platform/log.h"
#include "platform/win.h"

#include <shellapi.h>

namespace tl {

namespace {
HANDLE g_game = nullptr;
ULONGLONG g_gameStart = 0;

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
} // namespace

bool startGame(const Paths& paths, const std::vector<std::wstring>& args,
               const std::vector<std::pair<std::wstring, std::wstring>>& env, std::string& error) {
    const std::wstring exe = paths.gameExe();
    if (!win::fileExists(exe)) {
        error = "Game not found: " + win::u8(exe);
        return false;
    }
    for (const auto& [name, value] : env)
        SetEnvironmentVariableW(name.c_str(), value.c_str());

    std::wstring cmd = buildCommandLine(exe, args);
    STARTUPINFOW si{};
    si.cb = sizeof si;
    PROCESS_INFORMATION pi{};
    if (!CreateProcessW(exe.c_str(), cmd.data(), nullptr, nullptr, FALSE, 0, nullptr, paths.gameDir.c_str(), &si, &pi)) {
        error = "Couldn't start the game (error " + std::to_string(GetLastError()) + ")";
        return false;
    }
    log::write("game started, pid %lu: %s", static_cast<unsigned long>(pi.dwProcessId), win::u8(cmd).c_str());
    CloseHandle(pi.hThread);
    g_game = pi.hProcess;
    g_gameStart = GetTickCount64();
    return true;
}

void watchGame(unsigned ms) {
    if (!g_game)
        return;
    const ULONGLONG waited = GetTickCount64() - g_gameStart;
    if (waited < ms && WaitForSingleObject(g_game, static_cast<DWORD>(ms - waited)) == WAIT_OBJECT_0) {
        DWORD code = 0;
        GetExitCodeProcess(g_game, &code);
        log::write("game quit after %.1f s: exit code 0x%08lx, %s", static_cast<double>(GetTickCount64() - g_gameStart) / 1000.0,
                   static_cast<unsigned long>(code), exitCodeName(code));
    } else {
        log::write("game still running after %u s", ms / 1000);
    }
    CloseHandle(g_game);
    g_game = nullptr;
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
