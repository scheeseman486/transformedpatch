#pragma once
// How the start of FSR or DLSS went. A graphics card that hangs on their first picture takes the game with it, so the
// patch notes down that it's about to try, and rubs it out once pictures come back. If the note is still there at the next
// start, that one was the last thing the game did: the launcher says so and turns it off, and until the player has
// seen that, the patch leaves it off too. The file is user_folder::Places::trial. No Win32 here.

#include "core/patch_settings.h"

#include <optional>
#include <string>
#include <string_view>

namespace tl {

struct UpscalerTrial {
    bool hung = false;  // it was seen to hang; false: the game ended before its first pictures were done
    int upscaler = 0;   // PatchSettings::upscaler and fsrVersion, as they were
    int fsrVersion = 3;
    std::string ran;    // "FSR 3.1.6", as its library calls it, which needn't be the version chosen; "" if it didn't get that far
    std::string when;   // "2026-12-31 04:20:11", for the log
    friend bool operator==(const UpscalerTrial&, const UpscalerTrial&) = default;
};

std::string trialText(const UpscalerTrial& t);
std::optional<UpscalerTrial> readTrial(std::string_view text);  // nothing for a file that isn't one
// Whether the player's choice is still the one that failed.
bool stillChosen(const UpscalerTrial& t, const PatchSettings& p);

std::string upscalerName(int upscaler, int fsrVersion);  // "FSR 3.1", "FSR 4", "DLSS"
std::string trialSaid(const UpscalerTrial& t);           // "FSR 4.1.2 stopped working in the last game"
bool wasFsr4(const UpscalerTrial& t);                    // so FSR 3.1 may do better

// Whether AMD offers FSR 4 for a card, by its name: the Radeon RX 6000, 7000 and 9000. The library itself has the last
// word (upscaler/fsr.cpp).
bool offersFsr4(std::string_view card);

} // namespace tl
