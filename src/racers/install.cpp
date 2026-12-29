#include "racers/install.h"

#include "assets/embedded.h"
#include "core/ini.h"
#include "fix/data_folder.h"
#include "fix/table_changes.h"
#include "platform/log.h"
#include "platform/paths.h"
#include "platform/win.h"
#include "racers/convert.h"
#include "racers/miku.h"

#include <windows.h>

#include <algorithm>

namespace tl::racers {

namespace {

// Console paths of the six packages; installed in the patch's data folder, in lower case.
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
using user_folder::Places;
std::wstring patchDir(const std::wstring& gameDir) { return gameDir + L"\\TransformedPatch"; }
std::wstring gridPath(const std::wstring& gameDir) { return patchDir(gameDir) + L"\\gridext.asi"; }
// An import's temporary files, up to 400 MB: in the game's folder, where OneDrive doesn't upload them.
std::wstring stagingDir(const std::wstring& gameDir) { return patchDir(gameDir) + L"\\.racers-import"; }

// Where a set's files go, relative to a Data folder.
std::vector<std::wstring> filesOf(Who who) {
    if (who == Who::Miku)
        return mikuInstalledFiles();
    std::vector<std::wstring> out;
    for (int i = 0; i < kFiles; ++i)
        out.push_back(backslashes(win::wide(lower(kPackages[i / 2]))) + win::wide(kHalves[i % 2]) + L".spc");
    return out;
}
constexpr Who kBoth[] = {Who::AvatarMii, Who::Miku};

constexpr const char* kCantWrite = "The game folder can't be written to.";
constexpr unsigned kRoomMB = 150;  // what the racers take in Documents, with some to spare
bool inGame(const std::wstring& gameDir, const Places& places) { return places.racers.starts_with(gameDir + L"\\"); }
const char* cantWrite(const std::wstring& gameDir, const Places& places) {
    return inGame(gameDir, places) ? kCantWrite : "The Documents folder can't be written to.";
}
constexpr const char* kWrongGame = "This copy of the game isn't supported.";

// --- the racer table -------------------------------------------------------------------------

struct RacerTable {
    GameKeys keys;
    std::wstring archive;  // Data\GameData.M00
    u32 offset = 0, size = 0;
    std::string file;      // the whole archive, when read for writing
    Bytes enc, plain;      // the table, as it is there and decoded
    // The fields to switch, by Who. Avatar and Mii: available and unlocked, each. Miku's entry
    // (Charmy Bee) is unlocked in the stock table; only its availability changes.
    std::vector<std::size_t> value[2];
    // As older versions switched them on: in the game's own file.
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
    t.enc = enc;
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

// Which sets are on: racers.ini, with the bytes that changes in the game's table. The fix changes them in
// memory as the game reads its file, which is never written to (fix/table_changes.h).
struct Switches {
    bool on[2] = {};
    bool any() const { return on[0] || on[1]; }
    bool& operator[](Who who) { return on[static_cast<int>(who)]; }
};
constexpr const char* kSwitchKeys[] = {"AvatarMii", "Miku"};

Switches readSwitches(const Places& places) {
    Switches s;
    std::string text;
    Ini ini;
    if (win::readFile(places.racers, text)) {
        ini.parse(text);
        for (const Who who : kBoth)
            s[who] = ini.getInt("Racers", kSwitchKeys[static_cast<int>(who)], 0) == 1;
    }
    return s;
}

// The file for these, from the game's table as shipped; "" for none.
std::string switchText(const RacerTable& t, Switches s) {
    if (!s.any())
        return "";
    Bytes plain = t.plain;
    std::string out = "; Written by Transformed Launcher: the added racers that are on, and what that changes in memory.\r\n[Racers]\r\n";
    for (const Who who : kBoth) {
        for (std::size_t v : t.value[static_cast<int>(who)])
            put32(plain, v, s[who] ? 1 : 0);
        out += std::string(kSwitchKeys[static_cast<int>(who)]) + (s[who] ? "=1\r\n" : "=0\r\n");
    }
    out += "[GameData.M00]\r\n";
    const Bytes enc = zatEncode(plain, t.keys.zat);
    for (std::size_t i = 0; i < enc.size(); ++i)
        if (enc[i] != t.enc[i])
            out += std::to_string(t.offset + i) + "=" + std::to_string(t.enc[i]) + "," + std::to_string(enc[i]) + "\r\n";
    return out;
}

// Puts the switches and the grid plugin that goes with them in place: `text` from switchText(), the plugin first, so the
// game never lists more racers than its grid shows.
bool writeIfChanged(const std::wstring& path, const std::string& data) {
    std::string old;
    return (win::readFile(path, old) && old == data) || win::writeFileAtomic(path, data);
}
std::string writeSwitches(const std::wstring& gameDir, const Places& places, const std::string& text) {
    if (text.empty())
        return !win::deleteFile(places.racers) ? cantWrite(gameDir, places) : !win::deleteFile(gridPath(gameDir)) ? kCantWrite : "";
    const std::string plugin = unpackAsset("gridext.asi");
    if (plugin.empty())
        return "This build lacks the character grid plugin.";
    if (!win::ensureDir(patchDir(gameDir)) || !writeIfChanged(gridPath(gameDir), plugin))
        return kCantWrite;
    return writeIfChanged(places.racers, text) ? "" : cantWrite(gameDir, places);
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
    bool switched = false;
    std::string switchesOld;
};

void undo(const std::wstring& gameDir, const Places& places, Journal& j) {
    if (j.switched)
        writeSwitches(gameDir, places, j.switchesOld);
    for (auto it = j.files.rbegin(); it != j.files.rend(); ++it) {
        DeleteFileW(it->target.c_str());
        if (!it->backup.empty())
            win::moveFile(it->backup, it->target);
    }
    for (auto it = j.dirs.rbegin(); it != j.dirs.rend(); ++it)
        RemoveDirectoryW(it->c_str());
    j = Journal{};
}

std::wstring stagedPath(const std::wstring& staging, int i) { return staging + L"\\" + std::to_wstring(i) + L".spc"; }

struct NewFile {
    std::wstring target, staged;
};

std::string commit(const std::wstring& gameDir, const Places& places, Who who, const std::vector<NewFile>& files, const RacerTable& t, Journal& j) {
    const std::wstring staging = stagingDir(gameDir), root = win::dirOf(places.racers);
    for (std::size_t i = 0; i < files.size(); ++i) {
        const std::wstring& target = files[i].target;
        if (!makeParents(root, target, j.dirs))
            return cantWrite(gameDir, places);
        Journal::Moved m{target, {}};
        if (win::fileExists(target)) {
            m.backup = staging + L"\\" + std::to_wstring(i) + L".old";
            if (!win::moveFile(target, m.backup))
                return cantWrite(gameDir, places);
        }
        j.files.push_back(m);
        if (!win::moveFile(files[i].staged, target))
            return cantWrite(gameDir, places);
    }
    Switches s = readSwitches(places);
    j.switchesOld = switchText(t, s);
    j.switched = true;
    s[who] = true;
    return writeSwitches(gameDir, places, switchText(t, s));
}

// Moves the staged files in and turns the racers on; cancelled or failed, everything goes back.
// Leaves no staging folder.
std::string finish(const std::wstring& gameDir, const Places& places, Who who, const std::vector<NewFile>& files, const RacerTable& t,
                   ImportProgress& progress) {
    Journal j;
    std::string e = commit(gameDir, places, who, files, t, j);
    if (e.empty() && progress.cancel.load())
        e = kCancelled;  // a cancel during the last step still puts everything back
    if (!e.empty())
        undo(gameDir, places, j);
    removeTree(stagingDir(gameDir));
    if (e.empty())
        progress.set(1.f);
    return e;
}

// Whether Documents has room for more racers: "" or an error.
std::string roomFor(const std::wstring& gameDir, const Places& places) {
    ULARGE_INTEGER room;
    if (!inGame(gameDir, places) &&
        GetDiskFreeSpaceExW(win::dirOf(places.racers).c_str(), &room, nullptr, nullptr) && room.QuadPart < (static_cast<unsigned long long>(kRoomMB) << 20))
        return "The Documents folder's drive needs " + std::to_string(kRoomMB) + " MB free.";
    return "";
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

RacerStatus racerStatus(const Paths& paths, Who who) {
    const Places places = paths.places();
    RacerStatus s;
    s.installed = true;
    for (const std::wstring& f : filesOf(who))
        s.installed = s.installed && win::fileExists(places.data + f);
    s.enabled = readSwitches(places)[who];
    return s;
}

std::string setRacersEnabled(const Paths& paths, Who who, bool on) {
    const Places places = paths.places();
    RacerTable t;
    if (std::string e = readTable(paths.gameDir, t, false); !e.empty())
        return e;
    Switches s = readSwitches(places);
    s[who] = on;
    return writeSwitches(paths.gameDir, places, switchText(t, s));
}

namespace {
// Adds the names of the files in one folder of `root`.
void addFilesIn(const std::wstring& root, const std::wstring& folder, std::vector<std::wstring>& out) {
    WIN32_FIND_DATAW f;
    HANDLE h = FindFirstFileW((root + L"\\" + folder + L"*").c_str(), &f);
    if (h == INVALID_HANDLE_VALUE)
        return;
    do {
        if (!(f.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY))
            out.push_back(folder + f.cFileName);
    } while (FindNextFileW(h, &f));
    FindClose(h);
}
} // namespace

std::string moveOldRacers(const Paths& paths) {
    const std::wstring& gameDir = paths.gameDir;
    const Places places = user_folder::inGameFolder(gameDir + L"\\");
    const std::wstring old = gameDir + L"\\Data";
    RacerTable t;
    if (!readTable(gameDir, t, true).empty())
        return "";  // not the game they were made for: there's nothing of ours in it
    Switches s = readSwitches(places);
    bool found = false;
    std::vector<std::wstring> made, dirs;
    for (const Who who : kBoth) {
        if (t.on(who)) {
            log::write("racers: %s were on in the game's own files", kSwitchKeys[static_cast<int>(who)]);
            s[who] = found = true;
        }
        std::vector<std::wstring> files = filesOf(who);
        // The sounds the mod replaced have numbers only it knows. Nothing else was ever in that folder.
        if (who == Who::Miku)
            addFilesIn(old, L"sound\\miku\\", files);
        for (const std::wstring& f : files) {
            const std::wstring from = old + L"\\" + f, to = places.data + f;
            for (std::size_t i = f.rfind(L'\\'); i != std::wstring::npos && i; i = f.rfind(L'\\', i - 1))
                dirs.push_back(old + L"\\" + f.substr(0, i));
            if (!win::fileExists(from))
                continue;
            found = true;
            SetFileAttributesW(from.c_str(), FILE_ATTRIBUTE_NORMAL);
            if (!win::ensureDir(patchDir(gameDir)) || !makeParents(patchDir(gameDir), to, made) ||
                !(win::fileExists(to) ? DeleteFileW(from.c_str()) : MoveFileExW(from.c_str(), to.c_str(), 0)))
                return kCantWrite;
        }
    }
    if (win::dirExists(old + L"\\.racers-import"))
        removeTree(old + L"\\.racers-import");  // an import that was cut off
    const bool changed = t.any(Who::AvatarMii) || t.any(Who::Miku);
    if (!found && !changed)
        return "";
    // The switches first, then the game's own table as it was shipped: cut off in between, the next start carries on.
    std::string file = std::move(t.file);
    for (const Who who : kBoth)
        for (std::size_t v : t.value[static_cast<int>(who)])
            put32(t.plain, v, 0);
    t.enc = zatEncode(t.plain, t.keys.zat);
    if (std::string e = writeSwitches(gameDir, places, switchText(t, s)); !e.empty())
        return e;
    if (changed) {
        std::memcpy(file.data() + t.offset, t.enc.data(), t.enc.size());
        if (!win::writeFileAtomic(t.archive, file))
            return kCantWrite;
    }
    // The folders they were in, where that leaves them empty: the innermost first.
    std::sort(dirs.begin(), dirs.end(), [](const std::wstring& a, const std::wstring& b) { return a.size() > b.size(); });
    dirs.erase(std::unique(dirs.begin(), dirs.end()), dirs.end());
    for (const std::wstring& d : dirs)
        RemoveDirectoryW(d.c_str());
    log::write("racers: moved out of the game's Data folder");
    return "";
}

std::string refreshRacers(const Paths& paths) {
    const std::wstring& gameDir = paths.gameDir;
    const Places places = paths.places();
    // Another launcher may be at it right now: then it isn't an hour old.
    WIN32_FILE_ATTRIBUTE_DATA staging{};
    if (GetFileAttributesExW(stagingDir(gameDir).c_str(), GetFileExInfoStandard, &staging)) {
        FILETIME now;
        GetSystemTimeAsFileTime(&now);
        const auto ticks = [](FILETIME t) { return static_cast<unsigned long long>(t.dwHighDateTime) << 32 | t.dwLowDateTime; };
        if (ticks(now) > ticks(staging.ftLastWriteTime) + 36000000000ull)
            removeTree(stagingDir(gameDir));
    }
    Switches s = readSwitches(places);
    if (!s.any())
        return win::fileExists(gridPath(gameDir)) || win::fileExists(places.racers) ? writeSwitches(gameDir, places, "") : "";
    for (const Who who : kBoth)
        if (s[who] && !racerStatus(paths, who).installed) {
            log::write("racers: %s files are missing, switched off", kSwitchKeys[static_cast<int>(who)]);
            s[who] = false;
        }
    RacerTable t;
    if (std::string e = readTable(gameDir, t, false); !e.empty())
        return e;
    return writeSwitches(gameDir, places, switchText(t, s));
}

std::string importRacers(const Paths& paths, const std::wstring& image, ImportProgress& progress) {
    const std::wstring& gameDir = paths.gameDir;
    const Places places = paths.places();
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
    if (std::string e = readTable(gameDir, table, false); !e.empty())
        return e;
    if (cancelled())
        return kCancelled;
    progress.set(0.03f);

    // Convert into a folder of our own.
    if (std::string e = roomFor(gameDir, places); !e.empty())
        return e;
    const std::wstring staging = stagingDir(gameDir);
    removeTree(staging);
    if (!win::ensureDir(patchDir(gameDir)) || !CreateDirectoryW(staging.c_str(), nullptr))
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
    const std::vector<std::wstring> names = filesOf(Who::AvatarMii);
    for (int i = 0; i < kFiles; ++i)
        files.push_back({places.data + names[static_cast<std::size_t>(i)], stagedPath(staging, i)});
    return finish(gameDir, places, Who::AvatarMii, files, table, progress);
}

std::string installMiku(const Paths& paths, ImportProgress& progress, const std::wstring& model, const std::wstring& voice) {
    const std::wstring& gameDir = paths.gameDir;
    const Places places = paths.places();
    auto cancelled = [&] { return progress.cancel.load(); };
    RacerTable table;
    if (std::string e = readTable(gameDir, table, false); !e.empty())
        return e;
    if (std::string e = roomFor(gameDir, places); !e.empty())
        return e;

    const std::wstring staging = stagingDir(gameDir);
    removeTree(staging);
    if (!win::ensureDir(patchDir(gameDir)) || !CreateDirectoryW(staging.c_str(), nullptr))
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
        put.push_back({places.data + f.path, f.from});
    return finish(gameDir, places, Who::Miku, put, table, progress);
}

} // namespace tl::racers
