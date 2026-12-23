#pragma once
// Steam's list of the real pads behind its virtual ones. Built into the launcher and the fix.

#include "core/pad_identity.h"

namespace tl {

// The file named by SteamVirtualGamepadInfo, which Steam sets for games it starts. Empty
// without it. `stamp`, if given, gets the file's write time: Steam rewrites it as pads come and go.
std::vector<SteamVirtualPad> readSteamPads(unsigned long long* stamp = nullptr);
unsigned long long steamPadsStamp();  // 0: no file

} // namespace tl
