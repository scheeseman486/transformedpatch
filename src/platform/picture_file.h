#pragma once
// Reads a picture file, such as Steam's button glyphs, with Windows' own GDI+. Built into both the launcher and the fix.

#include <cstdint>
#include <string>
#include <vector>

namespace tl {

struct PictureFile {
    int w = 0, h = 0;
    std::vector<std::uint8_t> bgra;  // rows from the top, 4 bytes a pixel, not premultiplied
};
// Empty (w 0) if it can't be read. `path` is UTF-8.
PictureFile readPicture(const std::string& path);

} // namespace tl
