#include "core/compatibility.h"

#include <algorithm>
#include <cctype>

namespace tl {

std::string pretendedWindows(std::string_view settings) {
    static const struct { std::string_view mode; const char* name; } kModes[] = {
        {"WIN95", "Windows 95"}, {"WIN98", "Windows 98"}, {"WINME", "Windows Me"}, {"NT4", "Windows NT 4"}, {"WIN2000", "Windows 2000"},
        {"WINXP", "Windows XP"}, {"WINSRV03", "Windows Server 2003"}, {"VISTA", "Windows Vista"}, {"WINSRV08", "Windows Server 2008"},
        {"WIN7", "Windows 7"}, {"WIN81", "Windows 8.1"}, {"WIN8", "Windows 8"}};
    std::string word;
    const auto known = [&]() -> const char* {
        for (const auto& m : kModes)
            if (word.starts_with(m.mode))
                return m.name;
        return nullptr;
    };
    for (std::size_t i = 0; i <= settings.size(); ++i) {
        const unsigned char c = i < settings.size() ? static_cast<unsigned char>(settings[i]) : ' ';
        if (std::isalnum(c)) {
            word += static_cast<char>(std::toupper(c));
            continue;
        }
        if (const char* name = known())
            return name;
        word.clear();
    }
    return "";
}

std::string compatibilityText(const CompatibilityModes& m) {
    std::string s;
    if (!m.launcher.empty() && m.launcher == m.game)
        s = "Windows runs the launcher and the game in " + m.launcher + " mode.";
    else if (!m.launcher.empty())
        s = "Windows runs the launcher in " + m.launcher + " mode" + (m.game.empty() ? "." : " and the game in " + m.game + " mode.");
    else if (!m.game.empty())
        s = "Windows runs the game in " + m.game + " mode.";
    else if (!m.inherited.empty())
        return "Steam, or what else started the launcher, runs in " + m.inherited + " mode and passes it on. The launcher or the game can close by itself then. "
               "To turn it off: Steam's shortcut, Properties, Compatibility.";
    else
        return "";
    const bool both = !m.launcher.empty() && !m.game.empty();
    return s + (both ? " They can close by themselves then." : " It can close by itself then.") + " To turn it off, clear \"Run this program in compatibility mode\" and start the launcher again.";
}

} // namespace tl
