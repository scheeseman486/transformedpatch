#include "launch/game_launcher.h"

#include "platform/log.h"
#include "platform/process.h"
#include "platform/win.h"

namespace tl {

bool launchGame(Profile& profile, const LaunchRequest& req, std::string& error) {
    if (!win::fileExists(profile.paths.gameExe())) {
        error = "Game not found";
        log::write("launch: %s missing", win::u8(profile.paths.gameExe()).c_str());
        return false;
    }
    if (!saveProfile(profile)) {
        error = "Couldn't save settings";
        return false;
    }
    if (!req.controllersXml.empty() &&
        !win::writeFileAtomic(profile.paths.controllersXml(), req.controllersXml)) {
        error = "Couldn't save controllers";
        log::write("launch: couldn't write controllers.xml (%lu)", static_cast<unsigned long>(GetLastError()));
        return false;
    }

    std::vector<std::pair<std::wstring, std::wstring>> env;
    // Windowed on a fast desktop, the game would present at the desktop's rate and judder.
    // DXVK (Proton's D3D9) can hold it to 60; a value the user set themselves wins. The
    // runtime patch paces the game itself, at any rate.
    if (!profile.patchActive() && !profile.settings.fullscreen && win::isWine() && win::envVar(L"DXVK_FRAME_RATE").empty())
        env.emplace_back(L"DXVK_FRAME_RATE", L"60");

    return startGame(profile.paths, req.gameArgs, env, error);
}

} // namespace tl
