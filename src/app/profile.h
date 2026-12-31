#pragma once

#include "core/controller_config.h"
#include "core/first_run.h"
#include "core/game_settings.h"
#include "core/ini.h"
#include "core/patch_settings.h"
#include "core/prefs.h"
#include "core/upscaler_trial.h"
#include "platform/display.h"
#include "platform/paths.h"

#include <optional>
#include <string>
#include <vector>

namespace tl {

// Everything the launcher reads and writes for the player, in Documents\SART.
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
    bool patchInstalled = false;  // TransformedFix.asi and its loader are there; false only until, or if, the launcher can't put them there
    PatchSettings patch;
    PatchSettings patchSaved;  // as last read or written
    bool patchDirty = false;
    std::optional<UpscalerTrial> trial;  // the last game ended with FSR or DLSS starting, and the player hasn't been told
    bool trialSettled = false;           // they have: saving forgets it
};

// Reads launcher.ini and settings.xml. Never writes.
Profile loadProfile(const Paths& paths);

// The recommended profile (docs/PLAN.md §4) from what's known so far: `adapters` may be
// empty before the worker thread has run, in which case the desktop size is used.
GameSettings recommendedFor(const Profile& p, DisplayMode desktop, const std::vector<Adapter>& adapters);

// Takes over the patch's settings, once its files are in place (app/setup.h): changes not saved yet
// stay, and it's switched on.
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
