#include "app/fix_install.h"

#include "assets/embedded.h"
#include "platform/log.h"
#include "platform/win.h"

#include <windows.h>

#include <iterator>
#include <string_view>
#include <vector>

namespace tl::fix {

namespace {

constexpr const char* kCantWrite = "The game folder can't be written to.";
constexpr const char* kMissing = "This build lacks the patch.";

struct File {
    const wchar_t* name;  // beside the game
    const char* asset;    // in the exe
    bool keepUser;        // once there, the user's copy stays (the settings)
};

// In install order. The loader comes last, since it's what makes the game load the rest.
constexpr File kFiles[] = {
    {L"TransformedFix.ini", "fix/TransformedFix.ini", true},
    {L"TransformedFix.txt", "fix/TransformedFix.txt", false},
    {L"TransformedFix.asi", "fix/TransformedFix.asi", false},
    {L"d3d9.dll", "fix/d3d9.dll", false},
};
// Also removed: what the patch writes, and the licence from the fix's own zip.
constexpr const wchar_t* kExtra[] = {L"TransformedFix.log", L"TransformedFix-LICENSE.txt"};

std::wstring at(const std::wstring& dir, const wchar_t* name) { return dir + L"\\" + name; }

// Every build of the fix's loader reads TransformedFix.ini, and no other d3d9.dll names it.
// Another loader (one that also loads .asi files, say) is never replaced or removed.
bool loaderIsOurs(const std::wstring& dir) {
    std::string dll;
    if (!win::readFile(at(dir, L"d3d9.dll"), dll))
        return false;
    std::string mark;
    for (const char ch : std::string_view("TransformedFix.ini")) {
        mark += ch;
        mark += '\0';
    }
    return dll.find(mark) != std::string::npos;
}

struct Undo {
    std::wstring path;
    bool had;
    std::string old;
};

// Writes every file that's missing or out of date. With `undo`, notes what it replaced.
std::string writeFiles(const std::wstring& dir, bool replaceLoader, std::vector<Undo>* undo) {
    for (const File& f : kFiles) {
        if (!replaceLoader && std::wstring_view(f.name) == L"d3d9.dll")
            continue;
        const std::wstring path = at(dir, f.name);
        std::string old;
        const bool had = win::readFile(path, old);
        if (had && f.keepUser)
            continue;
        const std::string data = unpackAsset(f.asset);
        if (data.empty())
            return kMissing;
        if (had && old == data)
            continue;
        log::write("fix: writing %s", win::u8(f.name).c_str());
        if (undo)
            undo->push_back({path, had, std::move(old)});
        if (!win::writeFileAtomic(path, data))
            return kCantWrite;
    }
    return {};
}

} // namespace

FixStatus fixStatus(const std::wstring& dir) {
    FixStatus s;
    const bool loader = win::fileExists(at(dir, L"d3d9.dll"));
    // With the patch present, any loader beside it loads it.
    s.installed = loader && win::fileExists(at(dir, L"TransformedFix.asi"));
    s.blocked = !s.installed && loader && !loaderIsOurs(dir);
    return s;
}

std::string installFix(const std::wstring& dir) {
    if (fixStatus(dir).blocked)
        return "Another program's d3d9.dll is beside the game.";
    std::vector<Undo> undo;
    const std::string error = writeFiles(dir, true, &undo);
    if (!error.empty()) {
        for (auto it = undo.rbegin(); it != undo.rend(); ++it) {
            if (it->had)
                win::writeFileAtomic(it->path, it->old);
            else
                DeleteFileW(it->path.c_str());
        }
    }
    return error;
}

std::string updateFix(const std::wstring& dir) {
    if (!fixStatus(dir).installed)
        return {};
    return writeFiles(dir, loaderIsOurs(dir), nullptr);
}

std::string removeFix(const std::wstring& dir) {
    bool ok = true;
    auto remove = [&ok](const std::wstring& path) {
        if (win::fileExists(path) && !DeleteFileW(path.c_str()))
            ok = false;
    };
    // The loader first, so a fix that's half removed is never loaded.
    const bool ours = loaderIsOurs(dir);
    for (auto it = std::rbegin(kFiles); it != std::rend(kFiles); ++it)
        if (ours || std::wstring_view(it->name) != L"d3d9.dll")
            remove(at(dir, it->name));
    for (const wchar_t* name : kExtra)
        remove(at(dir, name));
    return ok ? std::string() : "Some files couldn't be removed. Is the game running?";
}

} // namespace tl::fix
