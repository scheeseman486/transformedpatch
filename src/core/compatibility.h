#pragma once
// Windows' compatibility modes, which make a program see an older Windows (a file's Properties, Compatibility). The
// launcher closed by itself under one (GitHub issues 5 and 6), and so the player is told. No Win32 here.

#include <string>
#include <string_view>

namespace tl {

struct WindowsVersion {
    unsigned major = 0, minor = 0, build = 0;  // 0: unknown
};

// The Windows that a program's compatibility settings pretend, "Windows 7", or "". The settings are as the registry and
// __COMPAT_LAYER have them: "~ RUNASADMIN WIN7RTM". Those that pretend no other Windows don't count.
std::string pretendedWindows(std::string_view settings);

// What's known of a start of the launcher.
struct CompatibilityFacts {
    WindowsVersion told, real;  // what Windows says it is, and is. In a mode they differ
    std::string applied;        // __COMPAT_LAYER: what's applied to the launcher, by settings of its own or passed on to it
    std::string launcherUser, launcherAll, gameUser, gameAll;  // the files' own settings, for this user and for all users
    std::string parent;         // "steam.exe"
};

struct CompatibilityModes {
    std::string launcher;      // the Windows it runs as; the game it starts gets that too
    bool launcherOwn = false;  // from a setting of its own. False: passed on by what started it
    std::string game;          // from a setting of the game's own
    bool forAll = false;       // one of the settings is for all users, which takes another click to change
    std::string parent;
    bool any() const { return !launcher.empty() || !game.empty(); }
    bool own() const { return launcherOwn || !game.empty(); }  // there's a setting on one of our files
};
// Goes by what's in effect on the launcher: a setting that isn't applied doesn't count, and a mode without a setting does.
CompatibilityModes compatibilityModes(const CompatibilityFacts& f);
std::string compatibilityText(const CompatibilityModes& m);  // for the player

} // namespace tl
