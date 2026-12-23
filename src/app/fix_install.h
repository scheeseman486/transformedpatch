#pragma once

// Transformed Fix, installed beside the game from the copy built into the exe, kept current
// while it's installed, and removed again. Its settings file is created only if missing and is
// never rewritten here. DXVK (dxvk\d3d9.dll) is never written or removed: the release zips
// bring one, and users may supply their own.

#include <string>

namespace tl::fix {

struct FixStatus {
    bool installed = false;  // TransformedFix.asi and the loader are beside the game
    bool blocked = false;    // not installed, and another program's d3d9.dll is in the way
};

FixStatus fixStatus(const std::wstring& gameDir);

// Each returns an error for the user, or "" on success. A failed install undoes itself.
std::string installFix(const std::wstring& gameDir);
std::string removeFix(const std::wstring& gameDir);
// Rewrites the loader and the patch if they differ from the exe's, and puts back missing
// files. Does nothing unless the fix is installed.
std::string updateFix(const std::wstring& gameDir);

} // namespace tl::fix
