#pragma once
// `Launcher.exe --report`: what the launcher sees, as plain text for a bug report.

#include "app/profile.h"

#include <string>

namespace tl {

// Asks DirectInput, WMI and D3D9, so it takes a moment.
std::string diagnosticsReport(const Profile& profile);

} // namespace tl
