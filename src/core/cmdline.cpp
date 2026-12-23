#include "core/cmdline.h"

namespace tl {

std::wstring quoteArg(const std::wstring& arg) {
    if (!arg.empty() && arg.find_first_of(L" \t\n\v\"") == std::wstring::npos)
        return arg;
    std::wstring out = L"\"";
    std::size_t backslashes = 0;
    for (wchar_t c : arg) {
        if (c == L'\\') {
            ++backslashes;
            continue;
        }
        if (c == L'"') {
            out.append(backslashes * 2 + 1, L'\\');
        } else {
            out.append(backslashes, L'\\');
        }
        backslashes = 0;
        out += c;
    }
    out.append(backslashes * 2, L'\\');  // so they don't escape the closing quote
    out += L'"';
    return out;
}

std::wstring buildCommandLine(const std::wstring& program, const std::vector<std::wstring>& args) {
    std::wstring out = L"\"" + program + L"\"";
    for (const std::wstring& a : args)
        out += L" " + quoteArg(a);
    return out;
}

} // namespace tl
