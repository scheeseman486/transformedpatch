#include "fix/table_changes.h"

#include <windows.h>
#include <wchar.h>

namespace table_changes {

std::vector<Change> read(const std::wstring& gameDir, const std::wstring& racersIni) {
    std::vector<Change> all;
    std::vector<wchar_t> text(1 << 14);
    // Each line is "2138703=222,223": where, what's there, what it becomes.
    const DWORD n = GetPrivateProfileSectionW(L"GameData.M00", text.data(), static_cast<DWORD>(text.size()), racersIni.c_str());
    for (const wchar_t* line = text.data(); n && *line; line += wcslen(line) + 1) {
        unsigned at = 0, was = 0, now = 0;
        if (swscanf(line, L"%u=%u,%u", &at, &was, &now) != 3 || was > 255 || now > 255) return {};
        all.push_back({at, static_cast<std::uint8_t>(was), static_cast<std::uint8_t>(now)});
    }
    if (all.empty()) return all;
    HANDLE f = CreateFileW((gameDir + kArchive).c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_DELETE, nullptr, OPEN_EXISTING, 0, nullptr);
    if (f == INVALID_HANDLE_VALUE) return {};
    bool same = true;
    for (const Change& c : all) {
        std::uint8_t b = 0;
        DWORD got = 0;
        same = same && SetFilePointer(f, static_cast<LONG>(c.at), nullptr, FILE_BEGIN) == c.at && ReadFile(f, &b, 1, &got, nullptr) && got == 1 && b == c.was;
    }
    CloseHandle(f);
    return same ? all : std::vector<Change>{};
}

void apply(const std::vector<Change>& all, std::uint64_t from, void* bytes, std::size_t n) {
    for (const Change& c : all)
        if (c.at >= from && c.at - from < n) {
            std::uint8_t& b = static_cast<std::uint8_t*>(bytes)[c.at - from];
            if (b == c.was) b = c.now;
        }
}

}  // namespace table_changes
