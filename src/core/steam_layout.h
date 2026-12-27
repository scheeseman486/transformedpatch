#pragma once
// The game's controls as Steam Input actions (docs/INPUT.md): their names, the files Steam reads them from, and which button
// of an Xbox pad each stands for, which is how the game gets them. Built into both the launcher and the fix.

#include <cstdint>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace tl::steam {

// The action sets. Gamepad is an ordinary Xbox pad and comes first, so it's what Steam uses while nobody asks for another:
// Steam remembers these files until it restarts, also for the game without the patch.
enum class Set { Gamepad, Race, Menu, Count };
const char* setName(Set s);

// A pad as XInput has it.
struct Pad {
    std::uint16_t buttons = 0;
    std::uint8_t lt = 0, rt = 0;
    std::int16_t lx = 0, ly = 0, rx = 0, ry = 0;
    friend bool operator==(const Pad&, const Pad&) = default;
};
namespace xbutton {
inline constexpr std::uint16_t Up = 1, Down = 2, Left = 4, Right = 8, Start = 0x10, Back = 0x20, L3 = 0x40, R3 = 0x80,
                               LB = 0x100, RB = 0x200, A = 0x1000, B = 0x2000, X = 0x4000, Y = 0x8000;
}

// The part of the pad an action stands for.
enum class Part : std::uint8_t {
    Button,                                  // `button`
    LeftTrigger, RightTrigger,               // a trigger, or a button in its place: fully pressed
    LeftStick, RightStick,                   // a whole stick
    RightLeft, RightRight, RightUp, RightDown, // a button for one way of the right stick
    CentreGyro,                              // not on the pad
};
enum class Kind : std::uint8_t { Stick, Trigger, Button };

struct Action {
    Set set;
    Kind kind;
    const char* name;   // in the files, and to Steam
    const char* label;  // to the player
    Part part;
    std::uint16_t button = 0;
};
std::span<const Action> actions();

// What Steam says an action is doing.
struct Value {
    float x = 0, y = 0; // a stick (-1 to 1, up is positive), or a trigger's x (0 to 1)
    bool down = false;
};
// Adds an action to the pad. Several can share a part: the strongest counts.
void put(Pad& pad, const Action& a, const Value& v);

// Now and then Steam has a controller on no layout at all for a moment, mid-game: 46 ms at most, seen with a PlayStation 4's.
// Taken at its word, whatever is held down would come up and go down again. So it only counts once it has lasted.
class Gap {
public:
    static constexpr std::uint32_t kLongest = 250; // ms
    // Each time Steam is asked: whether the controller is on a layout of ours now. True while this is such a gap. It's timed
    // from the first miss, as the launcher asks only twice a second.
    bool bridge(bool ours, std::uint32_t ms);

private:
    bool was_ = false, missing_ = false;
    std::uint32_t since_ = 0;
};

// The files, in one folder: the manifest, to be given to Steam, and a layout for each kind of controller.
struct File {
    std::string name, text;
};
inline constexpr const char* kManifest = "actions.vdf";
std::vector<File> files();
// Whether one of Steam's button pictures, by its file name, is a pad's own Start or Select. Those don't work at the size of an
// icon: whole words for a PlayStation 4, a piece of the pad for a 5, bare black lines for an Xbox. Ours have the marks on a button.
enum class OwnMark { None, Start, Select };
OwnMark ownMark(std::string_view picture);

// Changes with the actions, so that Steam drops layouts made for older ones. A controller on a layout of ours reports it.
inline constexpr int kRevision = 1;

} // namespace tl::steam
