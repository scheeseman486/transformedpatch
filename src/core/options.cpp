#include "core/options.h"

#include <cwctype>
#include <string_view>

namespace tl {

namespace {

bool equalsNoCase(const std::wstring& a, const wchar_t* b) {
    std::size_t i = 0;
    for (; i < a.size() && b[i]; ++i)
        if (std::towlower(a[i]) != std::towlower(b[i]))
            return false;
    return i == a.size() && b[i] == 0;
}

bool parseInt(std::wstring_view s, int& out) {
    if (s.empty() || s.size() > 6)
        return false;
    out = 0;
    for (wchar_t c : s) {
        if (c < L'0' || c > L'9')
            return false;
        out = out * 10 + (c - L'0');
    }
    return true;
}

bool parseSize(const std::wstring& s, int& w, int& h) {
    const auto x = s.find_first_of(L"xX");
    if (x == std::wstring::npos)
        return false;
    const std::wstring_view v = s;
    return parseInt(v.substr(0, x), w) && parseInt(v.substr(x + 1), h) && w > 0 && h > 0;
}

} // namespace

Options parseOptions(std::span<const std::wstring> args) {
    Options o;
    for (std::size_t i = 0; i < args.size(); ++i) {
        const std::wstring& a = args[i];
        const bool hasValue = i + 1 < args.size();
        if (equalsNoCase(a, L"Default")) {
            o.command = Command::Default;
        } else if (equalsNoCase(a, L"--launch")) {
            o.command = Command::Launch;
            o.unpatched = false;
        } else if (equalsNoCase(a, L"--launch-unpatched")) {
            o.command = Command::Launch;
            o.unpatched = true;
        } else if (equalsNoCase(a, L"--licenses") || equalsNoCase(a, L"--licences")) {
            o.command = Command::Licenses;
        } else if (equalsNoCase(a, L"--version")) {
            o.command = Command::Version;
        } else if (equalsNoCase(a, L"--report")) {
            o.command = Command::Report;
        } else if (equalsNoCase(a, L"--game-dir") && hasValue) {
            o.gameDir = args[++i];
        } else if (equalsNoCase(a, L"--screenshot") && hasValue) {
            o.screenshot = args[++i];
        } else if (equalsNoCase(a, L"--page") && hasValue) {
            o.page = args[++i];
        } else if (equalsNoCase(a, L"--size") && hasValue && parseSize(args[i + 1], o.width, o.height)) {
            ++i;
        } else {
            o.gameArgs.push_back(a);
        }
    }
    return o;
}

} // namespace tl
