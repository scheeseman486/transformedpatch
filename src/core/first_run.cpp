#include "core/first_run.h"

#include <algorithm>
#include <cstdlib>

namespace tl {

DisplayMode pickResolution(DisplayMode desktop, std::span<const DisplayMode> modes) {
    const auto area = [](DisplayMode m) { return static_cast<long long>(m.width) * m.height; };
    if (modes.empty())
        return desktop;
    if (desktop.width <= 0 || desktop.height <= 0)
        return *std::max_element(modes.begin(), modes.end(),
                                 [&](DisplayMode a, DisplayMode b) { return area(a) < area(b); });
    if (std::find(modes.begin(), modes.end(), desktop) != modes.end())
        return desktop;

    const long long target = area(desktop);
    const auto nearest = [&](auto accept) -> std::optional<DisplayMode> {
        std::optional<DisplayMode> best;
        for (const DisplayMode& m : modes) {
            if (!accept(m))
                continue;
            if (!best) {
                best = m;
                continue;
            }
            const long long d = std::llabs(area(m) - target);
            const long long bestD = std::llabs(area(*best) - target);
            if (d < bestD || (d == bestD && area(m) < area(*best)))
                best = m;
        }
        return best;
    };
    const auto sameAspect = [&](DisplayMode m) {
        return static_cast<long long>(m.width) * desktop.height == static_cast<long long>(m.height) * desktop.width;
    };
    const auto fits = [&](DisplayMode m) { return m.width <= desktop.width && m.height <= desktop.height; };

    if (const auto m = nearest(sameAspect))
        return *m;
    if (const auto m = nearest(fits))
        return *m;
    return *nearest([](DisplayMode) { return true; });
}

int languageFromSteam(std::string_view name) {
    std::string lower(name);
    std::transform(lower.begin(), lower.end(), lower.begin(),
                   [](char c) { return static_cast<char>(c >= 'A' && c <= 'Z' ? c - 'A' + 'a' : c); });
    if (lower == "english") return English;
    if (lower == "french") return French;
    if (lower == "italian") return Italian;
    if (lower == "german") return German;
    if (lower == "spanish" || lower == "latam") return Spanish;
    return -1;
}

int languageFromWindows(unsigned langId) {
    switch (langId & 0x3ffu) {  // PRIMARYLANGID
    case 0x09: return English;
    case 0x0c: return French;
    case 0x10: return Italian;
    case 0x07: return German;
    case 0x0a: return Spanish;
    default: return -1;
    }
}

int pickLanguage(std::optional<int> existing, std::string_view steamLanguage, unsigned osLangId) {
    if (existing && *existing >= English && *existing <= Spanish)
        return *existing;
    if (const int l = languageFromSteam(steamLanguage); l >= 0)
        return l;
    if (const int l = languageFromWindows(osLangId); l >= 0)
        return l;
    return English;
}

GameSettings recommendedSettings(const FirstRunInputs& in) {
    GameSettings s;
    s.language = pickLanguage(in.existingLanguage, in.steamLanguage, in.osLangId);
    s.adapter = in.adapter;
    const DisplayMode m = pickResolution(in.desktop, in.modes);
    s.width = m.width;
    s.height = m.height;
    s.bpp = 32;
    s.refresh = 60;
    s.fullscreen = true;
    applyPreset(s, Preset::High);
    s.vsync = true;
    return s;
}

} // namespace tl
