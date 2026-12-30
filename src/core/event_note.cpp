#include "core/event_note.h"

#include <algorithm>
#include <cctype>
#include <vector>

namespace tl {

namespace {

std::string lower(std::string_view s) {
    std::string r(s);
    std::transform(r.begin(), r.end(), r.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    return r;
}

// What is between `from` and `to`, or "".
std::string_view between(std::string_view s, std::string_view from, std::string_view to) {
    const auto a = s.find(from);
    if (a == std::string_view::npos)
        return {};
    const auto b = s.find(to, a + from.size());
    return b == std::string_view::npos ? std::string_view() : s.substr(a + from.size(), b - a - from.size());
}

// The text of an element, whatever attributes it has.
std::string_view element(std::string_view s, std::string_view name) {
    const std::string open = "<" + std::string(name);
    const auto a = s.find(open);
    if (a == std::string_view::npos)
        return {};
    const auto b = s.find('>', a);
    return b == std::string_view::npos || s[b - 1] == '/' ? std::string_view() : between(s.substr(b), ">", "</");
}

std::string plain(std::string_view s) {
    std::string r(s);
    for (const auto& [code, c] : {std::pair<std::string_view, char>{"&amp;", '&'}, {"&apos;", '\''}, {"&quot;", '"'}})
        for (auto at = r.find(code); at != std::string::npos; at = r.find(code, at + 1))
            r.replace(at, code.size(), 1, c);
    return r;
}

std::vector<std::string> data(std::string_view xml) {
    std::vector<std::string> out;
    for (auto at = xml.find("<Data"); at != std::string_view::npos && out.size() < 32; at = xml.find("<Data", at + 5)) {
        const auto end = xml.find('>', at);
        if (end == std::string_view::npos)
            break;
        out.push_back(xml[end - 1] == '/' ? std::string() : plain(between(xml.substr(end), ">", "</Data>")));
    }
    return out;
}

} // namespace

EventNote eventNote(std::string_view xml, std::string_view gameDir) {
    EventNote n;
    std::string_view provider = between(xml, "<Provider Name='", "'");
    if (provider.empty())
        provider = between(xml, "<Provider Name=\"", "\"");
    n.time = between(xml, "SystemTime='", "'");
    if (n.time.empty())
        n.time = between(xml, "SystemTime=\"", "\"");
    const std::string_view id = element(xml, "EventID");
    const std::vector<std::string> d = data(xml);
    const auto at = [&](std::size_t i) { return i < d.size() ? d[i] : std::string(); };

    const std::string app = lower(at(0));
    bool ours = app == "asn_app_pcdx9_final.exe" || app == "transformedupscaler.exe";
    if (app == "launcher.exe") // only if it's known to be another program's
        ours = std::none_of(d.begin(), d.end(), [&](const std::string& s) {
            const std::string p = lower(s);
            return p.size() > 13 && p.ends_with("\\launcher.exe") && p != lower(gameDir) + "\\launcher.exe";
        });

    if (provider == "Application Error" && id == "1000" && ours)
        n.text = at(0) + " crashed: " + at(6) + " in " + at(3) + "+0x" + at(7);
    else if (provider == "Application Hang" && id == "1002" && ours)
        n.text = at(0) + " stopped responding";
    else if (provider == "Display" && id == "4101")
        n.text = "the graphics driver " + at(0) + " stopped responding and was started again";
    else if (provider == "Windows Error Reporting" && at(2) == "LiveKernelEvent")
        n.text = "a fault in a driver: LiveKernelEvent " + at(5) + (at(5) == "141" || at(5) == "117" ? ", the graphics card stopped responding" : "");
    return n;
}

} // namespace tl
