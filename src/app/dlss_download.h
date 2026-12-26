#pragma once
// Nvidia's DLSS library isn't ours to ship: its licence lets Nvidia's own copy be downloaded, so the
// launcher gets it from Nvidia's GitHub when the player asks (Display), and checks it.

#include "racers/install.h"

#include <string>

namespace tl {

inline constexpr int kDlssMegabytes = 59;
inline constexpr const wchar_t* kDlssLicencePage = L"https://github.com/NVIDIA/DLSS/blob/v310.9.16/LICENSE.txt";

// Puts nvngx_dlss.dll into the game's upscalers folder. For a worker thread. "" on success,
// racers::kCancelled, or a short message for the user; then nothing is left behind.
std::string installDlss(const std::wstring& upscalersDir, racers::ImportProgress& progress);

} // namespace tl
