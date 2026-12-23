#pragma once
// The game's archives: the user's Xbox 360 disc image (XDVDFS, big-endian indexes) and the
// PC game's own Data\*.toc. Both indexes use the scramble whose key is in the PC game exe;
// the launcher reads it from the user's copy and never carries it.

#include "racers/bytes.h"

#include <map>
#include <string>
#include <vector>

namespace tl::racers {

// A file read in pieces, with offsets past 4 GB (disc images are about 8 GB).
class File {
public:
    File() = default;
    File(const File&) = delete;
    File& operator=(const File&) = delete;
    ~File();
    bool open(const std::wstring& path);
    void close();
    bool isOpen() const { return h_ != nullptr; }
    u64 size() const { return size_; }
    bool read(u64 offset, void* dst, std::size_t n) const;

private:
    void* h_ = nullptr;
    u64 size_ = 0;
};

// The two keys, from the user's game exe.
struct GameKeys {
    u8 toc[1024];  // XOR key for .toc indexes (already nibble-swapped)
    u8 zat[16];    // .zat / .zml table key
};
// False if the exe is missing or isn't the Steam release the keys were found in.
bool readGameKeys(const std::wstring& exePath, GameKeys& out);

// .zat tables: halves swapped, key subtracted, bytes reversed (and back).
Bytes zatDecode(const u8* in, std::size_t n, const u8 (&key)[16]);
Bytes zatEncode(const Bytes& plain, const u8 (&key)[16]);

// Entries of a set of archives, by lowercased path ("characters/mii/mii.cpu.sxb").
struct Index {
    struct Entry {
        int archive = 0;  // into `archives`
        u32 offset = 0;
        u32 size = 0;
    };
    std::vector<std::string> archives;  // "data/gameassets.m00" (disc) or "GameAssets.M00" (PC)
    std::map<std::string, Entry> entries;
    const Entry* find(const std::string& lowerPath) const {
        auto it = entries.find(lowerPath);
        return it == entries.end() ? nullptr : &it->second;
    }
};

// Decodes one .toc into `idx`; an entry already there with the same path is replaced.
// The disc reader walks with a stack and the PC one recursively, as the original tools did.
// `archiveFormat` names archive n, e.g. "data/gameassets.m%02d".
bool addToc(Index& idx, const Bytes& raw, const GameKeys& keys, bool bigEndian, const char* archiveFormat);

// The Xbox 360 disc image (XDVDFS).
class Disc {
public:
    // "" on success, else a short message for the user.
    std::string open(const std::wstring& path, const GameKeys& keys);
    bool has(const std::string& lowerPath) const { return idx_.find(lowerPath) != nullptr; }
    // A file inside the disc's archives. False if missing or cut short.
    bool read(const std::string& lowerPath, Bytes& out) const;

private:
    struct IsoFile {
        u64 offset;
        u32 size;
    };
    std::string walk(u32 sector, u32 size, const std::string& prefix, int depth);
    bool readIso(const std::string& lowerName, u64 o, u64 k, Bytes& out) const;

    File f_;
    u64 base_ = 0;
    std::map<std::string, IsoFile> iso_;  // by lowercased path
    Index idx_;
};

// The PC game's archives under Data\.
class PcArchives {
public:
    // "" on success.
    std::string open(const std::wstring& gameDir, const GameKeys& keys);
    bool read(const std::string& lowerPath, Bytes& out) const;
    const Index& index() const { return idx_; }
    // Where an entry lives, for editing it in place.
    std::wstring archivePath(int archive) const;

private:
    std::wstring dataDir_;
    Index idx_;
};

std::string lower(std::string_view s);

} // namespace tl::racers
