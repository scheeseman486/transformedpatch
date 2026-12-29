#include "app/user_files.h"

#include "assets/embedded.h"
#include "platform/log.h"
#include "platform/win.h"

#include <algorithm>
#include <vector>

namespace tl {

namespace {

#ifndef FILE_ATTRIBUTE_PINNED
#define FILE_ATTRIBUTE_PINNED 0x80000
#endif

struct Tree {
    std::vector<std::wstring> files, dirs;  // relative; the folders outermost first
    bool linked = false;                    // through a link to somewhere else
};
void list(const std::wstring& root, const std::wstring& dir, Tree& out) {
    WIN32_FIND_DATAW f;
    const HANDLE h = FindFirstFileW((root + dir + L"*").c_str(), &f);
    if (h == INVALID_HANDLE_VALUE)
        return;
    do {
        const std::wstring name = f.cFileName;
        if (name == L"." || name == L"..")
            continue;
        if (!(f.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY)) {
            out.files.push_back(dir + name);
            continue;
        }
        out.linked = out.linked || (f.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT);
        out.dirs.push_back(dir + name);
        list(root, dir + name + L"\\", out);
    } while (FindNextFileW(h, &f));
    FindClose(h);
}

unsigned long long sizeOf(const std::wstring& path) {
    WIN32_FILE_ATTRIBUTE_DATA a{};
    return GetFileAttributesExW(path.c_str(), GetFileExInfoStandard, &a) ? static_cast<unsigned long long>(a.nFileSizeHigh) << 32 | a.nFileSizeLow : 0;
}

// Copies into one folder, and takes back what it made there: with `again`, also what an earlier try did.
class Copies {
public:
    Copies(std::wstring to, bool again) : to_(std::move(to)), again_(again) {}
    // `name` is relative to the folder. A file that's there already is replaced.
    bool copy(const std::wstring& from, const std::wstring& name) {
        for (std::size_t i = name.find(L'\\'); i != std::wstring::npos; i = name.find(L'\\', i + 1))
            if (const std::wstring d = to_ + name.substr(0, i); !win::dirExists(d)) {
                if (!win::ensureDir(d))
                    return false;
                dirs_.push_back(d);
            }
        const bool had = win::fileExists(to_ + name);
        if (!had || again_)
            files_.push_back(to_ + name);
        return (had && win::sameContent(from, to_ + name)) || win::copyChecked(from, to_ + name);
    }
    void made(const std::wstring& name) { files_.push_back(to_ + name); }
    void undo() {
        for (const std::wstring& f : files_)
            win::deleteFile(f);
        for (auto d = dirs_.rbegin(); d != dirs_.rend(); ++d)
            RemoveDirectoryW(d->c_str());
    }

private:
    std::wstring to_;
    bool again_;
    std::vector<std::wstring> files_, dirs_;
};

// One launcher at a time: a second one would take back files that the first already relies on.
struct Alone {
    HANDLE h = CreateMutexW(nullptr, FALSE, L"Local\\TransformedPatchUserFiles");
    DWORD got = h ? WaitForSingleObject(h, 120000) : WAIT_FAILED;
    bool ok() const { return got == WAIT_OBJECT_0 || got == WAIT_ABANDONED; }
    ~Alone() {
        if (ok())
            ReleaseMutex(h);
        if (h)
            CloseHandle(h);
    }
};

constexpr const wchar_t* kGameDxvkLog = L"ASN_App_PcDx9_Final_d3d9.log";

} // namespace

bool moveUserFiles(const Paths& p) {
    const std::wstring game = p.gameDir + L"\\", sart = p.sartDir + L"\\", user = p.userDir(), note = user + kUnfinishedMove;
    const user_folder::Places was = user_folder::inGameFolder(game), now = user_folder::inDocuments(user);
    const Alone alone;
    if (!alone.ok())
        return p.inDocuments();
    const bool settled = p.inDocuments(), again = win::fileExists(note);
    const auto refuse = [&](const char* what) {
        log::write("user files: %s (%lu); they stay where they were", what, static_cast<unsigned long>(GetLastError()));
        return false;
    };

    Tree data;
    if (const DWORD a = GetFileAttributesW(was.data.c_str()); a != INVALID_FILE_ATTRIBUTES)
        data.linked = a & FILE_ATTRIBUTE_REPARSE_POINT;
    list(was.data, L"", data);
    struct Small {
        std::wstring from;
        const wchar_t* name;
    };
    const Small small[] = {{was.racers, L"racers.ini"}, {was.oldIni, L"TransformedFix.old.ini"}, {sart + L"launcher.ini", L"launcher.ini"}, {was.ini, user_folder::kIni}};

    const ULONGLONG t0 = GetTickCount64();
    Copies copies(user, again);
    bool tookRacers = false;
    if (!settled) {
        if (!win::ensureDir(p.sartDir) || !win::ensureDir(user) || !win::ensureDir(now.logs) ||
            !win::writeFileAtomic(note, "Transformed Launcher is moving its files here from the game's folder. If this file stays, the move was cut "
                                        "off: the next start of the launcher does it again.\r\n"))
            return refuse("Documents\\SART can't be written to");
        const auto fail = [&](const char* what) {
            refuse(what);
            copies.undo();
            win::deleteFile(note);
            return false;
        };
        unsigned long long bytes = 0;
        for (const std::wstring& f : data.files)
            bytes += sizeOf(was.data + f);
        ULARGE_INTEGER room;
        if (GetDiskFreeSpaceExW(user.c_str(), &room, nullptr, nullptr) && room.QuadPart < bytes + (16u << 20))
            return fail("there's no room for them in Documents");
        for (const std::wstring& f : data.files)
            if (!copies.copy(was.data + f, L"Data\\" + f))
                return fail("the racers' files couldn't be copied to Documents");
        for (const Small& s : small)
            if (win::fileExists(s.from) ? !copies.copy(s.from, s.name) : again && !win::deleteFile(user + s.name))
                return fail("the settings couldn't be copied to Documents");
        // The patch's settings are always there: they show that the folder is in use.
        if (!win::fileExists(now.ini)) {
            copies.made(user_folder::kIni);
            if (!win::writeFileAtomic(now.ini, unpackAsset("fix/TransformedFix.ini")))
                return fail("the settings couldn't be written to Documents");
        }
        if (!win::deleteFile(note))
            return fail("the move couldn't be finished");
        if (!data.files.empty() || win::fileExists(was.ini))
            log::write("user files: moved to Documents\\SART\\TransformedPatch, with %u racers' files, %llu MB, in %llu ms",
                       static_cast<unsigned>(data.files.size()), bytes >> 20, GetTickCount64() - t0);
    } else {
        // An older version was started again after the move, or the last deleting was cut off.
        const auto take = [&] {
            for (const std::wstring& f : data.files)
                if (!win::fileExists(now.data + f)) {
                    tookRacers = true;
                    if (!copies.copy(was.data + f, L"Data\\" + f))
                        return false;
                }
            if (tookRacers && !win::fileExists(now.racers) && win::fileExists(was.racers) && !copies.copy(was.racers, L"racers.ini"))
                return false;
            return !win::fileExists(was.ini) || copies.copy(was.ini, L"TransformedFix.old.ini");
        };
        if (!take()) {
            log::write("user files: what's left in the game's folder couldn't be copied (%lu), and stays", static_cast<unsigned long>(GetLastError()));
            copies.undo();
            return true;
        }
    }
    // OneDrive often has Documents, and may take files off the disk that aren't used for a while. Not these.
    if (!win::isWine() && !data.files.empty())
        if (const std::wstring d = now.data.substr(0, now.data.size() - 1); GetFileAttributesW(d.c_str()) != INVALID_FILE_ATTRIBUTES)
            SetFileAttributesW(d.c_str(), GetFileAttributesW(d.c_str()) | FILE_ATTRIBUTE_PINNED);

    // What's left in the old places. The last logs go along, in case they are for a bug report.
    unsigned left = 0;
    const auto drop = [&](const std::wstring& path) {
        // Patient only until the first that won't go: there may be two hundred.
        left += left ? win::fileExists(path) && !DeleteFileW(path.c_str()) : !win::deleteFile(path);
    };
    const struct {
        std::wstring path;
        const wchar_t* name;
    } logs[] = {{sart + L"launcher.log", L"launcher"}, {game + L"TransformedFix.log", L"TransformedFix"}, {game + L"upscalers\\upscaler.log", L"upscaler"}};
    win::ensureDir(now.logs);
    for (const auto& l : logs) {
        const std::wstring to = now.logs + l.name + L".prev.log";
        if (win::fileExists(l.path) && !win::fileExists(to))
            win::moveFile(l.path, to);
        drop(l.path);
    }
    for (const std::wstring& f : {sart + L"launcher.prev.log", sart + L"launcher-report.txt", game + L"TransformedFix.prev.log", game + L"gridext.log"})
        drop(f);
    if (win::fileExists(game + L"dxvk\\d3d9.dll"))
        drop(game + kGameDxvkLog);
    for (const Small& s : small)
        drop(s.from);
    if (data.linked) {
        log::write("user files: the racers' files in the game's folder are links to another place, and stay");
        return true;
    }
    for (const std::wstring& f : data.files)
        drop(was.data + f);
    for (auto d = data.dirs.rbegin(); d != data.dirs.rend(); ++d)
        RemoveDirectoryW((was.data + *d).c_str());
    RemoveDirectoryW(was.data.c_str());
    if (left)
        log::write("user files: %u of the old ones couldn't be deleted; the next start tries again", left);
    return true;
}

} // namespace tl
