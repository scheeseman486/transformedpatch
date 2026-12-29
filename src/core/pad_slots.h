#pragma once
// Which XInput slot a pad is really in. The game never asks: it gives each XInput pad that DirectInput lists the next
// number and reads that slot. That goes wrong when one controller is listed several times, or when Steam or another
// virtual controller moves the slots. Built into the launcher and the fix, so both decide alike.

#include "core/guid.h"

#include <array>
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace tl {

struct PadDevice;

// One of XInput's four slots. The model is 0:0 if Windows doesn't say.
struct XInputSlot {
    bool connected = false;
    std::uint16_t vid = 0, pid = 0;
    friend bool operator==(const XInputSlot&, const XInputSlot&) = default;
};
struct XInputSlots {
    bool known = false;  // XInput could be asked
    std::array<XInputSlot, 4> slot;
    int connected() const;
    friend bool operator==(const XInputSlots&, const XInputSlots&) = default;
};
std::string slotsText(const XInputSlots& s);  // "0 empty, 1 1532:0a5f, 2 empty, 3 empty"
int slotFromSdlPath(std::string_view path);   // the N of SDL's "XInput#N", or -1

// The launcher's side: gives each XInput pad its number, as the game counts, and its slot. A controller that is listed more
// often than it's connected keeps one entry for each time it is, and the others are marked as duplicates. A pad that isn't
// connected is marked asleep, and behindSteam if Steam's virtual pads are there: it can be the real one behind one of those.
void assignSlots(std::vector<PadDevice>& pads, const XInputSlots& slots);
// A pad's place among the players, lowest first, after assignSlots: by slot, then those that XInput doesn't read, then those that
// are asleep, last those behind Steam's.
int playerRank(const PadDevice& p);

// The game's side: the slot each player's pad should be read from, by the number it's read from now. A number that holds
// that model, or could, stays; one that's empty or another controller's goes to a slot that fits. A pad that isn't connected
// keeps its number, if no one else has it. `listed`: the models of all the game's pads, whose slots are never given away.
struct SlotPad {
    std::uint16_t vid = 0, pid = 0;
    int number = 0;
};
std::vector<int> slotsToRead(const std::vector<SlotPad>& players, const std::vector<SlotPad>& listed, const XInputSlots& slots);

// The launcher's choice of a pad for a player, and what is made of it in the game. There the list can be another one: Steam
// adds its virtual pads and hides others, only in the game. The launcher hands its choice over in this variable.
inline constexpr const char* kPlannedPadsVar = "TransformedPads";
struct PlannedPad {
    Guid id;
    std::uint16_t vid = 0, pid = 0;
    bool xinput = false;
    bool keyboard = false;  // no pad: the launcher found none
    friend bool operator==(const PlannedPad&, const PlannedPad&) = default;
};
std::string plannedText(const std::vector<PlannedPad>& players);  // "x 1532:0a5f 9e573edb-...;d 054c:0ce6 ...", or "k ..."
std::vector<PlannedPad> parsePlanned(std::string_view text);      // empty if any of it can't be read

// For each player the pad in `game` (after assignSlots) that it gets: the planned one if it's there and connected, else one
// that nobody has, the most alike first. -1: there's none. The keyboard gives way to a pad that is connected.
struct PadChoice {
    int pad = -1;
    bool ownBindings = false;  // the launcher's bindings fit this pad
    friend bool operator==(const PadChoice&, const PadChoice&) = default;
};
std::vector<PadChoice> choosePads(const std::vector<PlannedPad>& players, const std::vector<PadDevice>& game);
// The other pads that can be played with, in order, for the next players.
std::vector<int> padsLeft(const std::vector<PadChoice>& chosen, const std::vector<PadDevice>& game);

// What a device path says about the entry, without the part that is this PC's own: "vid_1532&pid_0a5f&mi_00&ig_00".
std::string pathModel(std::string_view path);

} // namespace tl
