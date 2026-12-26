#include "app/setup.h"

#include "app/fix_install.h"
#include "app/profile.h"
#include "assets/embedded.h"
#include "core/patch_settings.h"
#include "platform/log.h"
#include "platform/win.h"
#include "racers/install.h"

namespace tl {

std::string restoreGame(const std::wstring& gameDir) {
    std::string error = racers::moveOldRacers(gameDir);
    return error.empty() ? fix::removeOldLoader(gameDir) : error;
}

SetupResult setUpFolder(const std::wstring& gameDir) {
    SetupResult r;
    const std::wstring ini = gameDir + L"\\TransformedFix.ini";
    std::string old;
    const bool had = win::readFile(ini, old), hadPatch = fix::fixInstalled(gameDir);
    const std::string from = patchVersion(old);
    if (r.error = racers::moveOldRacers(gameDir); !r.error.empty())
        return r;
    if (r.error = fix::installFix(gameDir); !r.error.empty())
        return r;
    // Without the game's tables there are no racers to refresh, and nothing wrong with the patch.
    if (const std::string e = racers::refreshRacers(gameDir); !e.empty())
        log::write("racers: %s", e.c_str());
    if (from == TL_VERSION_FULL)
        return r;
    r.updated = (had || hadPatch) && olderVersion(from, TL_VERSION_FULL);
    std::string text;
    if (!win::readFile(ini, text))
        text = unpackAsset("fix/TransformedFix.ini");
    // An older version's settings go into this one's file, which explains the new ones too.
    if (had && olderVersion(from, TL_VERSION_FULL)) {
        if (!win::writeFileAtomic(gameDir + L"\\TransformedPatch\\TransformedFix.old.ini", old))
            r.error = "The game folder can't be written to.";
        text = renewPatchIni(old, unpackAsset("fix/TransformedFix.ini"));
    }
    if (r.error.empty() && !win::writeFileAtomic(ini, setIniValue(text, "Patch", "Version", TL_VERSION_FULL)))
        r.error = "The game folder can't be written to.";
    if (r.error.empty() && r.updated)
        log::write("setup: updated from %s to %s", from.empty() ? "0.6 or earlier" : from.c_str(), TL_VERSION_FULL);
    return r;
}

std::string setUp(Profile& p) {
    const SetupResult r = setUpFolder(p.paths.gameDir);
    if (!r.error.empty())
        log::write("setup: %s", r.error.c_str());
    adoptPatch(p);
    return r.error;
}

} // namespace tl
