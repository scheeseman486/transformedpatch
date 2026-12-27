#pragma once

#include "core/guid.h"

#include <array>
#include <optional>
#include <string>
#include <string_view>

namespace tl {

// Virtual-pad buttons: digital/channel_K (docs/PLAN.md §1, controllers.xml).
namespace vbutton {
enum : int { Up, Down, Left, Right, Start, Back, LB, LT, RB, RT, L3, R3, A, X, Y, B, Count };
}

// Driving actions: analogue/channel_K.
namespace action {
enum : int { Left, Right, Up, Down, RollLeft, RollRight, FlipForward, FlipBack, Drift, Accelerate, Count };
}

// input_channel values: the device's channels after the game's remap table.
namespace devbit {  // with digital_input 1
inline constexpr int Up = 0x1, Down = 0x2, Left = 0x4, Right = 0x8, A = 0x10, X = 0x20, Y = 0x40, B = 0x80,
                     L3 = 0x100, R3 = 0x200, Start = 0x400, Back = 0x800, LB = 0x1000, LT = 0x2000,
                     RB = 0x4000, RT = 0x8000;
}
namespace devaxis {  // with digital_input 0; Y axes are up-positive
inline constexpr int LX = 0, LY = 1, RX = 3, RY = 4, LT = 14, RT = 16;
}

struct Binding {
    Guid device;           // DirectInput instance GUID
    int inputChannel = 0;  // a devbit or devaxis value
    bool digitalInput = false;
    bool invert = false;   // reads the axis's negative half; analogue section only

    friend bool operator==(const Binding&, const Binding&) = default;
};

struct VirtualPad {
    std::array<std::optional<Binding>, vbutton::Count> digital;
    std::array<std::optional<Binding>, action::Count> analogue;

    friend bool operator==(const VirtualPad&, const VirtualPad&) = default;
};

// Documents\SART\controllers.xml. The launcher rewrites it whole before every launch,
// because DirectInput instance GUIDs aren't stable between sessions.
struct ControllerConfig {
    int numDevices = 0;
    std::array<Guid, 4> menuDevice{};  // menuController_N: who drives menus for player N
    Guid oriSensor;                    // Windows 8 tilt sensors: always zero (off)
    Guid inclinometer;
    std::array<VirtualPad, 4> pads{};  // vgp_N: player N
    VirtualPad keyboard;               // more of vgp_0: Player 1's keys, besides a pad. The game takes both, whichever is
                                       // pressed or pushed further

    friend bool operator==(const ControllerConfig&, const ControllerConfig&) = default;
};

// nullopt unless `text` is XML with a <setup> root. Missing values read as defaults.
std::optional<ControllerConfig> parseControllers(std::string_view text);
// The file as the game's tinyxml2 would write it (CRLF, 4-space indent).
std::string controllersText(const ControllerConfig& c);

} // namespace tl
