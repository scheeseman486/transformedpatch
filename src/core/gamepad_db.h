#pragma once
// SDL_GameControllerDB mappings (docs/PLAN.md §5, point 3): for one controller model,
// which DirectInput button, hat or axis is which logical control.

#include <array>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>

namespace tl {

// Logical controls, by position (A is the bottom face button), as SDL names them.
enum class Ctl : int {
    A, B, X, Y, Back, Guide, Start, LeftStick, RightStick, LeftShoulder, RightShoulder,
    DpUp, DpDown, DpLeft, DpRight, LeftX, LeftY, RightX, RightY, LeftTrigger, RightTrigger,
    Count
};
inline constexpr int kCtlCount = static_cast<int>(Ctl::Count);

// SDL's name for a control ("a", "leftx", "lefttrigger"), and back.
std::string_view ctlName(Ctl c);
std::optional<Ctl> ctlFromName(std::string_view name);
inline bool isAxis(Ctl c) { return c >= Ctl::LeftX && c <= Ctl::RightY; }
inline bool isTrigger(Ctl c) { return c == Ctl::LeftTrigger || c == Ctl::RightTrigger; }

// A DirectInput element as SDL's Windows mappings number them.
struct Element {
    enum Kind : std::uint8_t { None, Button, Hat, Axis };
    Kind kind = None;
    int index = 0;    // button, hat or axis number; axes count only those present, in DIJOYSTATE2 order
    int hatMask = 0;  // 1 up, 2 right, 4 down, 8 left
    int half = 0;     // axes: 0 the whole axis, +1 or -1 one half ("+a2", "-a2")
    bool inverted = false;  // "a3~"

    friend bool operator==(const Element&, const Element&) = default;
};

struct GamepadMapping {
    std::string guid;  // SDL's 32-hex-digit GUID
    std::string name;
    std::uint16_t vid = 0, pid = 0;
    std::array<Element, kCtlCount> ctl{};

    const Element& operator[](Ctl c) const { return ctl[static_cast<int>(c)]; }
};

// One line of gamecontrollerdb.txt. nullopt for comments and malformed lines.
std::optional<GamepadMapping> parseMapping(std::string_view line);
// The first platform:Windows entry for this VID/PID, preferring one with no CRC or version.
std::optional<GamepadMapping> findMapping(std::string_view db, std::uint16_t vid, std::uint16_t pid);

// The Xbox 360 pad's DirectInput layout, for devices with an "IG_" path (docs/PLAN.md §5).
const GamepadMapping& xbox360DirectInput();

} // namespace tl
