#pragma once
// Colours and fixed sizes from docs/PLAN.md §6 and the mockups. Sizes are design units
// (du): 1 du is one pixel at 1080 lines (see viewport.h).

#include <cstdint>

namespace tl::ui {

struct Color {
    std::uint32_t rgba;  // 0xRRGGBBAA
    constexpr Color(std::uint32_t rgb = 0, std::uint8_t a = 255) : rgba((rgb << 8) | a) {}
    std::uint32_t abgr() const {  // ImGui's IM_COL32 order
        return ((rgba >> 24) & 0xFF) | (((rgba >> 16) & 0xFF) << 8) | (((rgba >> 8) & 0xFF) << 16) | ((rgba & 0xFF) << 24);
    }
    Color alpha(float a) const {
        Color c;
        c.rgba = (rgba & 0xFFFFFF00u) | static_cast<std::uint32_t>(a * 255.0f + 0.5f);
        return c;
    }
};

// Mixes two colours: t = 0 gives a, 1 gives b.
Color mix(Color a, Color b, float t);
// The filled-control hover: about 14 % darker (CSS brightness(0.86)).
Color darken(Color c, float factor = 0.86f);

namespace col {
inline constexpr Color White{0xFFFFFF};
inline constexpr Color Navy{0x0B1F4D};       // text
inline constexpr Color Blue{0x0A54A3};       // primary, selected
inline constexpr Color Red{0xD00909};        // Launch
inline constexpr Color RedDark{0x7A0505};    // Launch, countdown not yet filled
inline constexpr Color RedEdge{0x9E0606};    // Launch's bottom edge
inline constexpr Color Gold{0xFDD713};
inline constexpr Color Focus{0x0A8FE0};      // focus ring
inline constexpr Color Green{0x2F9E44};      // switches on
inline constexpr Color Row{0xF3F6FB};
inline constexpr Color RowEdge{0xE1E8F2};
inline constexpr Color Border{0xD9E1EE};
inline constexpr Color BorderStrong{0xC5CEDD};
inline constexpr Color HoverFill{0xEAF2FD};
inline constexpr Color Panel{0xEAF2FD};      // Main's art backdrop
inline constexpr Color Muted{0x5F6B85};      // secondary text
inline constexpr Color Subtle{0x4A5A7A};
inline constexpr Color Ink2{0x33415E};       // unselected options
inline constexpr Color Chevron{0x8A97B4};
inline constexpr Color SwitchOff{0xC5CEDD};
inline constexpr Color OkText{0x1E6B2E};
inline constexpr Color OkFill{0xEEF8F0};
inline constexpr Color OkEdge{0xCFE3D4};
inline constexpr Color WarnFill{0xFFF8D6};
inline constexpr Color WarnEdge{0xF2CF4A};
inline constexpr Color WarnText{0x5C4300};
inline constexpr Color WarnIcon{0x8A6400};
inline constexpr Color WarnHoverFill{0xFFEFAD};
inline constexpr Color WarnHoverEdge{0xC99A00};
inline constexpr Color GlyphBg{0x13254F};
inline constexpr Color GlyphInk{0xEEF2FA};
inline constexpr Color Listening{0xE6F4FD};  // the binding row waiting for a press
inline constexpr Color ListeningText{0x0A6FB0};
inline constexpr Color OpenSlot{0xF7F9FC};
inline constexpr Color LaunchSub{0xFFE3E3};
} // namespace col

struct PlayerColor {
    Color fill, edge;
};
inline constexpr PlayerColor kPlayerColors[4] = {
    {Color{0x19F7F3}, Color{0x0F9794}},
    {Color{0xE706D5}, Color{0xB905AA}},
    {Color{0xF7F115}, Color{0x8D890C}},
    {Color{0x1AF816}, Color{0x109C0E}},
};

namespace metric {
inline constexpr float HintBarH = 96;
inline constexpr float TopPad = 48;
inline constexpr float RowH = 60;
inline constexpr float RowRadius = 12;
inline constexpr float RingWidth = 4;
inline constexpr float RingOffset = 3;
} // namespace metric

} // namespace tl::ui
