#include "app/fix_install.h"

#include "assets/embedded.h"
#include "platform/log.h"
#include "platform/paths.h"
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
    const wchar_t* name;  // relative to the game's folder
    const char* asset;    // in the exe
    bool keepUser;        // once there, the user's copy stays (the settings)
    bool optional;        // a build without it leaves it alone
};

// In install order. The loader comes last, since it's what loads the rest.
constexpr File kFiles[] = {
    {L"TransformedFix.ini", "fix/TransformedFix.ini", true, false},
    {L"TransformedFix.txt", "fix/TransformedFix.txt", false, false},
    // Runs FSR and DLSS. The patch only works with the helper made with it.
    {L"upscalers\\TransformedUpscaler.exe", "fix/TransformedUpscaler.exe", false, true},
    {kPatchPlugin, "fix/TransformedFix.asi", false, false},
    {kPatchLoader, "fix/d3d9.dll", false, false},
};
constexpr const wchar_t* kDirs[] = {L"TransformedPatch", L"upscalers"};
// Older installs: the same loader beside the game, where the game loads it by itself.
constexpr const wchar_t* kOldLoader = L"d3d9.dll";
// What else up to 0.6 put beside the game. The names are the patch's own.
constexpr const wchar_t* kOldFiles[] = {L"TransformedFix.asi", L"gridext.asi", L"TransformedFix-LICENSE.txt"};

std::wstring at(const std::wstring& dir, const wchar_t* name) { return dir + L"\\" + name; }

// Every build of the fix's loader reads TransformedFix.ini, and no other d3d9.dll names it.
// Another program's d3d9.dll is never removed.
bool oldLoaderIsOurs(const std::wstring& dir) {
    std::string dll;
    if (!win::readFile(at(dir, kOldLoader), dll))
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

// Writes every file that's missing or out of date, and notes what it replaced.
std::string writeFiles(const std::wstring& dir, std::vector<Undo>& undo) {
    for (const File& f : kFiles) {
        const std::wstring path = at(dir, f.name);
        std::string old;
        const bool had = win::readFile(path, old);
        if (had && f.keepUser)
            continue;
        const std::string data = unpackAsset(f.asset);
        if (data.empty() && f.optional)
            continue;
        if (data.empty())
            return kMissing;
        if (had && old == data)
            continue;
        log::write("fix: writing %s", win::u8(f.name).c_str());
        undo.push_back({path, had, std::move(old)});
        if (!win::ensureDir(win::dirOf(path)) || !win::writeFileAtomic(path, data))
            return kCantWrite;
    }
    return {};
}

} // namespace

bool fixInstalled(const std::wstring& dir) {
    const bool loader = win::fileExists(at(dir, kPatchLoader)) || oldLoaderIsOurs(dir);
    return loader && (win::fileExists(at(dir, kPatchPlugin)) || win::fileExists(at(dir, kOldFiles[0])));
}

std::string removeOldLoader(const std::wstring& dir) {
    if (!oldLoaderIsOurs(dir))
        return {};
    log::write("fix: removing the old d3d9.dll loader");
    return DeleteFileW(at(dir, kOldLoader).c_str()) ? std::string() : kCantWrite;
}

std::string installFix(const std::wstring& dir) {
    std::vector<Undo> undo;
    std::string error = writeFiles(dir, undo);
    if (error.empty())
        error = removeOldLoader(dir);
    if (!error.empty()) {
        for (auto it = undo.rbegin(); it != undo.rend(); ++it) {
            if (it->had)
                win::writeFileAtomic(it->path, it->old);
            else
                DeleteFileW(it->path.c_str());
        }
        for (const wchar_t* d : kDirs)
            RemoveDirectoryW(at(dir, d).c_str());  // only if it's empty
        return error;
    }
    for (const wchar_t* f : kOldFiles)
        if (win::fileExists(at(dir, f))) {
            log::write("fix: removing the old %s", win::u8(f).c_str());
            DeleteFileW(at(dir, f).c_str());  // left there, the loader passes it over
        }
    return {};
}

} // namespace tl::fix
