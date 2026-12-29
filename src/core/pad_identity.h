#pragma once
// Which controller a pad really is. Built into both the launcher and the fix, so the two
// always agree on a pad: never decide it anywhere else.

#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace tl {

// PlayStation is the DualSense (its View is Create); PlayStation4 the DS4 and older
// (Share). They differ only in that label. Nintendo goes by position: its B, at the bottom, acts as
// the Xbox A. NintendoSteam goes by letter, as Steam Input swaps them by default: its A is the Xbox A.
enum class PadFamily { Xbox, PlayStation, PlayStation4, Nintendo, NintendoSteam };
const char* padFamilyName(PadFamily f);

// One slot of Steam's SteamVirtualGamepadInfo file: the real pad behind a virtual one.
struct SteamVirtualPad {
    int slot = -1;
    std::string name;  // "PlayStation 4 Controller"
    std::uint16_t vid = 0, pid = 0;
    std::string type;  // SDL's names: "ps4", "xboxone", "switchpro", "joyconpair", "unknown"
};
std::vector<SteamVirtualPad> parseSteamVirtualPads(std::string_view text);

// The NN of "IG_NN" in a device path (hex), or -1.
int igSlotFromPath(std::string_view path);

// Steam's virtual pad under its own model, as Windows and XInput have it.
bool isSteamPad(std::uint16_t vid, std::uint16_t pid);

// The Steam slot of a virtual pad, or null if this isn't one. Under Proton they are Xbox 360
// pads (045e:028e) and slot N is IG_(N+1); on Windows, 28de:11ff and slot N is IG_N.
const SteamVirtualPad* steamPadFor(std::uint16_t vid, std::uint16_t pid, int igSlot,
                                   const std::vector<SteamVirtualPad>& slots);

// By model, from SDL's controller table. Anything not PlayStation or Nintendo is Xbox.
PadFamily padFamily(std::uint16_t vid, std::uint16_t pid);
// The pad's family: the real pad's when `steam` isn't null.
PadFamily padFamily(std::uint16_t vid, std::uint16_t pid, const SteamVirtualPad* steam);
// The family as it is through Steam Input.
PadFamily throughSteam(PadFamily f);

} // namespace tl
