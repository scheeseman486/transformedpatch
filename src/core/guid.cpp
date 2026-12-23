#include "core/guid.h"

#include <cstdio>

namespace tl {

bool Guid::isZero() const {
    return *this == Guid{};
}

std::string Guid::toString() const {
    char buf[40];
    std::snprintf(buf, sizeof buf, "%08x-%04x-%04x-%02x%02x-%02x%02x%02x%02x%02x%02x",
                  static_cast<unsigned>(data1), static_cast<unsigned>(data2), static_cast<unsigned>(data3),
                  data4[0], data4[1], data4[2], data4[3], data4[4], data4[5], data4[6], data4[7]);
    return buf;
}

std::optional<Guid> Guid::parse(std::string_view t) {
    if (t.size() == 38 && t.front() == '{' && t.back() == '}')
        t = t.substr(1, 36);
    if (t.size() != 36 || t[8] != '-' || t[13] != '-' || t[18] != '-' || t[23] != '-')
        return std::nullopt;

    bool ok = true;
    const auto hex = [&](std::size_t pos, std::size_t len) -> std::uint32_t {
        std::uint32_t v = 0;
        for (std::size_t i = 0; i < len; ++i) {
            const char c = t[pos + i];
            std::uint32_t d;
            if (c >= '0' && c <= '9') d = static_cast<std::uint32_t>(c - '0');
            else if (c >= 'a' && c <= 'f') d = static_cast<std::uint32_t>(c - 'a' + 10);
            else if (c >= 'A' && c <= 'F') d = static_cast<std::uint32_t>(c - 'A' + 10);
            else { ok = false; return 0; }
            v = v * 16 + d;
        }
        return v;
    };

    Guid g;
    g.data1 = hex(0, 8);
    g.data2 = static_cast<std::uint16_t>(hex(9, 4));
    g.data3 = static_cast<std::uint16_t>(hex(14, 4));
    g.data4[0] = static_cast<std::uint8_t>(hex(19, 2));
    g.data4[1] = static_cast<std::uint8_t>(hex(21, 2));
    for (std::size_t i = 0; i < 6; ++i)
        g.data4[2 + i] = static_cast<std::uint8_t>(hex(24 + 2 * i, 2));
    if (!ok)
        return std::nullopt;
    return g;
}

} // namespace tl
