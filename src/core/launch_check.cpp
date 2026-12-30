#include "core/launch_check.h"

namespace tl {

PatchReach patchReach(std::string_view log) {
    const auto has = [log](std::string_view s) { return log.find(s) != std::string_view::npos; };
    if (log.empty())
        return PatchReach::Nothing;
    // src/fix/fix.cpp writes these.
    if (has("the game is left unpatched") || has("switched off in TransformedFix.ini"))
        return PatchReach::LeftAlone;
    if (has("] device 00000000"))
        return PatchReach::Device;
    if (has("] device "))
        return PatchReach::NoDevice;
    return has("online play: blocked at start") ? PatchReach::Settings : PatchReach::Loaded;
}

const char* patchReachText(PatchReach r) {
    switch (r) {
    case PatchReach::Nothing: return "it never loaded";
    case PatchReach::Loaded: return "it loaded, but the game never came to its hooks";
    case PatchReach::Settings: return "the game is patched, but has made no Direct3D device";
    case PatchReach::NoDevice: return "the game is patched, but couldn't make its Direct3D device";
    case PatchReach::Device: return "at work";
    case PatchReach::LeftAlone: return "it left the game as shipped";
    }
    return "?";
}

bool logIsFrom(std::string_view log, unsigned long pid) {
    const std::string_view first = log.substr(0, log.find('\n'));
    const std::string want = ", pid " + std::to_string(pid);
    const auto k = first.find(want);
    if (k == std::string_view::npos)
        return false;
    const std::string_view after = first.substr(k + want.size());
    return after.empty() || after.front() < '0' || after.front() > '9';
}

std::string lastLogLine(std::string_view log) {
    while (!log.empty() && (log.back() == '\n' || log.back() == '\r'))
        log.remove_suffix(1);
    if (const auto k = log.find_last_of('\n'); k != std::string_view::npos)
        log.remove_prefix(k + 1);
    if (!log.empty() && log.front() == '[')
        if (const auto k = log.find("] "); k != std::string_view::npos)
            log.remove_prefix(k + 2);
    return std::string(log);
}

std::string antialiasingLine(std::string_view log) {
    constexpr std::string_view kStart = "] anti-aliasing: ";
    const auto k = log.rfind(kStart);
    if (k == std::string_view::npos)
        return "";
    std::string_view line = log.substr(k + 2);
    line = line.substr(0, line.find_first_of("\r\n"));
    std::string_view first = log.substr(0, log.find_first_of("\r\n")); // "[1] Transformed Fix 0.7.5, pid 312, 2026-12-31 02:51:15"
    const auto comma = first.rfind(", ");
    const std::string_view when = comma == std::string_view::npos ? "" : first.substr(comma + 2);
    return std::string(when) + (when.empty() ? "" : ", ") + std::string(line);
}

} // namespace tl
