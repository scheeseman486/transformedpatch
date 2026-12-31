#pragma once
// The note that FSR or DLSS is being started, for the next start to find if this one hangs: see core/upscaler_trial.h.
#include <string>
#include "upscale.h"

namespace trial_note {

// Why the player's choice stays off this time, such as "FSR 4 stopped working in the last game", or "". Before the rest.
std::string install(const std::wstring& file, int upscaler, int fsrVersion);
void put(upscale::Trial t, const char* name); // from any thread
void quit();                // the game is ending in the usual way

} // namespace trial_note
