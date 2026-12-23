#pragma once

#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace tl {

// A file built into the exe as a zlib stream (tools/assets/embed.py).
struct EmbeddedAsset {
    const char* name;
    const unsigned char* data;
    unsigned size;
    unsigned rawSize;
};

extern const EmbeddedAsset kEmbeddedAssets[];
extern const unsigned kEmbeddedAssetCount;

// The unpacked bytes of an embedded asset; empty if there's no such asset.
std::string unpackAsset(std::string_view name);

// The licence texts, in display order: "Transformed Launcher" first.
std::vector<std::pair<std::string, std::string>> licenseTexts();

} // namespace tl
