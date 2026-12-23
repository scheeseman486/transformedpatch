#pragma once

#include <string>
#include <vector>

namespace tl {

// Quotes one argument so CommandLineToArgvW and the C runtime read it back unchanged.
std::wstring quoteArg(const std::wstring& arg);
// "program" arg1 arg2 ..., each argument quoted as needed.
std::wstring buildCommandLine(const std::wstring& program, const std::vector<std::wstring>& args);

} // namespace tl
