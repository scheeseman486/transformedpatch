#pragma once
// The extra racers in the game folder (docs/PLAN.md §6, Racers): their status, the install, and
// the switches that turn them on and off. Avatar and Mii are imported from the user's own Xbox 360
// disc image; Hatsune Miku is a mod from GameBanana (racers/miku.h).
//
// Installed: loose files under Data\. On: the racers are marked available in the game's racer
// table (gamedata/racers.zat in Data\GameData.M00) and the character grid plugin gridext.asi is
// beside the game, where the runtime patch's loader picks it up. The plugin stays while either is on.

#include <atomic>
#include <string>

namespace tl::racers {

enum class Who { AvatarMii, Miku };

struct RacerStatus {
    bool installed = false;  // all of their files are in Data\.
    bool enabled = false;    // available (and unlocked) in the racer table
};
// Quick: reads the small GameData index and the racer table.
RacerStatus racerStatus(const std::wstring& gameDir, Who who);

// The first *.iso beside the game exe that is this game's Xbox 360 disc with both racers on
// it, or "". Reads only the disc's file system: a few milliseconds per image.
std::wstring findDiscImage(const std::wstring& gameDir);

// Turns them on or off. "" on success, else a short message for the user.
std::string setRacersEnabled(const std::wstring& gameDir, Who who, bool on);

struct ImportProgress {
    std::atomic<float> done{0.f};  // 0..1, only grows
    std::atomic<bool> downloading{false};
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

// Gets Hatsune Miku's two mods, converts them and installs her, turned on. As above. They are
// downloaded (251 MB), unless `model` and `voice` name copies the user has: those must be the very
// same files, and are only read.
std::string installMiku(const std::wstring& gameDir, ImportProgress& progress, const std::wstring& model = L"",
                        const std::wstring& voice = L"");

} // namespace tl::racers
