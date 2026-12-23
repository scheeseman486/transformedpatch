#pragma once

#include <string>

namespace tl {

// Steam's language name ("english", "german", ...) from HKCU\Software\Valve\Steam, or "".
std::string steamLanguage();
// The user's Windows UI language (a LANGID).
unsigned osLanguage();

} // namespace tl
