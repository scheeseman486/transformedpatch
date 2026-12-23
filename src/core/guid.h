#pragma once

#include <array>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>

namespace tl {

// A GUID as the game's config files write it: lowercase 8-4-4-4-12, no braces.
struct Guid {
    std::uint32_t data1 = 0;
    std::uint16_t data2 = 0;
    std::uint16_t data3 = 0;
    std::array<std::uint8_t, 8> data4{};

    bool isZero() const;
    std::string toString() const;
    // Accepts either case, with or without braces. Anything else is nullopt.
    static std::optional<Guid> parse(std::string_view text);

    friend bool operator==(const Guid&, const Guid&) = default;
};

} // namespace tl
