#include "core/pad_slots.h"

#include "core/binder.h"

#include <algorithm>
#include <cstdio>
#include <optional>

namespace tl {

namespace {

constexpr int kSlots = 4;

template <class A, class B> bool sameModel(const A& a, const B& b) { return a.vid == b.vid && a.pid == b.pid; }
bool hasModel(const XInputSlot& s) { return s.vid || s.pid; }

} // namespace

int XInputSlots::connected() const {
    return static_cast<int>(std::count_if(slot.begin(), slot.end(), [](const XInputSlot& s) { return s.connected; }));
}

std::string slotsText(const XInputSlots& s) {
    if (!s.known)
        return "unknown";
    std::string t;
    for (int i = 0; i < kSlots; ++i) {
        const XInputSlot& x = s.slot[static_cast<std::size_t>(i)];
        char buf[32];
        if (x.connected && hasModel(x))
            std::snprintf(buf, sizeof buf, "%d %04x:%04x", i, x.vid, x.pid);
        else
            std::snprintf(buf, sizeof buf, "%d %s", i, x.connected ? "connected" : "empty");
        t += (i ? ", " : "") + std::string(buf);
    }
    return t;
}

int slotFromSdlPath(std::string_view path) {
    constexpr std::string_view kStart = "XInput#";
    if (path.size() != kStart.size() + 1 || path.substr(0, kStart.size()) != kStart)
        return -1;
    const int n = path.back() - '0';
    return n >= 0 && n < kSlots ? n : -1;
}

void assignSlots(std::vector<PadDevice>& pads, const XInputSlots& slots) {
    int next = 0;
    for (PadDevice& p : pads) {
        p.number = p.xinputPath ? next++ : -1;
        p.slot = -1;
        p.asleep = p.duplicate = false;
    }
    if (!slots.known)
        return;

    std::array<bool, kSlots> taken{};
    // Gives slot `s` to the pad that already has its number, if it fits, else to the first that does.
    auto give = [&](int s, bool exact, auto&& fits) {
        PadDevice* best = nullptr;
        for (PadDevice& p : pads) {
            if (!p.xinputPath || p.slot >= 0 || !fits(p))
                continue;
            if (p.number == s) {
                best = &p;
                break;
            }
            if (!exact && (!best || (p.igPath && !best->igPath)))
                best = &p;
        }
        if (best) {
            best->slot = s;
            taken[static_cast<std::size_t>(s)] = true;
        }
    };
    auto eachFree = [&](auto&& f) {
        for (int s = 0; s < kSlots; ++s)
            if (const XInputSlot& x = slots.slot[static_cast<std::size_t>(s)]; x.connected && !taken[static_cast<std::size_t>(s)])
                f(s, x);
    };
    for (const bool exact : {true, false})
        eachFree([&](int s, const XInputSlot& x) {
            if (hasModel(x))
                give(s, exact, [&](const PadDevice& p) { return sameModel(p, x); });
        });
    // Slots with no model, or one that DirectInput has another name for (Windows gives all Xbox One pads the same), go to
    // the models that have none yet.
    auto served = [&](const PadDevice& p) {
        return std::any_of(pads.begin(), pads.end(), [&](const PadDevice& q) { return q.slot >= 0 && sameModel(p, q); });
    };
    for (const bool exact : {true, false})
        eachFree([&](int s, const XInputSlot&) { give(s, exact, [&](const PadDevice& p) { return !served(p); }); });
    // Still a controller that no entry was found for: another entry stands in, or it would have no player.
    for (const bool exact : {true, false})
        eachFree([&](int s, const XInputSlot&) { give(s, exact, [](const PadDevice&) { return true; }); });

    // What's left of a model that has a slot is the same controller again. A model without one is asleep: its entries that
    // XInput knows stay, or else the first.
    for (PadDevice& p : pads) {
        if (!p.xinputPath || p.slot >= 0)
            continue;
        bool connected = false, ig = false, first = true;
        for (const PadDevice& q : pads) {
            if (!q.xinputPath || !sameModel(p, q))
                continue;
            connected |= q.slot >= 0;
            ig |= q.igPath;
            first &= &q >= &p;
        }
        p.duplicate = connected || (ig ? !p.igPath : !first);
        p.asleep = !p.duplicate;
    }
}

std::vector<int> slotsToRead(const std::vector<SlotPad>& players, const std::vector<SlotPad>& listed, const XInputSlots& slots) {
    std::vector<int> out;
    for (const SlotPad& p : players)
        out.push_back(p.number);
    if (!slots.known)
        return out;

    std::vector<bool> done(players.size(), false);
    std::array<bool, kSlots> taken{};
    auto set = [&](std::size_t i, int s) {
        out[i] = s;
        done[i] = true;
        taken[static_cast<std::size_t>(s)] = true;
    };
    // Each pass gives the players still without a slot the first one that fits: their own number, or any.
    auto pass = [&](bool own, auto&& fits) {
        for (std::size_t i = 0; i < players.size(); ++i)
            for (int s = 0; s < kSlots && !done[i]; ++s)
                if (!taken[static_cast<std::size_t>(s)] && (!own || players[i].number == s) &&
                    fits(players[i], slots.slot[static_cast<std::size_t>(s)]))
                    set(i, s);
    };
    auto model = [](const SlotPad& p, const XInputSlot& x) { return x.connected && hasModel(x) && sameModel(p, x); };
    // No model, or one that none of the game's pads has.
    auto unclaimed = [&](const SlotPad&, const XInputSlot& x) {
        return x.connected && (!hasModel(x) || std::none_of(listed.begin(), listed.end(), [&](const SlotPad& l) { return sameModel(l, x); }));
    };
    auto empty = [](const SlotPad&, const XInputSlot& x) { return !x.connected; };
    pass(true, model);
    pass(false, model);
    pass(true, unclaimed);
    pass(false, unclaimed);
    pass(true, empty);
    pass(false, empty);
    return out;
}

std::string pathModel(std::string_view path) {
    // \\?\hid#vid_1532&pid_0a5f&mi_00&ig_00#7&1a2b3c&0&0000#{4d1e55b2-...}
    const std::size_t a = path.find('#');
    if (a == std::string_view::npos)
        return {};
    const std::size_t b = path.find('#', a + 1);
    return std::string(path.substr(a + 1, b == std::string_view::npos ? b : b - a - 1));
}

} // namespace tl
