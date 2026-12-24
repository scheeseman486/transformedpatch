#include "racers/install.h"

#include "assets/embedded.h"
#include "platform/paths.h"
#include "platform/win.h"
#include "racers/convert.h"
#include "racers/miku.h"

#include <windows.h>

#include <algorithm>

namespace tl::racers {

namespace {

// Console paths of the six packages; installed under Data\ in lower case.
const char* const kPackages[] = {
    "characters/Avatar/Avatar", "localcharacters/Avatar/Avatar", "fecharacters/Avatar_Fe/Avatar_Fe",
    "characters/Mii/Mii",       "localcharacters/Mii/Mii",       "fecharacters/Mii_Fe/Mii_Fe",
};
const char* const kHalves[] = {".cpu", ".gpu"};
constexpr int kFiles = 12;

std::wstring backslashes(std::wstring s) {
    std::replace(s.begin(), s.end(), L'/', L'\\');
    return s;
}
std::wstring installedPath(const std::wstring& gameDir, int i) {
    return gameDir + L"\\Data\\" + backslashes(win::wide(lower(kPackages[i / 2]))) + win::wide(kHalves[i % 2]) + L".spc";
}
std::wstring gridPath(const std::wstring& gameDir) { return gameDir + L"\\gridext.asi"; }
std::wstring stagingDir(const std::wstring& gameDir) { return gameDir + L"\\Data\\.racers-import"; }

constexpr const char* kCantWrite = "The game folder can't be written to.";
constexpr const char* kWrongGame = "This copy of the game isn't supported.";

// --- the racer table -------------------------------------------------------------------------

struct RacerTable {
    GameKeys keys;
    std::wstring archive;  // Data\GameData.M00
    u32 offset = 0, size = 0;
    std::string file;      // the whole archive, when read for writing
    Bytes plain;
    // The fields to switch, by Who. Avatar and Mii: available and unlocked, each. Miku's entry
    // (Charmy Bee) is unlocked in the stock table; only its availability changes.
    std::vector<std::size_t> value[2];
    bool on(Who who) const {
        bool bad = false;
        const Data d(plain, &bad);
        for (std::size_t v : value[static_cast<int>(who)])
            if (d.le32(v) != 1)
                return false;
        return !bad;
    }
    // Any of the fields is set.
    bool any(Who who) const {
        bool bad = false;
        const Data d(plain, &bad);
        for (std::size_t v : value[static_cast<int>(who)])
            if (d.le32(v) != 0)
                return true;
        return bad;
    }
};
constexpr Who other(Who who) { return who == Who::Miku ? Who::AvatarMii : Who::Miku; }

std::string readTable(const std::wstring& gameDir, RacerTable& t, bool whole) {
    if (!readGameKeys(gameDir + L"\\" + kGameExeName, t.keys))
        return kWrongGame;
    std::string raw;
    if (!win::readFile(gameDir + L"\\Data\\GameData.toc", raw))
        return "The game's files can't be read.";
    Index idx;
    if (!addToc(idx, Bytes(raw.begin(), raw.end()), t.keys, false, "GameData.M%02d"))
        return kWrongGame;
    const Index::Entry* e = idx.find("gamedata/racers.zat");
    if (!e)
        return kWrongGame;
    t.archive = gameDir + L"\\Data\\" + win::wide(idx.archives[static_cast<std::size_t>(e->archive)]);
    t.offset = e->offset;
    t.size = e->size;
    Bytes enc(e->size);
    if (whole) {
        if (!win::readFile(t.archive, t.file) || t.file.size() < static_cast<u64>(t.offset) + t.size)
            return "The game's files can't be read.";
        std::memcpy(enc.data(), t.file.data() + t.offset, t.size);
    } else {
        File f;
        if (!f.open(t.archive) || !f.read(t.offset, enc.data(), enc.size()))
            return "The game's files can't be read.";
    }
    t.plain = zatDecode(enc.data(), enc.size(), t.keys.zat);
    if (zatEncode(t.plain, t.keys.zat) != enc)
        return kWrongGame;
    bool bad = false;
    const Data d(t.plain, &bad);
    const u32 count = d.le32(0x64);
    const u32 names[3] = {jenkins("avatar"), jenkins("mii"), jenkins("charmybee")};
    const u32 hAvail = jenkins("AvailableOnPc"), hUnlocked = jenkins("Unlocked");
    int found = 0;
    for (auto& v : t.value)
        v.clear();
    for (u32 i = 0; i < count && i < 4096 && !bad; ++i) {
        const u32 r = d.le32(0x68 + 4 * static_cast<std::size_t>(i));
        for (int k = 0; k < 3; ++k)
            if (d.le32(static_cast<std::size_t>(r) + 4) == names[k]) {
                if (d.le32(static_cast<std::size_t>(r) + 1032) != hAvail ||
                    d.le32(static_cast<std::size_t>(r) + 1476) != hUnlocked)
                    return kWrongGame;
                auto& v = t.value[static_cast<int>(k == 2 ? Who::Miku : Who::AvatarMii)];
                v.push_back(static_cast<std::size_t>(r) + 1040);
                if (k != 2)
                    v.push_back(static_cast<std::size_t>(r) + 1484);
                d.le32(static_cast<std::size_t>(r) + 1484);  // in range
                found |= 1 << k;
            }
    }
    if (bad || found != 7)
        return kWrongGame;
    return "";
}

// Writes them on or off into the archive, as a whole new file.
std::string writeTable(RacerTable& t, Who who, bool on) {
    for (std::size_t v : t.value[static_cast<int>(who)])
        put32(t.plain, v, on ? 1 : 0);
    const Bytes enc = zatEncode(t.plain, t.keys.zat);
    std::string file = t.file;
    std::memcpy(file.data() + t.offset, enc.data(), enc.size());
    if (!win::writeFileAtomic(t.archive, file))
        return kCantWrite;
    t.file = std::move(file);
    return "";
}

// --- files -----------------------------------------------------------------------------------

std::string_view view(const Bytes& b) { return {reinterpret_cast<const char*>(b.data()), b.size()}; }

// Deletes a folder of ours and everything in it.
void removeTree(const std::wstring& dir) {
    WIN32_FIND_DATAW fd;
    HANDLE h = FindFirstFileW((dir + L"\\*").c_str(), &fd);
    if (h != INVALID_HANDLE_VALUE) {
        do {
            const std::wstring n = fd.cFileName;
            if (n == L"." || n == L"..")
                continue;
            const std::wstring p = dir + L"\\" + n;
            if (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) {
                removeTree(p);
            } else {
                SetFileAttributesW(p.c_str(), FILE_ATTRIBUTE_NORMAL);
                DeleteFileW(p.c_str());
            }
        } while (FindNextFileW(h, &fd));
        FindClose(h);
    }
    RemoveDirectoryW(dir.c_str());
}

// Creates the folders above `file` that are missing; `made` gets them, outermost first.
bool makeParents(const std::wstring& root, const std::wstring& file, std::vector<std::wstring>& made) {
    for (std::size_t i = root.size() + 1; i < file.size(); ++i)
        if (file[i] == L'\\') {
            const std::wstring d = file.substr(0, i);
            if (win::dirExists(d))
                continue;
            if (!CreateDirectoryW(d.c_str(), nullptr))
                return false;
            made.push_back(d);
        }
    return true;
}

// What the install changed, to put back on cancel or failure.
struct Journal {
    struct Moved {
        std::wstring target, backup;  // backup empty: nothing was there before
    };
    std::vector<Moved> files;
    std::vector<std::wstring> dirs;
    bool gridWritten = false, gridHad = false;
    std::string gridOld;
    bool tableWritten = false;
    std::string tableOld;
};

void undo(const std::wstring& gameDir, const RacerTable& t, Journal& j) {
    if (j.tableWritten)
        win::writeFileAtomic(t.archive, j.tableOld);
    if (j.gridWritten) {
        if (j.gridHad)
            win::writeFileAtomic(gridPath(gameDir), j.gridOld);
        else
            DeleteFileW(gridPath(gameDir).c_str());
    }
    for (auto it = j.files.rbegin(); it != j.files.rend(); ++it) {
        DeleteFileW(it->target.c_str());
        if (!it->backup.empty())
            MoveFileExW(it->backup.c_str(), it->target.c_str(), MOVEFILE_REPLACE_EXISTING);
    }
    for (auto it = j.dirs.rbegin(); it != j.dirs.rend(); ++it)
        RemoveDirectoryW(it->c_str());
    j = Journal{};
}

std::wstring stagedPath(const std::wstring& staging, int i) { return staging + L"\\" + std::to_wstring(i) + L".spc"; }

struct NewFile {
    std::wstring target, staged;
};

std::string commit(const std::wstring& gameDir, Who who, const std::vector<NewFile>& files, const std::string& plugin,
                   RacerTable& t, Journal& j) {
    const std::wstring staging = stagingDir(gameDir);
    for (std::size_t i = 0; i < files.size(); ++i) {
        const std::wstring& target = files[i].target;
        if (!makeParents(gameDir + L"\\Data", target, j.dirs))
            return kCantWrite;
        Journal::Moved m{target, {}};
        if (win::fileExists(target)) {
            m.backup = staging + L"\\" + std::to_wstring(i) + L".old";
            if (!MoveFileExW(target.c_str(), m.backup.c_str(), MOVEFILE_REPLACE_EXISTING))
                return kCantWrite;
        }
        j.files.push_back(m);
        if (!MoveFileExW(files[i].staged.c_str(), target.c_str(), MOVEFILE_REPLACE_EXISTING))
            return kCantWrite;
    }
    j.gridHad = win::readFile(gridPath(gameDir), j.gridOld);
    if (!j.gridHad || j.gridOld != plugin) {
        j.gridWritten = true;
        if (!win::writeFileAtomic(gridPath(gameDir), plugin))
            return kCantWrite;
    }
    if (!t.on(who)) {
        j.tableOld = t.file;
        j.tableWritten = true;
        if (std::string e = writeTable(t, who, true); !e.empty())
            return e;
    }
    return "";
}

// Moves the staged files in and turns the racers on; cancelled or failed, everything goes back.
// Leaves no staging folder.
std::string finish(const std::wstring& gameDir, Who who, const std::vector<NewFile>& files, const std::string& plugin,
                   RacerTable& t, ImportProgress& progress) {
    Journal j;
    std::string e = commit(gameDir, who, files, plugin, t, j);
    if (e.empty() && progress.cancel.load())
        e = kCancelled;  // a cancel during the last step still puts everything back
    if (!e.empty())
        undo(gameDir, t, j);
    removeTree(stagingDir(gameDir));
    if (e.empty())
        progress.set(1.f);
    return e;
}

// The disc has every package the import reads.
bool hasRacers(const Disc& disc) {
    for (const char* q : kPackages)
        for (const char* h : kHalves)
            if (!disc.has(lower(q) + h + ".sxb"))
                return false;
    return true;
}

} // namespace

std::wstring findDiscImage(const std::wstring& gameDir) {
    GameKeys keys;
    if (!readGameKeys(gameDir + L"\\" + kGameExeName, keys))
        return L"";
    std::vector<std::wstring> names;
    WIN32_FIND_DATAW fd;
    HANDLE h = FindFirstFileW((gameDir + L"\\*.iso").c_str(), &fd);
    if (h == INVALID_HANDLE_VALUE)
        return L"";
    do {
        // The pattern also matches longer extensions through short names.
        const std::size_t n = wcslen(fd.cFileName);
        if (!(fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) && n > 4 && !_wcsicmp(fd.cFileName + n - 4, L".iso"))
            names.push_back(fd.cFileName);
    } while (FindNextFileW(h, &fd));
    FindClose(h);
    std::sort(names.begin(), names.end());
    for (const std::wstring& n : names) {
        const std::wstring path = gameDir + L"\\" + n;
        Disc disc;
        if (disc.open(path, keys).empty() && hasRacers(disc))
            return path;
    }
    return L"";
}

RacerStatus racerStatus(const std::wstring& gameDir, Who who) {
    RacerStatus s;
    s.installed = true;
    if (who == Who::Miku) {
        for (const std::wstring& f : mikuInstalledFiles())
            s.installed = s.installed && win::fileExists(gameDir + L"\\Data\\" + f);
    } else {
        for (int i = 0; i < kFiles; ++i)
            s.installed = s.installed && win::fileExists(installedPath(gameDir, i));
    }
    RacerTable t;
    s.enabled = readTable(gameDir, t, false).empty() && t.on(who);
    return s;
}

std::string setRacersEnabled(const std::wstring& gameDir, Who who, bool on) {
    RacerTable t;
    if (std::string e = readTable(gameDir, t, true); !e.empty())
        return e;
    const std::wstring grid = gridPath(gameDir);
    if (on) {
        // The grid plugin first, so the game never lists more racers than its grid shows.
        const std::string plugin = unpackAsset("gridext.asi");
        if (plugin.empty())
            return "This build lacks the character grid plugin.";
        std::string old;
        const bool had = win::readFile(grid, old);
        const bool write = !had || old != plugin;
        if (write && !win::writeFileAtomic(grid, plugin))
            return kCantWrite;
        if (!t.on(who)) {
            if (std::string e = writeTable(t, who, true); !e.empty()) {
                if (write) {
                    if (had)
                        win::writeFileAtomic(grid, old);
                    else
                        DeleteFileW(grid.c_str());
                }
                return e;
            }
        }
        return "";
    }
    if (t.any(who))
        if (std::string e = writeTable(t, who, false); !e.empty())
            return e;
    if (!t.any(other(who)) && win::fileExists(grid) && !DeleteFileW(grid.c_str()))
        return kCantWrite;
    return "";
}

std::string importRacers(const std::wstring& gameDir, const std::wstring& image, ImportProgress& progress) {
    auto cancelled = [&] { return progress.cancel.load(); };
    progress.set(0.01f);
    GameKeys keys;
    if (!readGameKeys(gameDir + L"\\" + kGameExeName, keys))
        return kWrongGame;
    PcArchives pc;
    if (std::string e = pc.open(gameDir, keys); !e.empty())
        return e;
    Disc disc;
    if (std::string e = disc.open(image, keys); !e.empty())
        return e;
    if (!hasRacers(disc))
        return "This disc doesn't have the Avatar and Mii racers.";
    RacerTable table;
    if (std::string e = readTable(gameDir, table, true); !e.empty())
        return e;
    const std::string plugin = unpackAsset("gridext.asi");
    if (plugin.empty())
        return "This build lacks the character grid plugin.";
    if (cancelled())
        return kCancelled;
    progress.set(0.03f);

    // Convert into a folder of our own under Data\, on the same drive as the targets.
    const std::wstring staging = stagingDir(gameDir);
    removeTree(staging);
    if (!CreateDirectoryW(staging.c_str(), nullptr))
        return kCantWrite;
    PcLibrary lib(pc);
    lib.onScan = [&](std::size_t n, std::size_t) {
        // Reading the PC game's shaders: about 70 of its packages.
        progress.set(0.03f + 0.35f * static_cast<float>(std::min<std::size_t>(n, 70)) / 70.f);
        return !cancelled();
    };
    const ReadPackage read = [&](const std::string& q, Bytes& c, Bytes& g) {
        const std::string l = lower(q);
        return disc.read(l + ".cpu.sxb", c) && disc.read(l + ".gpu.sxb", g);
    };
    constexpr float kFrom = 0.38f, kEach = (0.95f - kFrom) / 6;
    for (int i = 0; i < 6; ++i) {
        const float base = kFrom + kEach * static_cast<float>(i);
        Ctx c;
        Bytes cpu, gpu;
        const bool ok = convertPackage(c, kPackages[i], read, lib, cpu, gpu, [&](float f) {
            progress.set(base + kEach * f);
            return !cancelled();
        });
        if (cancelled()) {
            removeTree(staging);
            return kCancelled;
        }
        if (!ok) {
            removeTree(staging);
            return "The racers couldn't be converted (" + (c.err.empty() ? std::string("damaged data") : c.err) + ").";
        }
        if (!win::writeFileAtomic(stagedPath(staging, 2 * i), view(cpu)) ||
            !win::writeFileAtomic(stagedPath(staging, 2 * i + 1), view(gpu))) {
            removeTree(staging);
            return kCantWrite;
        }
    }
    if (cancelled()) {
        removeTree(staging);
        return kCancelled;
    }

    std::vector<NewFile> files;
    for (int i = 0; i < kFiles; ++i)
        files.push_back({installedPath(gameDir, i), stagedPath(staging, i)});
    return finish(gameDir, Who::AvatarMii, files, plugin, table, progress);
}

std::string installMiku(const std::wstring& gameDir, ImportProgress& progress, const std::wstring& model, const std::wstring& voice) {
    auto cancelled = [&] { return progress.cancel.load(); };
    RacerTable table;
    if (std::string e = readTable(gameDir, table, true); !e.empty())
        return e;
    const std::string plugin = unpackAsset("gridext.asi");
    if (plugin.empty())
        return "This build lacks the character grid plugin.";

    const std::wstring staging = stagingDir(gameDir);
    removeTree(staging);
    if (!CreateDirectoryW(staging.c_str(), nullptr))
        return kCantWrite;
    auto stop = [&](const std::string& e) {
        removeTree(staging);
        return cancelled() ? std::string(kCancelled) : e;
    };
    // The downloads, plus as much again for what they turn into.
    ULARGE_INTEGER room;
    if (GetDiskFreeSpaceExW(staging.c_str(), &room, nullptr, nullptr) && room.QuadPart < (400ull << 20))
        return stop("The game's drive needs 400 MB free.");

    // Both downloads are three quarters of the bar, whatever the connection. Checking the user's
    // own copies is quick.
    std::wstring files[2] = {model, voice};
    const bool own = !model.empty() || !voice.empty();
    const float got = own ? 0.15f : 0.75f;
    const DownloadSpec* const specs[2] = {&kMikuModel, &kMikuVoice};
    const double total = static_cast<double>(kMikuModel.size + kMikuVoice.size);
    u64 before = 0;
    progress.downloading = !own;
    for (int i = 0; i < 2; ++i) {
        const auto step = [&](u64 n) {
            progress.set(got * static_cast<float>(static_cast<double>(before + n) / total));
            return !cancelled();
        };
        if (own) {
            const std::string name = i ? "The audio file" : "The model file";
            File f;
            if (!f.open(files[i]))
                return stop(name + " can't be opened.");
            if (f.size() != specs[i]->size || sha256File(files[i], step) != specs[i]->sha256)
                return stop(name + " isn't the right one, or its download isn't complete.");
        } else {
            files[i] = staging + (i ? L"\\voice.rar" : L"\\model.zip");
            DownloadResult r = download(*specs[i], files[i], step);
            if (r == DownloadResult::NoConnection && !cancelled())
                r = download(*specs[i], files[i], step);  // once more: connections break off
            switch (r) {
            case DownloadResult::Ok: break;
            case DownloadResult::Cancelled: return stop(kCancelled);
            case DownloadResult::NoConnection:
                return stop(progress.done.load() > 0 ? "The download from GameBanana broke off." : "GameBanana can't be reached.");
            case DownloadResult::Refused: return stop("GameBanana didn't offer the download.");
            case DownloadResult::Changed: return stop("The mod on GameBanana has changed. This version can't install it.");
            case DownloadResult::CantWrite: return stop(kCantWrite);
            }
        }
        before += specs[i]->size;
    }
    progress.downloading = false;

    std::vector<MikuFile> converted;
    const std::string e = convertMiku(gameDir, files[0], files[1], staging, converted, [&](float f) {
        progress.set(got + (0.97f - got) * f);
        return !cancelled();
    });
    if (!e.empty() || cancelled())
        return stop(e);
    std::vector<NewFile> put;
    for (const MikuFile& f : converted)
        put.push_back({gameDir + L"\\Data\\" + f.path, f.from});
    return finish(gameDir, Who::Miku, put, plugin, table, progress);
}

} // namespace tl::racers
