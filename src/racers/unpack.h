#pragma once
// Reads the two kinds of archive the Hatsune Miku mods are published as: .zip (stored or deflate)
// and .rar (RAR 5, stored or compressed, not solid, not encrypted, one volume).

#include "racers/archives.h"

#include <functional>
#include <memory>
#include <string>
#include <vector>

namespace tl::racers {

struct PackedFile {
    std::string name;  // with forward slashes, as stored
    u64 at = 0;        // where its data starts in the archive
    u64 packed = 0, size = 0;
    u32 crc = 0;
    int method = 0;  // zip: 0 or 8. rar: 0 to 5
    bool readable = false;
};

// The files in the archive, folders left out. False if it isn't a whole archive of that kind.
bool listZip(const File& f, std::vector<PackedFile>& out);
bool listRar(const File& f, std::vector<PackedFile>& out);

// A block from malloc, so running out of memory can be reported (the build has no exceptions).
struct Buffer {
    std::unique_ptr<u8, void (*)(void*)> p{nullptr, std::free};
    std::size_t n = 0;
    bool alloc(std::size_t size);
    const u8* data() const { return p.get(); }
    u8* data() { return p.get(); }
};

// Unpacks one file and checks its CRC-32. `step` gets 0..1 and returns false to stop.
using UnpackStep = std::function<bool(float)>;
bool unpackZip(const File& f, const PackedFile& e, Buffer& out);
bool unpackRar(const File& f, const PackedFile& e, Buffer& out, const UnpackStep& step = {});

// A zlib stream of known unpacked size.
bool inflateZlib(const u8* in, std::size_t n, std::size_t size, Buffer& out);

u32 crc32(const u8* p, std::size_t n, u32 crc = 0);

} // namespace tl::racers
