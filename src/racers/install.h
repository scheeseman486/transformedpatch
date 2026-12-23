#pragma once
// The Avatar and Mii racers in the game folder (docs/PLAN.md §6, Racers): their status, the
// import from the user's own Xbox 360 disc image, and the switch that turns them on and off.
//
// Installed: twelve loose packages under Data\. On: both racers marked available and unlocked
// in the game's racer table (gamedata/racers.zat in Data\GameData.M00) and the character grid
// plugin gridext.asi beside the game, which the runtime patch's loader picks up.

#include <atomic>
#include <string>

namespace tl::racers {

struct RacerStatus {
    bool installed = false;  // all twelve packages are in Data\.
    bool enabled = false;    // both racers are available and unlocked in the racer table
};
// Quick: reads the small GameData index and the racer table.
RacerStatus racerStatus(const std::wstring& gameDir);

// The first *.iso beside the game exe that is this game's Xbox 360 disc with both racers on
// it, or "". Reads only the disc's file system: a few milliseconds per image.
std::wstring findDiscImage(const std::wstring& gameDir);

// Turns both racers on or off. "" on success, else a short message for the user.
std::string setRacersEnabled(const std::wstring& gameDir, bool on);

struct ImportProgress {
    std::atomic<float> done{0.f};  // 0..1, only grows
    std::atomic<bool> cancel{false};
    void set(float v) {
        if (v > done.load())
            done.store(v > 1.f ? 1.f : v);
    }
};
inline constexpr const char* kCancelled = "cancelled";

// Converts the racers from the disc image and installs them, turned on. For a worker thread.
// Cancelled or failed, the game folder is left as it was. "" on success, kCancelled, or a short
// message for the user.
std::string importRacers(const std::wstring& gameDir, const std::wstring& image, ImportProgress& progress);

} // namespace tl::racers
