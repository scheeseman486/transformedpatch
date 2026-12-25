#pragma once

// Transformed Fix, installed beside the game from the copy built into the exe and kept current. It
// is always installed: a patched launch loads it, an unpatched one leaves it out. Its settings file
// is created only if missing and is never rewritten here. DXVK (dxvk\d3d9.dll) is never written or removed: the release zips
// bring one, and users may supply their own.
//
// The loader is TransformedPatch\TransformedPatch.dll, which the launcher adds to the game's
// import list at launch. Older installs put it beside the game as d3d9.dll, which the game
// loaded by itself; that copy is removed when the fix is installed or updated.

#include <string>

namespace tl::fix {

bool fixInstalled(const std::wstring& gameDir);  // TransformedFix.asi and a loader (either kind) are there

// Writes the loader and the patch where they're missing or differ from the exe's, and removes an
// older install's d3d9.dll. An error for the user, or "". A failure undoes itself.
std::string installFix(const std::wstring& gameDir);
// The loader the launcher lists is missing, or an older install's d3d9.dll loader is still
// beside the game: installFix() is due before the game starts.
bool loaderUpdateDue(const std::wstring& gameDir);
// Before an unpatched start: an older install's d3d9.dll would load by itself. An error, or "".
std::string removeOldLoader(const std::wstring& gameDir);

} // namespace tl::fix
