#include "platform/steam_pads.h"

#include <windows.h>

namespace tl {

namespace {

// Under Proton the variable holds a host path: "/home/..." is Z:\\home\\...
HANDLE openList() {
    wchar_t path[1024] = L"Z:";
    const DWORD n = GetEnvironmentVariableW(L"SteamVirtualGamepadInfo", path + 2, 1021);
    if (!n || n >= 1021)
        return INVALID_HANDLE_VALUE;
    const bool host = path[2] == L'/';
    if (host)
        for (wchar_t* c = path; *c; ++c)
            if (*c == L'/')
                *c = L'\\';
    return CreateFileW(host ? path : path + 2, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                       nullptr, OPEN_EXISTING, 0, nullptr);
}

unsigned long long writeTime(HANDLE f) {
    FILETIME t{};
    GetFileTime(f, nullptr, nullptr, &t);
    return static_cast<unsigned long long>(t.dwHighDateTime) << 32 | t.dwLowDateTime;
}

} // namespace

std::vector<SteamVirtualPad> readSteamPads(unsigned long long* stamp) {
    if (stamp)
        *stamp = 0;
    const HANDLE f = openList();
    if (f == INVALID_HANDLE_VALUE)
        return {};
    if (stamp)
        *stamp = writeTime(f);
    std::string text(64 * 1024, '\0');
    DWORD got = 0;
    if (!ReadFile(f, text.data(), static_cast<DWORD>(text.size()), &got, nullptr))
        got = 0;
    CloseHandle(f);
    text.resize(got);
    return parseSteamVirtualPads(text);
}

unsigned long long steamPadsStamp() {
    const HANDLE f = openList();
    if (f == INVALID_HANDLE_VALUE)
        return 0;
    const unsigned long long t = writeTime(f);
    CloseHandle(f);
    return t;
}

} // namespace tl
