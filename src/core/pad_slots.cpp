#include "core/pad_slots.h"

#include "core/binder.h"

#include <algorithm>
#include <charconv>
#include <cstdio>
#include <optional>

namespace tl {

namespace {

constexpr int kSlots = 4;

template <class A, class B> bool sameModel(const A& a, const B& b) { return a.vid == b.vid && a.pid == b.pid; }
bool hasModel(const XInputSlot& s) { return s.vid || s.pid; }
template <class A> bool steamsOwn(const A& a) { return a.vid == 0x28de && a.pid == 0x11ff; }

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
        p.asleep = p.duplicate = p.behindSteam = false;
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
    // Steam only makes a virtual pad that is connected, so it comes first for a slot with no model.
    for (const bool exact : {true, false})
        eachFree([&](int s, const XInputSlot& x) {
            if (!hasModel(x))
                give(s, exact, [](const PadDevice& p) { return steamsOwn(p); });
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
    const bool steam = std::any_of(pads.begin(), pads.end(), [](const PadDevice& p) { return p.xinputPath && steamsOwn(p); });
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
        p.behindSteam = p.asleep && steam && !steamsOwn(p);
    }
}

int playerRank(const PadDevice& p) {
    // Slot unknown: as listed, which is how the game numbers them.
    return p.behindSteam ? kSlots + 3 : p.asleep ? kSlots + 2 : !p.xinputPath ? kSlots + 1 : p.slot >= 0 ? p.slot : kSlots;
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
    auto steams = [](const SlotPad& p, const XInputSlot& x) { return x.connected && !hasModel(x) && steamsOwn(p); };  // as in assignSlots
    auto empty = [](const SlotPad&, const XInputSlot& x) { return !x.connected; };
    pass(true, model);
    pass(false, model);
    pass(true, steams);
    pass(false, steams);
    pass(true, unclaimed);
    pass(false, unclaimed);
    pass(true, empty);
    pass(false, empty);
    return out;
}

std::string plannedText(const std::vector<PlannedPad>& players) {
    std::string t;
    for (const PlannedPad& p : players) {
        char buf[16];
        std::snprintf(buf, sizeof buf, "%c %04x:%04x ", p.keyboard ? 'k' : p.xinput ? 'x' : 'd', p.vid, p.pid);
        t += (t.empty() ? "" : ";") + std::string(buf) + p.id.toString();
    }
    return t;
}

std::vector<PlannedPad> parsePlanned(std::string_view text) {
    constexpr std::size_t kHead = 12, kEntry = kHead + 36;  // "x 1532:0a5f " and the id
    std::vector<PlannedPad> out;
    while (!text.empty()) {
        const std::string_view e = text.substr(0, kEntry);
        PlannedPad p;
        const char* s = e.data();
        const auto number = [&](std::size_t at, std::uint16_t& v) {
            const auto r = std::from_chars(s + at, s + at + 4, v, 16);
            return r.ec == std::errc{} && r.ptr == s + at + 4;
        };
        if (e.size() != kEntry || (e[0] != 'x' && e[0] != 'd' && e[0] != 'k') || e[1] != ' ' || e[6] != ':' || e[11] != ' ' || !number(2, p.vid) || !number(7, p.pid))
            return {};
        const std::optional<Guid> id = Guid::parse(e.substr(kHead));
        if (!id || (text.size() > kEntry && text[kEntry] != ';'))
            return {};
        p.id = *id;
        p.xinput = e[0] == 'x';
        p.keyboard = e[0] == 'k';
        out.push_back(p);
        text.remove_prefix(std::min(text.size(), kEntry + 1));
    }
    return out;
}

namespace {

// The pads that can have a player, in order.
std::vector<int> playable(const std::vector<PadDevice>& game) {
    std::vector<int> order;
    for (int i = 0; i < static_cast<int>(game.size()); ++i)
        if (!game[static_cast<std::size_t>(i)].duplicate)
            order.push_back(i);
    const auto rank = [&](int i) { return playerRank(game[static_cast<std::size_t>(i)]); };
    std::stable_sort(order.begin(), order.end(), [&](int a, int b) { return rank(a) < rank(b); });
    return order;
}

} // namespace

std::vector<PadChoice> choosePads(const std::vector<PlannedPad>& players, const std::vector<PadDevice>& game) {
    std::vector<PadChoice> out(players.size());
    std::vector<bool> taken(game.size(), false);
    const std::vector<int> order = playable(game);
    // First with the pads that are awake, then with those asleep, then with those behind Steam's.
    const auto level = [](const PadDevice& g) { return g.behindSteam ? 2 : g.asleep ? 1 : 0; };
    const auto pass = [&](int at, auto&& fits) {
        for (std::size_t i = 0; i < players.size(); ++i)
            for (const int d : order) {
                const PadDevice& g = game[static_cast<std::size_t>(d)];
                if (out[i].pad >= 0 || taken[static_cast<std::size_t>(d)] || level(g) != at || !fits(players[i], g))
                    continue;
                out[i] = {d, !players[i].keyboard && players[i].xinput == g.xinputPath && (g.xinputPath || sameModel(players[i], g))};
                taken[static_cast<std::size_t>(d)] = true;
            }
    };
    for (const int at : {0, 1, 2}) {
        pass(at, [](const PlannedPad& p, const PadDevice& g) { return p.id == g.instance; });
        pass(at, [](const PlannedPad& p, const PadDevice& g) { return p.xinput == g.xinputPath && sameModel(p, g); });
        pass(at, [](const PlannedPad& p, const PadDevice& g) { return p.xinput && g.xinputPath; });
        pass(at, [&](const PlannedPad& p, const PadDevice&) { return !p.keyboard || at == 0; });
    }
    return out;
}

std::vector<int> padsLeft(const std::vector<PadChoice>& chosen, const std::vector<PadDevice>& game) {
    std::vector<int> left = playable(game);
    std::erase_if(left, [&](int d) { return std::any_of(chosen.begin(), chosen.end(), [&](const PadChoice& c) { return c.pad == d; }); });
    return left;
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
