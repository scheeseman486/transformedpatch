#include "core/pad_identity.h"

// SDL's own model table (Valve's, zlib licence), read from SDL's source.
#include "joystick/controller_type.h"
#include "joystick/controller_list.h"

#include <algorithm>
#include <charconv>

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

const char* padFamilyName(PadFamily f) {
    switch (f) {
    case PadFamily::PlayStation: return "PlayStation 5";
    case PadFamily::PlayStation4: return "PlayStation";
    case PadFamily::Nintendo: return "Nintendo";
    case PadFamily::NintendoSteam: return "Nintendo (Steam layout)";
    default: return "Xbox";
    }
}

bool isSteamPad(std::uint16_t vid, std::uint16_t pid) { return vid == 0x28de && pid == 0x11ff; }

const SteamVirtualPad* steamPadFor(std::uint16_t vid, std::uint16_t pid, int igSlot,
                                   const std::vector<SteamVirtualPad>& slots) {
    int slot = -1;
    if (vid == 0x045e && pid == 0x028e)
        slot = igSlot - 1;
    else if (isSteamPad(vid, pid))
        slot = igSlot;
    if (slot < 0)
        return nullptr;
    for (const SteamVirtualPad& s : slots)
        if (s.slot == slot)
            return &s;
    return nullptr;
}

PadFamily padFamily(std::uint16_t vid, std::uint16_t pid) {
    // The Joy-Cons, which SDL picks out by ID rather than from the table (Switch and Switch 2).
    if (vid == 0x057e)
        for (const int joyCon : {0x2006, 0x2007, 0x2008, 0x200e, 0x2066, 0x2067, 0x2068})
            if (pid == joyCon)
                return PadFamily::Nintendo;
    for (const ControllerDescription_t& c : arrControllers) {
        if (c.m_unDeviceID != MAKE_CONTROLLER_ID(vid, pid))
            continue;
        switch (c.m_eControllerType) {
        case k_eControllerType_PS3Controller:
        case k_eControllerType_PS4Controller:
        case k_eControllerType_XInputPS4Controller: return PadFamily::PlayStation4;
        case k_eControllerType_PS5Controller:
        case k_eControllerType_PS5EdgeController: return PadFamily::PlayStation;
        case k_eControllerType_SwitchProController:
        case k_eControllerType_SwitchInputOnlyController:
        case k_eControllerType_XInputSwitchController:
        case k_eControllerType_SwitchJoyConLeft:
        case k_eControllerType_SwitchJoyConRight:
        case k_eControllerType_SwitchJoyConPair: return PadFamily::Nintendo;
        default: return PadFamily::Xbox;
        }
    }
    return PadFamily::Xbox;
}

PadFamily throughSteam(PadFamily f) { return f == PadFamily::Nintendo ? PadFamily::NintendoSteam : f; }

PadFamily padFamily(std::uint16_t vid, std::uint16_t pid, const SteamVirtualPad* steam) {
    if (!steam)
        return padFamily(vid, pid);
    if (steam->type == "ps5")
        return PadFamily::PlayStation;
    if (steam->type.starts_with("ps"))
        return PadFamily::PlayStation4;
    if (steam->type.starts_with("switch") || steam->type.starts_with("joycon"))
        return PadFamily::NintendoSteam;
    return throughSteam(padFamily(steam->vid, steam->pid));
}

} // namespace tl
