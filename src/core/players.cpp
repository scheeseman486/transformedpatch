#include "core/players.h"

#include <algorithm>
#include <charconv>
#include <cstdio>

namespace tl {

namespace {

std::string_view trim(std::string_view s) {
    while (!s.empty() && (s.front() == ' ' || s.front() == '\t'))
        s.remove_prefix(1);
    while (!s.empty() && (s.back() == ' ' || s.back() == '\t' || s.back() == '\r'))
        s.remove_suffix(1);
    return s;
}

std::uint16_t parseHex16(std::string_view s) {
    if (s.size() > 2 && s[0] == '0' && (s[1] == 'x' || s[1] == 'X'))
        s.remove_prefix(2);
    unsigned v = 0;
    std::from_chars(s.data(), s.data() + s.size(), v, 16);
    return static_cast<std::uint16_t>(v);
}

char lower(char c) { return c >= 'A' && c <= 'Z' ? static_cast<char>(c - 'A' + 'a') : c; }

} // namespace

std::vector<SteamVirtualPad> parseSteamVirtualPads(std::string_view text) {
    std::vector<SteamVirtualPad> out;
    std::size_t pos = 0;
    while (pos < text.size()) {
        std::size_t end = text.find('\n', pos);
        if (end == std::string_view::npos)
            end = text.size();
        const std::string_view line = trim(text.substr(pos, end - pos));
        pos = end + 1;
        if (line.size() > 6 && line.front() == '[' && line.back() == ']' && line.substr(1, 5) == "slot ") {
            SteamVirtualPad p;
            const std::string_view n = trim(line.substr(6, line.size() - 7));
            std::from_chars(n.data(), n.data() + n.size(), p.slot);
            out.push_back(std::move(p));
            continue;
        }
        const std::size_t eq = line.find('=');
        if (out.empty() || eq == std::string_view::npos)
            continue;
        const std::string_view key = trim(line.substr(0, eq)), value = trim(line.substr(eq + 1));
        SteamVirtualPad& p = out.back();
        if (key == "name")
            p.name = std::string(value);
        else if (key == "VID")
            p.vid = parseHex16(value);
        else if (key == "PID")
            p.pid = parseHex16(value);
        else if (key == "type")
            p.type = std::string(value);
    }
    std::erase_if(out, [](const SteamVirtualPad& p) { return p.slot < 0; });
    return out;
}

int igSlotFromPath(std::string_view path) {
    for (std::size_t i = 0; i + 5 <= path.size(); ++i) {
        if (lower(path[i]) != 'i' || lower(path[i + 1]) != 'g' || path[i + 2] != '_')
            continue;
        unsigned v = 0;
        const auto r = std::from_chars(path.data() + i + 3, path.data() + i + 5, v, 16);
        if (r.ec == std::errc{} && r.ptr == path.data() + i + 5)
            return static_cast<int>(v);
    }
    return -1;
}

const SteamVirtualPad* steamPadFor(const PadDevice& d, const std::vector<SteamVirtualPad>& slots) {
    if (d.vid != 0x045e || d.pid != 0x028e || d.igSlot < 1)
        return nullptr;
    for (const SteamVirtualPad& s : slots)
        if (s.slot == d.igSlot - 1)
            return &s;
    return nullptr;
}

PadWarnings warningsFor(const PadDevice& d, const BindResult& r, bool wmiWorks) {
    PadWarnings w;
    if (r.sharedTriggers)
        w.warning = "Triggers share one axis. Drifting won't work.";
    if (!r.missing.empty()) {
        if (!w.warning.empty())
            w.warning += '\n';
        w.warning += "Not available: ";
        for (std::size_t i = 0; i < r.missing.size(); ++i) {
            if (i)
                w.warning += ", ";
            w.warning += raceControlName(r.missing[i]);
        }
        w.warning += '.';
    }
    if (r.menuMismatch) {
        if (!w.warning.empty())
            w.warning += '\n';
        w.warning += "Menu buttons don't match the game's prompts.";
    }
    if (!w.warning.empty() && !d.xinputPath) {
        if (wmiWorks)
            w.fixes.push_back("Turn on Steam Input for this controller.");
        w.fixes.push_back(w.fixes.empty() ? "Switch it to XInput mode, if it has one: an X/D switch or a button combo."
                                          : "Or switch it to XInput mode, if it has one: an X/D switch or a button combo.");
    }
    if (!r.layoutKnown)
        w.note = "Unknown layout. Check its bindings.";
    else if (r.triggerButtons)
        w.note = "Triggers work as on/off buttons.";
    return w;
}

std::vector<int> playerOrder(const std::vector<PadDevice>& pads, int launching) {
    std::vector<int> order;
    if (launching >= 0 && launching < static_cast<int>(pads.size()))
        order.push_back(launching);
    for (int pass = 0; pass < 2; ++pass)
        for (int i = 0; i < static_cast<int>(pads.size()); ++i)
            if (pads[static_cast<std::size_t>(i)].xinputPath == (pass == 0) && i != launching)
                order.push_back(i);
    if (order.size() > 4)
        order.resize(4);
    return order;
}

namespace {

// The old launcher also put Right Ctrl on Fire and Right Shift on Accelerate, as second
// entries; the launcher writes one key per channel.
constexpr int kDefaultDigital[vbutton::Count] = {
    0, 0, 0, 0,  // the D-pad
    0x29,        // Start (Pause): Escape
    0, 0, 0, 0, 0, 0,
    0x15,  // R3 (push to talk): R
    0x08,  // A (Fire): E
    0x14,  // X (Rear view): Q
    0x09,  // Y (Team weapon): F
    0,
};
constexpr int kDefaultAnalogue[action::Count] = {
    0x50, 0x4F, 0x52, 0x51,  // arrow keys: left, right, up, down
    0x04, 0x07,              // Roll: A, D
    0x1A, 0x16,              // Flip: W, S
    0x2C,                    // Drift / Brake: Space
    0xE1,                    // Accelerate: Left Shift
};

constexpr const char* kKeysSection = "keyboard";

} // namespace

bool CustomKeys::empty() const {
    auto none = [](const auto& arr) { return std::all_of(arr.begin(), arr.end(), [](const auto& e) { return !e; }); };
    return none(digital) && none(analogue);
}

CustomKeys readCustomKeys(const Ini& ini) {
    CustomKeys c;
    auto read = [&](char kind, int n, auto& arr) {
        for (int i = 0; i < n; ++i) {
            char key[16];
            std::snprintf(key, sizeof key, "%c%d", kind, i);
            const auto v = ini.get(kKeysSection, key);
            if (!v)
                continue;
            if (*v == "none") {
                arr[static_cast<std::size_t>(i)] = 0;
                continue;
            }
            int usage = 0;
            const std::string_view t = *v;
            if (t.size() > 2 && t[0] == '0' && (t[1] == 'x' || t[1] == 'X')) {
                const auto r = std::from_chars(t.data() + 2, t.data() + t.size(), usage, 16);
                if (r.ec == std::errc{} && r.ptr == t.data() + t.size() && usage > 0 && usage < 0x100)
                    arr[static_cast<std::size_t>(i)] = usage;
            }
        }
    };
    read('d', vbutton::Count, c.digital);
    read('a', action::Count, c.analogue);
    return c;
}

void writeCustomKeys(Ini& ini, const CustomKeys& keys) {
    ini.removeSection(kKeysSection);
    auto write = [&](char kind, const auto& arr) {
        for (std::size_t i = 0; i < arr.size(); ++i) {
            if (!arr[i])
                continue;
            char key[16], value[16];
            std::snprintf(key, sizeof key, "%c%d", kind, static_cast<int>(i));
            std::snprintf(value, sizeof value, "0x%02x", *arr[i]);
            ini.set(kKeysSection, key, *arr[i] ? std::string(value) : std::string("none"));
        }
    };
    write('d', keys.digital);
    write('a', keys.analogue);
}

int defaultKey(bool digital, int channel) {
    if (channel < 0)
        return 0;
    if (digital)
        return channel < vbutton::Count ? kDefaultDigital[channel] : 0;
    return channel < action::Count ? kDefaultAnalogue[channel] : 0;
}

VirtualPad keyboardPad(const CustomKeys& custom) {
    VirtualPad v;
    auto fill = [](auto& out, const auto& defaults, const auto& overrides) {
        for (std::size_t i = 0; i < out.size(); ++i) {
            const int usage = overrides[i].value_or(defaults[i]);
            if (usage)
                out[i] = Binding{kSysKeyboard, usage, true, false};
        }
    };
    fill(v.digital, kDefaultDigital, custom.digital);
    fill(v.analogue, kDefaultAnalogue, custom.analogue);
    return v;
}

ControllerConfig makeControllerConfig(const std::vector<PlayerBinding>& players,
                                      const std::optional<VirtualPad>& keyboard) {
    if (players.empty() && keyboard)
        return makeControllerConfig({{kSysKeyboard, *keyboard}}, std::nullopt);
    ControllerConfig c;
    const std::size_t n = std::min<std::size_t>(players.size(), 4);
    c.numDevices = static_cast<int>(n);
    for (std::size_t i = 0; i < n; ++i) {
        c.menuDevice[i] = players[i].device;
        c.pads[i] = players[i].pad;
    }
    return c;
}

std::vector<int> matchSdlPads(const std::vector<SdlPadId>& sdl, const std::vector<PadDevice>& devices,
                              const std::vector<SteamVirtualPad>& slots) {
    std::vector<int> out(sdl.size(), -1);
    std::vector<bool> taken(devices.size(), false);
    auto take = [&](std::size_t s, auto&& fits) {
        for (std::size_t d = 0; d < devices.size(); ++d)
            if (!taken[d] && fits(devices[d])) {
                taken[d] = true;
                out[s] = static_cast<int>(d);
                return;
            }
    };
    for (std::size_t s = 0; s < sdl.size(); ++s)
        take(s, [&](const PadDevice& d) { return d.vid == sdl[s].vid && d.pid == sdl[s].pid; });
    for (std::size_t s = 0; s < sdl.size(); ++s)
        if (out[s] < 0 && sdl[s].vid == 0x28de && sdl[s].pid == 0x11ff)
            take(s, [&](const PadDevice& d) { return steamPadFor(d, slots) != nullptr; });
    return out;
}

} // namespace tl
