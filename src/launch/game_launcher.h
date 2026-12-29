#pragma once

#include "app/profile.h"

#include <string>
#include <vector>

namespace tl {

struct LaunchRequest {
    std::vector<std::wstring> gameArgs;  // passed through from the launcher's command line
    // controllers.xml text to write, or empty to leave the file alone.
    std::string controllersXml;
    std::string pads;        // whose pad each player's is meant to be, for the patch (core/pad_slots.h)
    bool unpatched = false;  // start the game exactly as shipped, with nothing of ours in it
};

// Writes the configs, then starts the game (docs/PLAN.md §3, launch/). The caller exits
// right after a true result; on false, `error` is shown and the launcher stays open.
bool launchGame(Profile& profile, const LaunchRequest& req, std::string& error);

} // namespace tl
