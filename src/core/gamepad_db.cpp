#include "core/gamepad_db.h"

#include <charconv>

namespace tl {

namespace {

constexpr std::string_view kNames[] = {
    "a", "b", "x", "y", "back", "guide", "start", "leftstick", "rightstick", "leftshoulder", "rightshoulder",
    "dpup", "dpdown", "dpleft", "dpright", "leftx", "lefty", "rightx", "righty", "lefttrigger", "righttrigger",
};
static_assert(sizeof kNames / sizeof kNames[0] == kCtlCount);

int hexDigit(char c) {
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    if (c >= 'A' && c <= 'F') return c - 'A' + 10;
    return -1;
}

// "b3", "h0.4", "a2", "+a2", "-a5", "a3~".
std::optional<Element> parseElement(std::string_view s) {
    Element e;
    if (!s.empty() && (s[0] == '+' || s[0] == '-')) {
        e.half = s[0] == '+' ? 1 : -1;
        s.remove_prefix(1);
    }
    if (!s.empty() && s.back() == '~') {
        e.inverted = true;
        s.remove_suffix(1);
    }
    if (s.size() < 2)
        return std::nullopt;
    const char kind = s[0];
    s.remove_prefix(1);
    auto number = [](std::string_view t, int& out) {
        const auto r = std::from_chars(t.data(), t.data() + t.size(), out);
        return r.ec == std::errc{} && r.ptr == t.data() + t.size();
    };
    if (kind == 'b') {
        e.kind = Element::Button;
        if (!number(s, e.index)) return std::nullopt;
    } else if (kind == 'a') {
        e.kind = Element::Axis;
        if (!number(s, e.index)) return std::nullopt;
    } else if (kind == 'h') {
        e.kind = Element::Hat;
        const std::size_t dot = s.find('.');
        if (dot == std::string_view::npos || !number(s.substr(0, dot), e.index) || !number(s.substr(dot + 1), e.hatMask))
            return std::nullopt;
    } else {
        return std::nullopt;
    }
    return e;
}

} // namespace

std::string_view ctlName(Ctl c) {
    return kNames[static_cast<int>(c)];
}

std::optional<Ctl> ctlFromName(std::string_view name) {
    for (int i = 0; i < kCtlCount; ++i)
        if (kNames[i] == name)
            return static_cast<Ctl>(i);
    return std::nullopt;
}

std::optional<GamepadMapping> parseMapping(std::string_view line) {
    while (!line.empty() && (line.back() == '\r' || line.back() == '\n' || line.back() == ' '))
        line.remove_suffix(1);
    if (line.empty() || line[0] == '#')
        return std::nullopt;
    GamepadMapping m;
    std::size_t pos = line.find(',');
    if (pos != 32)
        return std::nullopt;
    m.guid = std::string(line.substr(0, 32));
    std::uint8_t b[16];
    for (int i = 0; i < 16; ++i) {
        const int hi = hexDigit(m.guid[static_cast<std::size_t>(2 * i)]), lo = hexDigit(m.guid[static_cast<std::size_t>(2 * i + 1)]);
        if (hi < 0 || lo < 0)
            return std::nullopt;
        b[i] = static_cast<std::uint8_t>(hi * 16 + lo);
    }
    // Bus, CRC, vendor, 0, product, 0, version, ...: only GUIDs with that shape carry a VID/PID.
    if (b[6] == 0 && b[7] == 0 && b[10] == 0 && b[11] == 0) {
        m.vid = static_cast<std::uint16_t>(b[4] | (b[5] << 8));
        m.pid = static_cast<std::uint16_t>(b[8] | (b[9] << 8));
    }
    std::size_t next = line.find(',', pos + 1);
    if (next == std::string_view::npos)
        return std::nullopt;
    m.name = std::string(line.substr(pos + 1, next - pos - 1));
    pos = next + 1;
    while (pos < line.size()) {
        next = line.find(',', pos);
        if (next == std::string_view::npos)
            next = line.size();
        const std::string_view field = line.substr(pos, next - pos);
        pos = next + 1;
        const std::size_t colon = field.find(':');
        if (colon == std::string_view::npos)
            continue;
        const std::optional<Ctl> c = ctlFromName(field.substr(0, colon));
        if (!c)
            continue;  // platform, touchpad, paddles, misc buttons, half-output controls
        if (const std::optional<Element> e = parseElement(field.substr(colon + 1)))
            m.ctl[static_cast<int>(*c)] = *e;
    }
    return m;
}

std::optional<GamepadMapping> findMapping(std::string_view db, std::uint16_t vid, std::uint16_t pid) {
    std::optional<GamepadMapping> best;
    std::size_t pos = 0;
    while (pos < db.size()) {
        std::size_t end = db.find('\n', pos);
        if (end == std::string_view::npos)
            end = db.size();
        const std::string_view line = db.substr(pos, end - pos);
        pos = end + 1;
        if (line.find("platform:Windows") == std::string_view::npos)
            continue;
        std::optional<GamepadMapping> m = parseMapping(line);
        if (!m || m->vid != vid || m->pid != pid || (vid == 0 && pid == 0))
            continue;
        // Plain GUIDs (no CRC, no version) describe the DirectInput view best.
        const bool plain = m->guid.compare(4, 4, "0000") == 0 && m->guid.compare(24, 4, "0000") == 0;
        if (plain)
            return m;
        if (!best)
            best = std::move(m);
    }
    return best;
}

const GamepadMapping& xbox360DirectInput() {
    static const GamepadMapping m = *parseMapping(
        "030000005e0400008e02000000000000,Xbox 360 Controller,a:b0,b:b1,back:b6,dpdown:h0.4,dpleft:h0.8,"
        "dpright:h0.2,dpup:h0.1,leftshoulder:b4,leftstick:b8,lefttrigger:+a2,leftx:a0,lefty:a1,rightshoulder:b5,"
        "rightstick:b9,righttrigger:-a2,rightx:a3,righty:a4,start:b7,x:b2,y:b3,platform:Windows,");
    return m;
}

} // namespace tl
