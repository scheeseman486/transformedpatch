#include "launch/game_launcher.h"

#include "app/fix_install.h"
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
    // With the patch on, its loader goes into the game's import list as the game starts.
    // Otherwise the game starts exactly as shipped, with nothing of ours in it.
    std::wstring loader;
    if (profile.patchActive()) {
        // Puts the loader in place, and removes an older install's d3d9.dll loader.
        if (const std::string e = fix::loaderUpdateDue(profile.paths.gameDir) ? fix::updateFix(profile.paths.gameDir) : "";
            !e.empty()) {
            error = e;
            log::write("launch: fix update: %s", e.c_str());
            return false;
        }
        if (!win::fileExists(profile.paths.patchLoader())) {
            error = "The patch's loader is missing";
            return false;
        }
        loader = kPatchLoader;
    } else if (req.racersOn) {
        error = "Racers are on. Turn them off to start the game unpatched.";
        log::write("launch: unpatched start refused, racers are on");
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

    return startGame(profile.paths, req.gameArgs, env, loader, error);
}

} // namespace tl
