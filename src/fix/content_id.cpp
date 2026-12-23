#include "fix/content_id.h"

#include <windows.h>
#include <wchar.h>
#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <vector>

namespace content_id {
namespace {

// Raise the number whenever two versions of the patch can no longer race each other.
constexpr char kVersion[] = "tp1";

struct Hash {
    std::uint64_t v = 14695981039346656037ull; // FNV-1a
    void add(const void* p, std::size_t n) {
        auto b = static_cast<const unsigned char*>(p);
        for (std::size_t i = 0; i < n; i++) v = (v ^ b[i]) * 1099511628211ull;
    }
    unsigned folded() const { return static_cast<unsigned>(v ^ (v >> 32)); }
};

// Names in one order and one case everywhere: folders list differently on Windows and Linux.
std::wstring lower(std::wstring s) {
    for (wchar_t& c : s)
        if (c >= L'A' && c <= L'Z') c += 32;
    return s;
}

struct Entry { std::wstring name; bool folder; };

bool list(const std::wstring& pattern, std::vector<Entry>& out) {
    WIN32_FIND_DATAW f;
    HANDLE h = FindFirstFileW(pattern.c_str(), &f);
    if (h == INVALID_HANDLE_VALUE) {
        const DWORD e = GetLastError();
        return e == ERROR_FILE_NOT_FOUND || e == ERROR_PATH_NOT_FOUND;
    }
    do {
        // Also skips what the system leaves in folders (desktop.ini, Thumbs.db) and unfinished imports.
        if (f.cFileName[0] == L'.' || (f.dwFileAttributes & (FILE_ATTRIBUTE_HIDDEN | FILE_ATTRIBUTE_SYSTEM))) continue;
        out.push_back({lower(f.cFileName), (f.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) != 0});
    } while (FindNextFileW(h, &f));
    const bool all = GetLastError() == ERROR_NO_MORE_FILES;
    FindClose(h);
    std::sort(out.begin(), out.end(), [](const Entry& a, const Entry& b) { return a.name < b.name; });
    return all;
}

void addName(Hash& h, const std::wstring& name) { h.add(name.c_str(), (name.size() + 1) * sizeof(wchar_t)); }

bool addFile(Hash& h, const std::wstring& path) {
    HANDLE f = CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr,
                           OPEN_EXISTING, FILE_FLAG_SEQUENTIAL_SCAN, nullptr);
    if (f == INVALID_HANDLE_VALUE) return false;
    std::vector<char> b(1 << 18);
    std::uint64_t size = 0;
    DWORD n = 0;
    bool ok;
    while ((ok = ReadFile(f, b.data(), static_cast<DWORD>(b.size()), &n, nullptr)) && n) h.add(b.data(), n), size += n;
    CloseHandle(f);
    h.add(&size, sizeof size); // so that no two files run into each other
    return ok;
}

bool addFolder(Hash& h, const std::wstring& dir, const std::wstring& name, unsigned& files, int depth = 0) {
    if (depth > 16) return false;
    std::vector<Entry> all;
    bool ok = list(dir + L"*", all);
    for (const Entry& e : all) {
        const std::wstring inner = name + L"\\" + e.name;
        if (e.folder) {
            ok &= addFolder(h, dir + e.name + L"\\", inner, files, depth + 1);
        } else {
            addName(h, inner);
            ok &= addFile(h, dir + e.name);
            files++;
        }
    }
    return ok;
}

} // namespace

Result compute(const std::wstring& gameDir) {
    Result r;
    Hash all;
    r.ok = true;
    char line[320];
    const auto note = [&](const wchar_t* what, unsigned id) {
        std::snprintf(line, sizeof line, "%s%.200ls %08x", r.parts.empty() ? "" : ", ", what, id);
        r.parts += line;
    };
    const std::wstring data = gameDir + L"Data\\";

    Hash tables;
    r.ok &= addFile(tables, data + L"GameData.toc");
    r.ok &= addFile(tables, data + L"GameData.M00");
    all.add(&tables.v, sizeof tables.v);
    note(L"tables", tables.folded());

    // Empty folders count as absent: the game comes with some.
    const auto folder = [&](const std::wstring& dir, const std::wstring& name) {
        Hash h;
        unsigned files = 0;
        r.ok &= addFolder(h, dir, name, files);
        if (!files) return;
        all.add(&h.v, sizeof h.v);
        note(name.c_str(), h.folded());
    };
    folder(data + L"gamedata\\", L"gamedata");
    folder(data + L"gamemodedata\\", L"gamemodedata");
    std::vector<Entry> levels, plugins;
    r.ok &= list(data + L"levels\\*", levels);
    for (const Entry& e : levels)
        if (e.folder) folder(data + L"levels\\" + e.name + L"\\", L"levels\\" + e.name);

    // By name only: a new build of the same plugin plays the same. The patch itself is in the tag already.
    r.ok &= list(gameDir + L"*.asi", plugins);
    for (const Entry& e : plugins) {
        if (e.folder || e.name == L"transformedfix.asi") continue;
        addName(all, e.name);
        r.parts += ", ";
        std::snprintf(line, sizeof line, "%.200ls", e.name.c_str());
        r.parts += line;
    }
    r.id = all.folded();
    return r;
}

std::string code(const Result& r) {
    char s[16];
    std::snprintf(s, sizeof s, "%s-%08x", kVersion, r.id);
    return s;
}

} // namespace content_id
