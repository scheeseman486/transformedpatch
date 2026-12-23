#pragma once
// From the connected pads to controllers.xml (docs/PLAN.md §5): who is which player,
// what to warn about, and Steam Input's virtual pads.

#include "core/binder.h"
#include "core/controller_config.h"

#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace tl {

// One slot of Steam's SteamVirtualGamepadInfo file: the real pad behind a virtual one.
struct SteamVirtualPad {
    int slot = -1;
    std::string name;  // "PlayStation 4 Controller"
    std::uint16_t vid = 0, pid = 0;
    std::string type;  // "ps4", "xboxone", "switch_pro", "unknown"
};
std::vector<SteamVirtualPad> parseSteamVirtualPads(std::string_view text);

// The NN of "IG_NN" in a device path (hex), or -1.
int igSlotFromPath(std::string_view path);

// Steam Input's virtual pads show up to the game as Xbox 360 pads with "IG_NN" paths;
// slot N of SteamVirtualGamepadInfo is IG_(N+1). Null if `d` isn't one.
const SteamVirtualPad* steamPadFor(const PadDevice& d, const std::vector<SteamVirtualPad>& slots);

// What the Controls card says about a pad (docs/PLAN.md §5, point 4).
struct PadWarnings {
    std::string warning;  // empty: none
    std::vector<std::string> fixes;
    std::string note;
};
// `wmiWorks`: the launcher's XInput test ran, so Steam's virtual pads would pass it.
PadWarnings warningsFor(const PadDevice& d, const BindResult& r, bool wmiWorks);

// Player order (docs/PLAN.md §5, point 5): the launching pad first when asked, then
// XInput-path pads in enumeration order (their XInput slots), then the rest. At most 4.
std::vector<int> playerOrder(const std::vector<PadDevice>& pads, int launching);

// DirectInput's system keyboard (GUID_SysKeyboard): the device a keyboard player is bound
// to, as the old launcher wrote it.
inline constexpr Guid kSysKeyboard{0x6f1d2b61, 0xd5a0, 0x11cf, {0xbf, 0xc7, 0x44, 0x45, 0x53, 0x54, 0x00, 0x00}};

// Keys the player changed (docs/PLAN.md §5, point 6), in launcher.ini's [keyboard]:
// "a9=0xe1" puts Accelerate on Left Shift, "d13=none" unbinds Rear view. Per entry:
// nullopt keeps the default key, 0 is none, anything else a USB HID keyboard usage
// (the codes SDL's scancodes use).
struct CustomKeys {
    std::array<std::optional<int>, vbutton::Count> digital{};
    std::array<std::optional<int>, action::Count> analogue{};
    bool empty() const;
    friend bool operator==(const CustomKeys&, const CustomKeys&) = default;
};
CustomKeys readCustomKeys(const Ini& ini);
void writeCustomKeys(Ini& ini, const CustomKeys& keys);

// The old launcher's default key for a channel (docs/PLAN.md §5, point 5), or 0.
int defaultKey(bool digital, int channel);
// The keyboard player's controls: the default keys with `custom` applied, one key per
// channel. Every entry is digital, analogue actions included.
VirtualPad keyboardPad(const CustomKeys& custom = {});

// The file for these players, in order. With no players and a `keyboard`, the keyboard
// is Player 1 with those controls; otherwise no players means an empty file.
struct PlayerBinding {
    Guid device;
    VirtualPad pad;
};
ControllerConfig makeControllerConfig(const std::vector<PlayerBinding>& players,
                                      const std::optional<VirtualPad>& keyboard);

// SDL's view of a pad, to find its DirectInput device.
struct SdlPadId {
    std::uint16_t vid = 0, pid = 0;
};
// For each SDL pad, the index of its DirectInput device, or -1. Same VID/PID pairs up in
// order; Steam's virtual pads (28de:11ff to SDL on Windows) pair with the Xbox 360 pads
// that carry a Steam slot.
std::vector<int> matchSdlPads(const std::vector<SdlPadId>& sdl, const std::vector<PadDevice>& devices,
                              const std::vector<SteamVirtualPad>& slots);

} // namespace tl
