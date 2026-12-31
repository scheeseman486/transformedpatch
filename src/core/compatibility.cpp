#include "core/compatibility.h"

#include <cctype>

namespace tl {

namespace {

// "SP3", "RTM", "R2SP1", and all of them also as "RTMVersionLie", the part of a mode that only changes the version.
bool endsMode(std::string_view s) {
    constexpr std::string_view kLie = "VERSIONLIE";
    if (s.ends_with(kLie))
        s.remove_suffix(kLie.size());
    if (s.starts_with("R2"))
        s.remove_prefix(2);
    return s.empty() || s == "RTM" || (s.size() == 3 && s.starts_with("SP") && s[2] >= '0' && s[2] <= '9');
}

const char* modeName(std::string_view word) {
    static const struct { std::string_view mode; const char* name; } kModes[] = {
        {"WIN95", "Windows 95"}, {"WIN98", "Windows 98"}, {"WIN98SE", "Windows 98"}, {"WINME", "Windows Me"}, {"NT4", "Windows NT 4"},
        {"WIN2000", "Windows 2000"}, {"WIN2K", "Windows 2000"}, {"WINXP", "Windows XP"}, {"WINSRV03", "Windows Server 2003"},
        {"WIN2K3", "Windows Server 2003"}, {"VISTA", "Windows Vista"}, {"WINSRV08", "Windows Server 2008"}, {"WIN7", "Windows 7"},
        {"WIN8", "Windows 8"}, {"WIN81", "Windows 8.1"}};
    for (const auto& m : kModes)
        if (word.starts_with(m.mode) && endsMode(word.substr(m.mode.size())))
            return m.name;
    return nullptr;
}

std::string versionName(WindowsVersion v) {
    static const struct { unsigned major, minor; const char* name; } kNames[] = {
        {4, 0, "Windows 95"}, {4, 10, "Windows 98"}, {4, 90, "Windows Me"}, {5, 0, "Windows 2000"}, {5, 1, "Windows XP"},
        {5, 2, "Windows Server 2003"}, {6, 0, "Windows Vista"}, {6, 1, "Windows 7"}, {6, 2, "Windows 8"}, {6, 3, "Windows 8.1"}};
    for (const auto& n : kNames)
        if (n.major == v.major && n.minor == v.minor)
            return n.name;
    return "Windows " + std::to_string(v.major) + "." + std::to_string(v.minor);
}

} // namespace

std::string pretendedWindows(std::string_view settings) {
    std::string word;
    bool file = false;  // in "<some.dll>", which some settings have: it can be called anything
    for (std::size_t i = 0; i <= settings.size(); ++i) {
        const unsigned char c = i < settings.size() ? static_cast<unsigned char>(settings[i]) : ' ';
        file = c == '<' || (file && c != '>');
        if (file || !std::isspace(c)) {
            // Signs in front, as in "~^ WIN7RTM" or "$WIN7RTM", say who set it.
            if (!word.empty() || std::isalnum(c) || file)
                word += static_cast<char>(std::toupper(c));
            continue;
        }
        if (const char* name = modeName(word))
            return name;
        word.clear();
    }
    return "";
}

CompatibilityModes compatibilityModes(const CompatibilityFacts& f) {
    CompatibilityModes m;
    m.parent = f.parent;
    const bool differs = f.told.major && f.real.major && (f.told.major != f.real.major || f.told.minor != f.real.minor);
    m.launcher = differs ? versionName(f.told) : pretendedWindows(f.applied);
    const bool all = !pretendedWindows(f.launcherAll).empty();
    m.launcherOwn = !m.launcher.empty() && (all || !pretendedWindows(f.launcherUser).empty());
    m.game = pretendedWindows(f.gameUser);
    const std::string gameAll = pretendedWindows(f.gameAll);
    if (m.game.empty())
        m.game = gameAll;
    m.forAll = (m.launcherOwn && all) || !gameAll.empty();
    return m;
}

std::string compatibilityText(const CompatibilityModes& m) {
    if (!m.any())
        return "";
    std::string s = "Windows runs the ";
    if (m.launcher.empty())
        s += "game in " + m.game + " mode.";
    else if (m.game == m.launcher)
        s += "launcher and the game in " + m.launcher + " mode.";
    else
        s += "launcher in " + m.launcher + " mode, and the game " + (m.game.empty() ? "with it" : "in both that and " + m.game + " mode") + ".";
    if (!m.launcher.empty())  // only the launcher was ever seen to close
        s += " The launcher may close when run with this setting.";
    if (!m.launcher.empty() && !m.launcherOwn)
        s += " The launcher's mode isn't its own setting, so it most likely comes from " + (m.parent.empty() ? "the program that" : m.parent + ", which") +
             " started it. Look in that program's Properties, under Compatibility.";
    if (m.own()) {
        const std::string launcher = m.launcherOwn ? "Launcher.exe" : "", game = m.game.empty() ? "" : "ASN_App_PcDx9_Final.exe";
        s += std::string(" To turn ") + (m.launcher.empty() || m.launcherOwn ? "it off" : "off the game's mode") + ", open the Properties of " + launcher +
             (launcher.empty() || game.empty() ? "" : " and ") + game + " in Windows. On the Compatibility tab, " +
             (m.forAll ? "click \"Change settings for all users\" and " : "") +
             "clear \"Run this program in compatibility mode\", then start the launcher again.";
    }
    return s;
}

} // namespace tl
