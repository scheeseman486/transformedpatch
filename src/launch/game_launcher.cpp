#include "launch/game_launcher.h"

#include "app/setup.h"
#include "core/launch_check.h"
#include "core/pad_slots.h"
#include "platform/log.h"
#include "platform/process.h"
#include "platform/system_info.h"
#include "platform/win.h"

namespace tl {

bool launchGame(Profile& profile, const LaunchRequest& req, std::string& error) {
    if (!win::fileExists(profile.paths.gameExe())) {
        error = "Game not found";
        log::write("launch: %s missing", win::u8(profile.paths.gameExe()).c_str());
        return false;
    }
    // The patch's loader goes into the game's import list as the game starts. Unpatched, the game
    // starts exactly as shipped, with nothing of ours in it.
    std::wstring loader;
    if (!req.unpatched) {
        // The window did this when it opened, and then it changes nothing; --launch leaves it to this.
        error = setUp(profile);
        if (error.empty() && !win::fileExists(profile.paths.patchLoader()))
            error = "The patch's loader is missing";
        if (!error.empty()) {
            log::write("launch: %s", error.c_str());
            return false;
        }
        loader = kPatchLoader;
    } else if (error = restoreGame(profile.paths); !error.empty()) {
        // The added racers never change the game's files; only an older version's did.
        log::write("launch: unpatched start refused, an older version's changes couldn't be undone");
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
    if (req.unpatched && !profile.settings.fullscreen && win::isWine() && win::envVar(L"DXVK_FRAME_RATE").empty())
        env.emplace_back(L"DXVK_FRAME_RATE", L"60");
    if (!req.unpatched) {
        logGameFolder(profile.paths);
        const GameSettings& s = profile.settings;
        const PatchSettings& p = profile.patch;
        log::write("settings: %d x %d %s, V-Sync %s, frame rate %d, HDR %s, upscaler %d", s.width, s.height, s.fullscreen ? "fullscreen" : "windowed",
                   s.vsync ? "on" : "off", p.frameRate, p.hdr ? std::string(hdrOutputName(hdrOutputUsed(p.hdrOutput, win::isWine()))).c_str() : "off",
                   p.upscaler);
        if (profile.paths.inDocuments())
            env.emplace_back(user_folder::kVariable, profile.paths.userDir());
        else
            log::write("launch: the patch's settings and racers are in the game's folder");
        if (!req.pads.empty())
            env.emplace_back(win::wide(kPlannedPadsVar), win::wide(req.pads));
        // Started from its folder, the launcher isn't Steam's game, and nor is the game it starts: the game's DRM wrapper
        // would quit and have Steam start it again, without the patch. With these the game knows whose it is, as when Steam
        // starts it. Unpatched it's left to Steam: that start is the same game.
        if (!steamState().started) {
            if (steamRunning() == SteamRunning::No) {
                error = "Steam isn't running. Start it, then launch again.";
                return false;
            }
            env.emplace_back(L"SteamAppId", win::wide(kSteamAppId));
            env.emplace_back(L"SteamGameId", win::wide(kSteamAppId));
        }
    }

    return startGame(profile.paths, req.gameArgs, env, loader, error);
}

} // namespace tl
