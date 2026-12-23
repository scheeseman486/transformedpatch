#include "ui/glyphs.h"

#include <algorithm>

namespace tl::ui {

namespace {

bool isPlayStation(PadFamily f) { return f == PadFamily::PlayStation || f == PadFamily::PlayStation4; }

const char* pillText(Btn b, PadFamily f) {
    switch (f) {
    case PadFamily::PlayStation:
    case PadFamily::PlayStation4:
        switch (b) {
        case Btn::LB: return "L1";
        case Btn::RB: return "R1";
        case Btn::LT: return "L2";
        case Btn::RT: return "R2";
        case Btn::View: return f == PadFamily::PlayStation ? "CREATE" : "SHARE";
        case Btn::Menu: return "OPTIONS";
        default: return "";
        }
    case PadFamily::Nintendo:
        switch (b) {
        case Btn::LB: return "L";
        case Btn::RB: return "R";
        case Btn::LT: return "ZL";
        case Btn::RT: return "ZR";
        case Btn::View: return "\xE2\x88\x92";  // minus sign
        default: return "";
        }
    case PadFamily::Xbox:
        switch (b) {
        case Btn::LB: return "LB";
        case Btn::RB: return "RB";
        case Btn::LT: return "LT";
        case Btn::RT: return "RT";
        case Btn::View: return "VIEW";
        default: return "";
        }
    }
    return "";
}

bool isPill(Btn b, PadFamily f) {
    switch (b) {
    case Btn::LB: case Btn::RB: case Btn::LT: case Btn::RT: case Btn::View: return true;
    case Btn::Menu: return isPlayStation(f);
    default: return false;
    }
}

bool isDpad(Btn b) { return b >= Btn::Dpad; }

} // namespace

float glyphWidth(const Painter& p, Btn b, PadFamily f, float height) {
    if (!isPill(b, f))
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

float drawGlyph(const Painter& p, Btn b, PadFamily f, float x, float y, float h) {
    const float k = h / 40;
    const Vec c{x + h / 2, y + h / 2};
    if (isPill(b, f)) {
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
        if (f == PadFamily::Nintendo) {
            p.textIn({x, y, h, h}, Font::Bold, 20 * k, col::GlyphInk, "+", 0.5f);
        } else {  // Xbox menu: three lines
            for (float gy : {15.0f, 20.0f, 25.0f})
                p.line(at(13, gy), at(27, gy), col::GlyphInk, 2.4f * k);
        }
        return h;
    }
    // Face buttons.
    const int face = static_cast<int>(b);  // South, East, West, North
    if (isPlayStation(f)) {
        switch (b) {
        case Btn::South:
            p.line(at(13, 13), at(27, 27), Color(0x8FB8FF), 3 * k);
            p.line(at(27, 13), at(13, 27), Color(0x8FB8FF), 3 * k);
            break;
        case Btn::East: p.circleRing(c, 8 * k, Color(0xFF8A9A), 3 * k); break;
        case Btn::West: p.border({x + 11 * k, y + 11 * k, 18 * k, 18 * k}, Color(0xF7A6D6), 3 * k, 3 * k); break;
        default: {  // North: triangle
            const Vec t[3] = {at(20, 11.5f), at(29, 27), at(11, 27)};
            for (int i = 0; i < 3; ++i)
                p.line(t[i], t[(i + 1) % 3], Color(0x4FD8BE), 3 * k);
            break;
        }
        }
        return h;
    }
    static const char* const kXbox[] = {"A", "B", "X", "Y"};
    static const char* const kNintendo[] = {"B", "A", "Y", "X"};
    static const Color kXboxColors[] = {Color(0x6BD36B), Color(0xFF7B72), Color(0x62A8FF), Color(0xFFD34D)};
    const bool xbox = f == PadFamily::Xbox;
    p.textIn({x, y, h, h}, Font::Bold, 20 * k, xbox ? kXboxColors[face] : col::GlyphInk,
             xbox ? kXbox[face] : kNintendo[face], 0.5f);
    return h;
}

} // namespace tl::ui
