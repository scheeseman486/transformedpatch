#pragma once

// Gets the game folder in order, whatever was in it: a new install, an older version, or one cut off half way.
// The player extracts a new zip over the old one and starts the launcher; this does the rest.
//
// - Up to 0.6, the patch was a d3d9.dll beside the game, the added racers were in the game's own Data folder, and
//   its racer table was changed to list them. All of that moves to TransformedPatch\, and the game's files go back
//   to how they were shipped.
// - The patch's files follow the exe's copies (app/fix_install.h).
// - Up to 0.7.2, settings, logs and the racers' files were in the game folder. They move to Documents (app/user_files.h).
// - TransformedFix.ini is written anew from this version's, with the player's settings in it. The old one is kept as
//   TransformedFix.old.ini.
//
// Each step looks at what's there, so doing it again changes nothing. The version goes into TransformedFix.ini last
// ([Patch] Version; 0.6 and earlier wrote none): a later launcher sees what it's updating from.

#include "platform/paths.h"

#include <string>

namespace tl {

struct Profile;

struct SetupResult {
    std::string error;     // for the user, or ""
    bool updated = false;  // there was another version here
};
// For a worker thread. `paths.gameDir` holds the game.
SetupResult setUpFolder(const Paths& paths);

// Before an unpatched start: only what an older version left that would change the game. "" or an error, and then the
// game mustn't be started unpatched.
std::string restoreGame(const Paths& paths);

// setUpFolder, then the profile takes the patch's settings over. An error for the user, or "".
std::string setUp(Profile& p);

} // namespace tl
