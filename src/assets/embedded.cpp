#include "assets/embedded.h"

#include <ft2build.h>
#include FT_FREETYPE_H
#include <freetype/ftgzip.h>
#include <freetype/ftsystem.h>

#include <cstdlib>
#include <cstring>

namespace tl {

namespace {

void* ftAlloc(FT_Memory, long size) { return std::malloc(static_cast<std::size_t>(size)); }
void ftFree(FT_Memory, void* block) { std::free(block); }
void* ftRealloc(FT_Memory, long, long newSize, void* block) {
    return std::realloc(block, static_cast<std::size_t>(newSize));
}

} // namespace

std::string unpackAsset(std::string_view name) {
    for (unsigned i = 0; i < kEmbeddedAssetCount; ++i) {
        const EmbeddedAsset& a = kEmbeddedAssets[i];
        if (name != a.name)
            continue;
        // FreeType carries a copy of zlib's inflate for compressed fonts; it serves here too.
        FT_MemoryRec_ memory{nullptr, ftAlloc, ftFree, ftRealloc};
        std::string out(a.rawSize, '\0');
        FT_ULong len = a.rawSize;
        if (FT_Gzip_Uncompress(&memory, reinterpret_cast<FT_Byte*>(out.data()), &len, a.data, a.size) != 0 ||
            len != a.rawSize)
            return {};
        return out;
    }
    return {};
}

std::vector<std::pair<std::string, std::string>> licenseTexts() {
    std::vector<std::pair<std::string, std::string>> out;
    const std::string all = unpackAsset("licenses");
    std::size_t pos = 0;
    while (pos < all.size()) {
        const std::size_t nameEnd = all.find('\0', pos);
        const std::size_t textEnd = all.find('\0', nameEnd + 1);
        if (nameEnd == std::string::npos || textEnd == std::string::npos)
            break;
        out.emplace_back(all.substr(pos, nameEnd - pos), all.substr(nameEnd + 1, textEnd - nameEnd - 1));
        pos = textEnd + 1;
    }
    return out;
}

} // namespace tl
