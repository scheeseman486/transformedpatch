#include "app/setup.h"

#include "app/fix_install.h"
#include "app/profile.h"
#include "app/user_files.h"
#include "assets/embedded.h"
#include "core/patch_settings.h"
#include "platform/log.h"
#include "platform/win.h"
#include "racers/install.h"

namespace tl {

std::string restoreGame(const Paths& paths) {
    std::string error = racers::moveOldRacers(paths);
    return error.empty() ? fix::removeOldLoader(paths.gameDir) : error;
}

SetupResult setUpFolder(const Paths& paths) {
    SetupResult r;
    std::string old;
    const bool had = win::readFile(paths.patchIni(), old), hadPatch = fix::fixInstalled(paths.gameDir);
    const std::string from = patchVersion(old);
    if (r.error = racers::moveOldRacers(paths); !r.error.empty())
        return r;
    if (r.error = fix::installFix(paths.gameDir); !r.error.empty())
        return r;
    const bool inDocuments = moveUserFiles(paths);
    const char* const cantWrite = inDocuments ? "The Documents folder can't be written to." : "The game folder can't be written to.";
    const user_folder::Places places = paths.places();
    // Without the game's tables there are no racers to refresh, and nothing wrong with the patch.
    if (const std::string e = racers::refreshRacers(paths); !e.empty())
        log::write("racers: %s", e.c_str());
    if (from == TL_VERSION_FULL)
        return r;
    r.updated = (had || hadPatch) && olderVersion(from, TL_VERSION_FULL);
    std::string text;
    if (!win::readFile(places.ini, text))
        text = unpackAsset("fix/TransformedFix.ini");
    // An older version's settings go into this one's file, which explains the new ones too.
    if (had && olderVersion(from, TL_VERSION_FULL)) {
        if (!win::writeFileAtomic(places.oldIni, old))
            r.error = cantWrite;
        text = renewPatchIni(old, unpackAsset("fix/TransformedFix.ini"));
    }
    if (r.error.empty() && !win::writeFileAtomic(places.ini, setIniValue(text, "Patch", "Version", TL_VERSION_FULL)))
        r.error = cantWrite;
    if (r.error.empty() && r.updated)
        log::write("setup: updated from %s to %s", from.empty() ? "0.6 or earlier" : from.c_str(), TL_VERSION_FULL);
    return r;
}

std::string setUp(Profile& p) {
    const SetupResult r = setUpFolder(p.paths);
    if (!r.error.empty())
        log::write("setup: %s", r.error.c_str());
    adoptPatch(p);
    return r.error;
}

} // namespace tl
