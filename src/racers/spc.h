#pragma once
// Racer packages: a .cpu half (a chain of 32-byte-headed chunks) and a .gpu half. Each
// resource chunk may be followed by a relocation chunk listing its pointers.

#include "racers/bytes.h"

#include <map>
#include <string_view>
#include <utility>
#include <vector>

namespace tl::racers {

// Block types.
inline constexpr u32 kTex = 0xc82d1d6, kShd = 0xe9b7a77, kCbd = 0xe905cf4, kBind = 0xf714e24, kMat = 0x109c979,
                     kSke = 0xb85a11, kMod = 0x31912ca, kAni = 0xa8f3129, kRel = 0xeb411b1;

struct Block {
    u32 h[8];   // type, version, chunk size, data size, GPU chunk size, GPU data size, 0, flag
    Data d;     // the chunk after its header, padding included
    u32 g = 0;  // where its GPU data starts in the .gpu half
    u32 o = 0;  // where the chunk starts in the .cpu half
    Data data() const { return d.sub(0, h[3]); }  // without padding
};

std::vector<Block> blocks(Data cpu, bool big);

using Relocs = std::map<u32, u32>;                     // offset -> kind
using RelocList = std::vector<std::pair<u32, u32>>;  // sorted
Relocs relmap(const std::vector<Block>& L, std::size_t k, bool big);
RelocList sorted(const Relocs& r);

// A PC package being written.
struct PackageOut {
    Bytes cpu, gpu;
    void add(u32 type, u32 flag, const Bytes& d, const Bytes& g, const RelocList& r);
};

// The game's string hash for table fields and names (Bob Jenkins' lookup2).
u32 jenkins(std::string_view s);

} // namespace tl::racers
