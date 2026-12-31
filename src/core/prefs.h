#pragma once

#include "core/ini.h"

namespace tl {

// The launcher's own preferences, kept in launcher.ini (docs/PLAN.md §6).
struct LauncherPrefs {
    int autoLaunchSeconds = 0;  // 0 (off), 1, 3 or 5
    bool windowed = false;      // fullscreen is always borderless at desktop size
    int windowWidth = 0;        // 0: the default 1280 x 720
    int windowHeight = 0;
    bool launchingPadIsPlayer1 = true;
    bool compatibilityWarning = true;  // says so when Windows runs it or the game as on an older Windows
    bool keyboardFallback = true;  // the keyboard drives Player 1, also besides a controller

    friend bool operator==(const LauncherPrefs&, const LauncherPrefs&) = default;
};

inline constexpr int kMinWindowWidth = 1280;
inline constexpr int kMinWindowHeight = 720;

LauncherPrefs readPrefs(const Ini& ini);
void writePrefs(Ini& ini, const LauncherPrefs& p);

// Auto launch only offers 0, 1, 3 and 5 s; anything else reads as the nearest choice.
int normaliseAutoLaunch(int seconds);

} // namespace tl
