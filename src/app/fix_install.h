#pragma once

// Transformed Fix, installed beside the game from the copy built into the exe, kept current
// while it's installed, and removed again. Its settings file is created only if missing and is
// never rewritten here. DXVK (dxvk\d3d9.dll) is never written or removed: the release zips
// bring one, and users may supply their own.
//
// The loader is TransformedPatch\TransformedPatch.dll, which the launcher adds to the game's
// import list at launch. Older installs put it beside the game as d3d9.dll, which the game
// loaded by itself; that copy is removed when the fix is installed or updated.

#include <string>

namespace tl::fix {

struct FixStatus {
    bool installed = false;  // TransformedFix.asi and a loader (either kind) are there
    bool blocked = false;    // never set now: another program's d3d9.dll no longer stops the patch
};

FixStatus fixStatus(const std::wstring& gameDir);

// Each returns an error for the user, or "" on success. A failed install undoes itself.
std::string installFix(const std::wstring& gameDir);
std::string removeFix(const std::wstring& gameDir);
// Rewrites the loader and the patch if they differ from the exe's, puts back missing files and
// removes an older install's d3d9.dll. Does nothing unless the fix is installed.
std::string updateFix(const std::wstring& gameDir);
// The loader the launcher lists is missing, or an older install's d3d9.dll loader is still
// beside the game: updateFix() is due before the game starts.
bool loaderUpdateDue(const std::wstring& gameDir);

} // namespace tl::fix
