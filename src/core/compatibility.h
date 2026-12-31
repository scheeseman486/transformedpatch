#pragma once
// Windows' compatibility modes, which make a program see an older Windows (a file's Properties, Compatibility). The
// launcher closed by itself under one (GitHub issue 6), and so the player is told. No Win32 here.

#include <string>
#include <string_view>

namespace tl {

// The Windows that a program's compatibility settings pretend, "Windows 7", or "". The settings are as the registry and
// __COMPAT_LAYER have them: "~ RUNASADMIN WIN7RTM". Those that pretend no other Windows don't count.
std::string pretendedWindows(std::string_view settings);

struct CompatibilityModes {
    std::string launcher, game;  // as pretendedWindows has them
    std::string inherited;       // from the program that started the launcher
    bool any() const { return !launcher.empty() || !game.empty() || !inherited.empty(); }
};
std::string compatibilityText(const CompatibilityModes& m);  // for the player

} // namespace tl
