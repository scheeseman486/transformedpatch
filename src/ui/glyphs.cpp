#include "ui/glyphs.h"

#include "assets/embedded.h"
#include "platform/picture_file.h"
#include "ui/art.h"

#include <SDL3/SDL.h>

#include <algorithm>
#include <cmath>

namespace tl::ui {

namespace {

bool isNintendo(PadFamily f) { return f == PadFamily::Nintendo || f == PadFamily::NintendoSteam; }
bool isPlayStation(PadFamily f) { return f == PadFamily::PlayStation || f == PadFamily::PlayStation4; }

const char* pillText(Btn b, PadFamily f) {
    switch (f) {
    case PadFamily::Nintendo:
    case PadFamily::NintendoSteam:
        switch (b) {
        case Btn::LB: return "L";
        case Btn::RB: return "R";
        case Btn::LT: return "ZL";
        case Btn::RT: return "ZR";
        case Btn::View: return "\xE2\x88\x92";  // minus sign
        default: return "";
        }
    default:
        switch (b) {
        case Btn::LB: return "LB";
        case Btn::RB: return "RB";
        case Btn::LT: return "LT";
        case Btn::RT: return "RT";
        case Btn::View: return "VIEW";
        default: return "";
        }
    }
}

// A picture's file and its box's width for a height of 40 du. The art overhangs the box by
// kArtPad on every side, for its shadow.
struct Picture {
    const char* name;
    float width;
};
constexpr float kArtPad = 5;

Picture pictureOf(Btn b, PadFamily f) {
    switch (b) {
    case Btn::South: return {"cross", 40};
    case Btn::East: return {"circle", 40};
    case Btn::West: return {"square", 40};
    case Btn::North: return {"triangle", 40};
    case Btn::LB: return {"L1", 62};
    case Btn::RB: return {"R1", 62};
    case Btn::LT: return {"L2", 32};
    case Btn::RT: return {"R2", 32};
    case Btn::Menu: return {"options", 44};
    case Btn::View: return {f == PadFamily::PlayStation ? "create" : "share", 44};
    case Btn::LS: return {"LS", 40};
    case Btn::RS: return {"RS", 40};
    case Btn::Dpad: return {"dpad", 40};
    case Btn::DpadH: return {"dpad_lr", 40};
    case Btn::DpadV: return {"dpad_ud", 40};
    case Btn::DpadL: return {"dpad_left", 40};
    case Btn::DpadR: return {"dpad_right", 40};
    case Btn::DpadU: return {"dpad_up", 40};
    case Btn::DpadD: return {"dpad_down", 40};
    }
    return {"cross", 40};
}

bool isPill(Btn b) {
    switch (b) {
    case Btn::LB: case Btn::RB: case Btn::LT: case Btn::RT: case Btn::View: return true;
    default: return false;
    }
}

bool isDpad(Btn b) { return b >= Btn::Dpad; }

} // namespace

void GlyphImages::shutdown() {
    for (auto& [key, tex] : textures_)
        SDL_DestroyTexture(tex);
    textures_.clear();
}

void GlyphImages::beginFrame(float scale) {
    if (scale != scale_)
        shutdown();
    scale_ = scale;
}

SDL_Texture* GlyphImages::get(const char* name, int pxW, int pxH) {
    const auto [it, isNew] = textures_.try_emplace({name, pxH}, nullptr);
    if (!isNew)
        return it->second;
    std::string& webp = files_[name];
    if (webp.empty())
        webp = unpackAsset("glyphs/" + std::string(name) + ".webp");
    const std::string px = decodeWebp(webp, pxW, pxH);
    return it->second = px.empty() ? nullptr : premultipliedTexture(renderer_, pxW, pxH, px);
}

SDL_Texture* GlyphImages::fromFile(const std::string& path, int px) {
    const auto [it, isNew] = textures_.try_emplace({path, px}, nullptr);
    if (!isNew)
        return it->second;
    const PictureFile pic = readPicture(path);
    if (!pic.w || px < 1)
        return nullptr;
    // Each pixel is the average of what it covers, weighed by how solid that is.
    std::string out(static_cast<std::size_t>(px) * static_cast<std::size_t>(px) * 4, '\0');
    const float kx = static_cast<float>(pic.w) / static_cast<float>(px), ky = static_cast<float>(pic.h) / static_cast<float>(px);
    for (int y = 0; y < px; ++y)
        for (int x = 0; x < px; ++x) {
            const float x0 = static_cast<float>(x) * kx, x1 = x0 + kx, y0 = static_cast<float>(y) * ky, y1 = y0 + ky;
            float sum[4] = {}, area = 0;
            for (int j = static_cast<int>(y0); j < pic.h && static_cast<float>(j) < y1; ++j)
                for (int i = static_cast<int>(x0); i < pic.w && static_cast<float>(i) < x1; ++i) {
                    const float cover = (std::min(x1, static_cast<float>(i + 1)) - std::max(x0, static_cast<float>(i))) *
                                        (std::min(y1, static_cast<float>(j + 1)) - std::max(y0, static_cast<float>(j)));
                    const std::uint8_t* s = &pic.bgra[(static_cast<std::size_t>(j) * static_cast<std::size_t>(pic.w) + static_cast<std::size_t>(i)) * 4];
                    const float a = cover * s[3] / 255;
                    for (int k = 0; k < 3; ++k)
                        sum[k] += a * s[k];
                    sum[3] += a * 255;
                    area += cover;
                }
            char* d = &out[(static_cast<std::size_t>(y) * static_cast<std::size_t>(px) + static_cast<std::size_t>(x)) * 4];
            for (int k = 0; k < 4 && area > 0; ++k)
                d[k == 0 ? 2 : k == 2 ? 0 : k] = static_cast<char>(static_cast<std::uint8_t>(sum[k] / area + 0.5f));
        }
    return it->second = premultipliedTexture(renderer_, px, px, out);
}

float glyphWidth(const Painter& p, Btn b, PadFamily f, float height) {
    if (isPlayStation(f))
        return pictureOf(b, f).width * height / 40;
    if (!isPill(b))
        return height;
    const float k = height / 40;
    const float w = p.textWidth(Font::Bold, 15 * k, pillText(b, f), 0.04f) + 24 * k;
    return w < 52 * k ? 52 * k : w;
}

float drawKey(const Painter& p, const std::string& label, float x, float y, float h) {
    const float k = h / 40;
    // A lone symbol (an arrow key) reads at a larger size than a word.
    const bool symbol = !label.empty() && static_cast<unsigned char>(label[0]) >= 0x80;
    const float size = (symbol ? 22 : 15) * k;
    const float w = std::max(52 * k, p.textWidth(Font::Bold, size, label, 0.04f) + 24 * k);
    p.fill({x, y, w, h}, col::GlyphBg, 10 * k);
    p.textIn({x, y, w, h}, Font::Bold, size, col::GlyphInk, label, 0.5f, 0.04f);
    return w;
}

float drawSteamGlyph(const Painter& p, const std::string& path, float x, float y, float h) {
    const int px = std::max(1, static_cast<int>(std::lround(p.px(h))));
    if (p.glyphs())
        p.imageAt(p.glyphs()->fromFile(path, px), x, y, px, px);
    return h;
}

float drawGlyph(const Painter& p, Btn b, PadFamily f, float x, float y, float h) {
    const float k = h / 40;
    if (isPlayStation(f)) {
        const Picture pic = pictureOf(b, f);
        const int w = std::max(1, static_cast<int>(std::lround(p.px((pic.width + 2 * kArtPad) * k))));
        const int t = std::max(1, static_cast<int>(std::lround(p.px((40 + 2 * kArtPad) * k))));
        if (p.glyphs())
            p.imageAt(p.glyphs()->get(pic.name, w, t), x - kArtPad * k, y - kArtPad * k, w, t);
        return pic.width * k;
    }
    const Vec c{x + h / 2, y + h / 2};
    if (isPill(b)) {
        const float w = glyphWidth(p, b, f, h);
        p.fill({x, y, w, h}, col::GlyphBg, 10 * k);
        p.textIn({x, y, w, h}, Font::Bold, 15 * k, col::GlyphInk, pillText(b, f), 0.5f, 0.04f);
        return w;
    }
    p.circle(c, 20 * k, col::GlyphBg);
    auto at = [&](float gx, float gy) { return Vec{x + gx * k, y + gy * k}; };

    if (isDpad(b)) {
        const float dim = 0.3f;
        float up = 1, down = 1, left = 1, right = 1;
        switch (b) {
        case Btn::DpadH: up = down = dim; break;
        case Btn::DpadV: left = right = dim; break;
        case Btn::DpadL: up = down = right = dim; break;
        case Btn::DpadR: up = down = left = dim; break;
        case Btn::DpadU: down = left = right = dim; break;
        case Btn::DpadD: up = left = right = dim; break;
        default: break;
        }
        auto arm = [&](float gx, float gy, float gw, float gh, float a) {
            p.fill({x + gx * k, y + gy * k, gw * k, gh * k}, col::GlyphInk.alpha(a), 1.5f * k);
        };
        arm(16, 6, 8, 11, up);
        arm(16, 23, 8, 11, down);
        arm(6, 16, 11, 8, left);
        arm(23, 16, 11, 8, right);
        arm(16, 16, 8, 8, 0.35f);
        return h;
    }
    if (b == Btn::LS || b == Btn::RS) {
        p.circleRing(c, 12 * k, Color(0x7E93C2), 2 * k);
        p.textIn({x, y, h, h}, Font::Bold, 15 * k, col::GlyphInk, b == Btn::LS ? "L" : "R", 0.5f);
        return h;
    }
    if (b == Btn::Menu) {
        if (isNintendo(f)) {
            p.textIn({x, y, h, h}, Font::Bold, 20 * k, col::GlyphInk, "+", 0.5f);
        } else {  // Xbox menu: three lines
            for (float gy : {15.0f, 20.0f, 25.0f})
                p.line(at(13, gy), at(27, gy), col::GlyphInk, 2.4f * k);
        }
        return h;
    }
    // Face buttons.
    const int face = static_cast<int>(b);  // South, East, West, North
    static const char* const kXbox[] = {"A", "B", "X", "Y"};
    static const char* const kNintendo[] = {"B", "A", "Y", "X"};
    static const Color kXboxColors[] = {Color(0x6BD36B), Color(0xFF7B72), Color(0x62A8FF), Color(0xFFD34D)};
    const bool xbox = f == PadFamily::Xbox;
    p.textIn({x, y, h, h}, Font::Bold, 20 * k, xbox ? kXboxColors[face] : col::GlyphInk,
             f == PadFamily::Nintendo ? kNintendo[face] : kXbox[face], 0.5f);
    return h;
}

} // namespace tl::ui
