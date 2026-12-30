#pragma once
// Whether a launch will work, and whether it did: what the launcher makes of Steam's environment and of the
// patch's own log. No Win32 here.

#include <string>
#include <string_view>

namespace tl {

inline constexpr std::string_view kSteamAppId = "212480";

// Steam puts the game's number in SteamAppId for whatever it starts. The game's exe has Steam's DRM wrapper: started
// without that, it quits and has Steam start it again, as Steam's "Launch Game", which is the bare exe without the patch.
inline bool startedBySteam(std::string_view steamAppId) { return steamAppId == kSteamAppId; }

// How far the patch got, by TransformedFix.log.
enum class PatchReach {
    Nothing,   // no log from this launch: the patch never loaded
    Loaded,    // it loaded, but the game never came to its hooks
    Settings,  // the game read its settings, and was patched
    NoDevice,  // Direct3D refused the game its device
    Device,    // the game made its Direct3D device through the patch: it's at work
    LeftAlone, // the patch found code it doesn't know, or is switched off, and left the game as shipped
};
PatchReach patchReach(std::string_view fixLog);
const char* patchReachText(PatchReach r);
// Whether the game with this process number wrote the log: its first line says.
bool logIsFrom(std::string_view fixLog, unsigned long pid);
// The log's last line, without its time stamp.
std::string lastLogLine(std::string_view fixLog);
// How the player's DLSS or FSR did in that run: when it was, and the last line that says whether it was running, or why not.
// "" if neither was chosen.
std::string antialiasingLine(std::string_view fixLog);

} // namespace tl
