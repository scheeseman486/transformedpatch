#include "core/prefs.h"

namespace tl {

int normaliseAutoLaunch(int seconds) {
    if (seconds <= 0) return 0;
    if (seconds <= 1) return 1;
    if (seconds <= 3) return 3;
    return 5;
}

LauncherPrefs readPrefs(const Ini& ini) {
    LauncherPrefs p;
    p.autoLaunchSeconds = normaliseAutoLaunch(ini.getInt("launcher", "autoLaunch", 0));
    p.windowed = ini.get("launcher", "window").value_or("fullscreen") == "windowed";
    p.windowWidth = ini.getInt("launcher", "windowWidth", 0);
    p.windowHeight = ini.getInt("launcher", "windowHeight", 0);
    if (p.windowWidth < kMinWindowWidth || p.windowHeight < kMinWindowHeight)
        p.windowWidth = p.windowHeight = 0;
    p.compatibilityWarning = ini.getInt("launcher", "compatibilityWarning", 1) != 0;
    p.launchingPadIsPlayer1 = ini.getInt("controls", "launchingPadIsPlayer1", 1) != 0;
    p.keyboardFallback = ini.getInt("controls", "keyboardFallback", 1) != 0;
    return p;
}

void writePrefs(Ini& ini, const LauncherPrefs& p) {
    ini.setInt("launcher", "autoLaunch", normaliseAutoLaunch(p.autoLaunchSeconds));
    ini.set("launcher", "window", p.windowed ? "windowed" : "fullscreen");
    if (p.windowWidth >= kMinWindowWidth && p.windowHeight >= kMinWindowHeight) {
        ini.setInt("launcher", "windowWidth", p.windowWidth);
        ini.setInt("launcher", "windowHeight", p.windowHeight);
    } else {
        ini.remove("launcher", "windowWidth");
        ini.remove("launcher", "windowHeight");
    }
    ini.setInt("launcher", "compatibilityWarning", p.compatibilityWarning ? 1 : 0);
    ini.setInt("controls", "launchingPadIsPlayer1", p.launchingPadIsPlayer1 ? 1 : 0);
    ini.setInt("controls", "keyboardFallback", p.keyboardFallback ? 1 : 0);
}

} // namespace tl
