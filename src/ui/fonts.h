#pragma once

struct ImFont;

namespace tl::ui {

enum class Font {
    Medium,    // Inter 500: body text
    SemiBold,  // Inter 600: buttons, options
    Bold,      // Inter 700: player numbers, glyph letters
    Display,   // Barlow Semi Condensed 600: menu labels, section heads
    Title,     // Barlow Semi Condensed 700 italic: page titles, LAUNCH
    Count
};

// Loads the embedded fonts into ImGui's atlas (FreeType, light hinting). Call once,
// after ImGui::CreateContext.
bool loadFonts();
ImFont* imFont(Font f);

} // namespace tl::ui
