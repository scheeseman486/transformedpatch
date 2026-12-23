#pragma once

#include "core/game_settings.h"
#include "core/guid.h"

#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace tl {

struct DisplayMode {
    int width = 0;
    int height = 0;
    friend bool operator==(const DisplayMode&, const DisplayMode&) = default;
};

// The first-run resolution (docs/PLAN.md §4). `modes` are the adapter's 32-bpp, 60 Hz modes.
// - The desktop size if it's in the list.
// - Otherwise the mode with the same aspect ratio whose area is nearest the desktop's.
// - Otherwise the nearest-area mode that fits inside the desktop, else the nearest overall.
// - No modes: the desktop size. Unknown desktop: the largest mode.
// Ties go to the smaller mode.
DisplayMode pickResolution(DisplayMode desktop, std::span<const DisplayMode> modes);

// Steam's language name ("english", "french", ...) to settings/language; -1 if unsupported.
int languageFromSteam(std::string_view steamLanguage);
// A Windows LANGID to settings/language; -1 if unsupported.
int languageFromWindows(unsigned langId);
// An existing valid value, else Steam's language, else the OS's, else English.
int pickLanguage(std::optional<int> existing, std::string_view steamLanguage, unsigned osLangId);

struct FirstRunInputs {
    std::optional<int> existingLanguage;
    std::string steamLanguage;
    unsigned osLangId = 0;
    Guid adapter;  // the default D3D9 adapter
    DisplayMode desktop;
    std::vector<DisplayMode> modes;
};

// The recommended profile: desktop resolution at 60 Hz, fullscreen, V-Sync on, preset High.
GameSettings recommendedSettings(const FirstRunInputs& in);

} // namespace tl
