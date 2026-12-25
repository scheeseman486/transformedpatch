#pragma once

#include "core/controller_config.h"
#include "core/first_run.h"
#include "core/game_settings.h"
#include "core/ini.h"
#include "core/patch_settings.h"
#include "core/prefs.h"
#include "platform/display.h"
#include "platform/paths.h"

#include <string>
#include <vector>

namespace tl {

// Everything the launcher reads and writes in Documents\SART.
struct Profile {
    Paths paths;
    Ini ini;
    LauncherPrefs prefs;
    SettingsDocument settingsDoc;
    GameSettings settings;
    bool settingsExisted = false;  // settings.xml was there and readable
    bool firstRun = false;         // launcher.ini was missing
    bool backedUp = false;         // settings.xml.bak was written this run (Main shows a banner)
    bool settingsDirty = false;
    bool prefsDirty = false;
    bool patchInstalled = false;  // TransformedFix.asi and its loader are beside the game; false only until, or if, the launcher can't put them there
    PatchSettings patch;
    PatchSettings patchSaved;  // as last read or written
    bool patchDirty = false;
};

// Reads launcher.ini and settings.xml. Never writes.
Profile loadProfile(const Paths& paths);

// The recommended profile (docs/PLAN.md §4) from what's known so far: `adapters` may be
// empty before the worker thread has run, in which case the desktop size is used.
GameSettings recommendedFor(const Profile& p, DisplayMode desktop, const std::vector<Adapter>& adapters);

// Installs or updates the patch, which every launch but an unpatched one uses, and takes over its
// settings: changes not saved yet stay, and it's switched on. An error for the user, or "".
std::string installPatch(Profile& p);
// The second half alone, after the files were written elsewhere (the worker thread).
void adoptPatch(Profile& p);

// First run: copies an existing settings.xml to settings.xml.bak, puts the recommended
// profile in place (in memory; save() writes it) and marks launcher.ini as written.
void applyFirstRun(Profile& p, DisplayMode desktop, const std::vector<Adapter>& adapters);

// Once the adapter list arrives: fills in an adapter GUID the profile lacks, and on first
// run re-picks the resolution from the adapter's real 60 Hz modes.
void refineWithAdapters(Profile& p, DisplayMode desktop, const std::vector<Adapter>& adapters);

// Writes what's dirty. False if a write failed.
bool saveProfile(Profile& p);

} // namespace tl
