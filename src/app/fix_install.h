#pragma once

// Transformed Fix and its FSR and DLSS helper, installed from the copies built into the exe and kept
// current, so they always match each other. It is always installed: a patched launch loads it, an
// unpatched one leaves it out. Its settings file is created only if missing and is never rewritten
// here (app/setup.h does that for an update). AMD's and Nvidia's files are never touched, and DXVK (dxvk\d3d9.dll) is never written or removed: the release zips
// bring one, and users may supply their own.
//
// The loader is TransformedPatch\TransformedPatch.dll, which the launcher adds to the game's
// import list at launch; it loads TransformedFix.asi from the same folder. Older installs put both
// beside the game, the loader as d3d9.dll, which the game loaded by itself; those are removed.

#include <string>

namespace tl::fix {

bool fixInstalled(const std::wstring& gameDir);  // TransformedFix.asi and a loader are there, today's or an older install's

// Writes the files where they're missing or differ from the exe's, and removes an
// older install's. An error for the user, or "". A failure undoes itself.
std::string installFix(const std::wstring& gameDir);
// Before an unpatched start: an older install's d3d9.dll would load by itself. An error, or "".
std::string removeOldLoader(const std::wstring& gameDir);

} // namespace tl::fix
