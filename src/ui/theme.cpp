#include "ui/theme.h"

namespace tl::ui {

Color mix(Color a, Color b, float t) {
    auto ch = [&](int shift) {
        const float x = static_cast<float>((a.rgba >> shift) & 0xFF), y = static_cast<float>((b.rgba >> shift) & 0xFF);
        return static_cast<std::uint32_t>(x + (y - x) * t + 0.5f) << shift;
    };
    Color c;
    c.rgba = ch(24) | ch(16) | ch(8) | ch(0);
    return c;
}

Color darken(Color c, float factor) {
    auto ch = [&](int shift) {
        return static_cast<std::uint32_t>(static_cast<float>((c.rgba >> shift) & 0xFF) * factor + 0.5f) << shift;
    };
    Color out;
    out.rgba = ch(24) | ch(16) | ch(8) | (c.rgba & 0xFF);
    return out;
}

} // namespace tl::ui
