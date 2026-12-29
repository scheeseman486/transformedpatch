#pragma once
// The extra racers in the game folder (docs/PLAN.md §6, Racers): their status, the install, and
// the switches that turn them on and off. Avatar and Mii are imported from the user's own Xbox 360
// disc image; Hatsune Miku is a mod from GameBanana (racers/miku.h).
//
// Installed: files in the patch's data folder (fix/user_folder.h), which the runtime patch adds to the
// game's own Data (fix/data_folder.h). On: racers.ini says so, with what that changes in the game's racer
// table in memory (fix/table_changes.h), and the character grid plugin gridext.asi is in the game folder's
// TransformedPatch, where the patch's loader picks it up. The game's own files are never changed.

#include "platform/paths.h"

#include <atomic>
#include <string>

namespace tl::racers {

enum class Who { AvatarMii, Miku };

struct RacerStatus {
    bool installed = false;  // all of their files are there
    bool enabled = false;    // switched on
};
RacerStatus racerStatus(const Paths& paths, Who who);

// The first *.iso beside the game exe that is this game's Xbox 360 disc with both racers on
// it, or "". Reads only the disc's file system: a few milliseconds per image.
std::wstring findDiscImage(const std::wstring& gameDir);

// For the start-up check (app/setup.h). Up to 0.6 they were in the game's own Data folder, and switched on in
// its racer table: moves them to where 0.7 had them, in the game folder's TransformedPatch, and puts the table back as
// shipped. Does nothing if that's done. "" or an error.
std::string moveOldRacers(const Paths& paths);
// Works out the switches again, in case Steam updated the game's table, and keeps the grid plugin current. Also
// deletes what an import that was cut off left. "" or an error.
std::string refreshRacers(const Paths& paths);

// Turns them on or off. "" on success, else a short message for the user.
std::string setRacersEnabled(const Paths& paths, Who who, bool on);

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
// Cancelled or failed, everything is left as it was. "" on success, kCancelled, or a short
// message for the user.
std::string importRacers(const Paths& paths, const std::wstring& image, ImportProgress& progress);

// Gets Hatsune Miku's two mods, converts them and installs her, turned on. As above. They are
// downloaded (251 MB), unless `model` and `voice` name copies the user has: those must be the very
// same files, and are only read.
std::string installMiku(const Paths& paths, ImportProgress& progress, const std::wstring& model = L"",
                        const std::wstring& voice = L"");

} // namespace tl::racers
