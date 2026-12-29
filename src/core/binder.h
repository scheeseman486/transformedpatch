#pragma once
// Automatic controller binding (docs/PLAN.md §5, point 3): for one DirectInput pad, the
// controllers.xml channels that give it the Xbox pad's layout in the game, and what's
// wrong with the result (point 4).

#include "core/controller_config.h"
#include "core/gamepad_db.h"
#include "core/guid.h"
#include "core/ini.h"

#include <array>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace tl {

// DirectInput axes, in DIJOYSTATE2 order.
enum class DiAxis : int { X, Y, Z, Rx, Ry, Rz, Slider0, Slider1 };

// One DirectInput game controller as the game will see it.
struct PadDevice {
    Guid instance;
    std::string name;  // product name: the game picks its remap table by it
    std::uint16_t vid = 0, pid = 0;
    bool xinputPath = false;   // passes the game's WMI test, so the game reads it through XInput
    bool igPath = false;       // its device path contains "IG_"
    int igSlot = -1;           // the NN of "IG_NN" in its path
    int buttons = 0;           // DirectInput buttons it has
    std::vector<DiAxis> axes;  // the axes it has, in DIJOYSTATE2 order: SDL's a0, a1, ...
    std::string pathModel;     // its device path in short, for the log (core/pad_slots.h)
    // XInput path only (core/pad_slots.h).
    int number = -1;         // the slot the game reads for it
    bool held = false;       // a player has it: only in the game
    // By assignSlots.
    int slot = -1;           // the slot it's really in; -1: not connected, or unknown
    bool asleep = false;     // XInput has no controller for it now
    bool behindSteam = false;  // asleep, or the real pad behind one of Steam's virtual ones
    bool duplicate = false;  // another entry of a controller that is in the list already
};

// The game's remap table for a pad (docs/PLAN.md §1, game exe input stack).
enum class GameTable { XInput, Xbox, Generic };
GameTable gameTableFor(const PadDevice& d);

// A logical control and, for a stick, which way.
struct Source {
    Ctl ctl = Ctl::A;
    int half = 0;  // sticks: -1 left or up, +1 right or down (SDL's directions)
    friend bool operator==(const Source&, const Source&) = default;
};
std::string sourceText(const Source& s);  // "a", "-leftx", "lefttrigger"
std::optional<Source> sourceFromText(std::string_view text);

// A player's own changes, per vgp channel. An empty inner value unbinds the channel.
struct CustomBindings {
    std::array<std::optional<std::optional<Source>>, vbutton::Count> digital{};
    std::array<std::optional<std::optional<Source>>, action::Count> analogue{};
    bool empty() const;
    friend bool operator==(const CustomBindings&, const CustomBindings&) = default;
};
// Custom bindings are kept per model (docs/PLAN.md §5, point 6): "054c:05c4".
std::string modelKey(const PadDevice& d);
CustomBindings readCustom(const Ini& ini, std::string_view model);
void writeCustom(Ini& ini, std::string_view model, const CustomBindings& c);

enum class RaceControl { Steer, Accelerate, Drift, Fire, Stunts, RearView, TeamWeapon, Pause };

// The game's menus don't use controllers.xml: they read the menu device through the
// game's own table, so a DirectInput pad's buttons count in Xbox order there (seen in
// game: a DS4's Square selects). The Xbox buttons the menus answer to, in this order.
enum class MenuButton { A, B, X, Y, LB, RB, Back, Start, Count };
inline constexpr int kMenuButtons = static_cast<int>(MenuButton::Count);
const char* raceControlName(RaceControl c);

struct BindResult {
    VirtualPad pad;
    GameTable table = GameTable::Generic;
    bool layoutKnown = true;      // XInput, an IG_ device or a database entry
    bool sharedTriggers = false;  // Accelerate and Drift read one axis
    bool triggerButtons = false;  // Accelerate or Drift is a plain button
    std::vector<RaceControl> missing;
    // The control behind each channel, for the Bindings page.
    std::array<std::optional<Source>, vbutton::Count> digitalSrc{};
    std::array<std::optional<Source>, action::Count> analogueSrc{};
    // What the menus read as each MenuButton: the control on this pad, if it has a name.
    std::array<std::optional<Ctl>, kMenuButtons> menuSrc{};
    bool menuMismatch = false;  // some menu button isn't where an Xbox pad has it
};

// `mapping` is the pad's database entry, or null if it has none.
BindResult bindPad(const PadDevice& d, const GamepadMapping* mapping, const CustomBindings& custom = {});

// The vgp channel's meaning on an Xbox pad: what the automatic binding looks for.
Source digitalTarget(int channel);
Source analogueTarget(int channel);

} // namespace tl
