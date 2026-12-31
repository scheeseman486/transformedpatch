#include "app/profile.h"

#include "app/fix_install.h"
#include "platform/language.h"
#include "platform/log.h"
#include "platform/win.h"

namespace tl {

Profile loadProfile(const Paths& paths) {
    Profile p;
    p.paths = paths;
    std::string text;
    if (win::readFile(paths.launcherIni(), text)) {
        p.ini.parse(text);
    } else {
        p.firstRun = true;
    }
    p.prefs = readPrefs(p.ini);
    // Which version last wrote the file, for a later one that has to know. Up to 0.6 there was none.
    if (p.ini.get("launcher", "patchVersion").value_or("") != TL_VERSION_FULL)
        p.prefsDirty = true;
    if (win::readFile(paths.settingsXml(), text) && p.settingsDoc.parse(text)) {
        p.settingsExisted = true;
        p.settings = p.settingsDoc.read();
    } else if (!text.empty()) {
        log::write("settings.xml unreadable; using defaults");
    }
    p.patchInstalled = fix::fixInstalled(paths.gameDir);
    if (p.patchInstalled && win::readFile(paths.patchIni(), text))
        p.patch = readPatchSettings(text);
    p.patchSaved = p.patch;
    if (win::readFile(paths.places().trial, text) && (p.trial = readTrial(text))) {
        log::write("%s (%s)", trialSaid(*p.trial).c_str(), p.trial->when.c_str());
        // From the file itself: before the patch's files are in place, p.patch isn't the player's.
        if (std::string ini; win::readFile(paths.patchIni(), ini) && !stillChosen(*p.trial, readPatchSettings(ini))) {  // changed by hand since
            p.trial.reset();
            p.trialSettled = true;
        }
    }
    return p;
}

namespace {

const Adapter* defaultAdapter(const std::vector<Adapter>& adapters) {
    return adapters.empty() ? nullptr : &adapters.front();
}

} // namespace

GameSettings recommendedFor(const Profile& p, DisplayMode desktop, const std::vector<Adapter>& adapters) {
    FirstRunInputs in;
    in.existingLanguage = p.settingsExisted ? p.settingsDoc.language() : std::nullopt;
    in.steamLanguage = steamLanguage();
    in.osLangId = osLanguage();
    in.desktop = desktop;
    if (const Adapter* a = defaultAdapter(adapters)) {
        in.adapter = a->id;
        in.modes = a->modes;
    } else {
        in.adapter = p.settings.adapter;
    }
    return recommendedSettings(in);
}

void adoptPatch(Profile& p) {
    p.patchInstalled = fix::fixInstalled(p.paths.gameDir);
    std::string text;
    if (!p.patchInstalled || !win::readFile(p.paths.patchIni(), text))
        return;
    p.patchSaved = readPatchSettings(text);
    if (!p.patchDirty)
        p.patch = p.patchSaved;
    p.patch.enabled = true;
    p.patchDirty = !(p.patch == p.patchSaved);
}

void applyFirstRun(Profile& p, DisplayMode desktop, const std::vector<Adapter>& adapters) {
    if (win::fileExists(p.paths.settingsXml())) {
        const std::wstring bak = p.paths.settingsXml() + L".bak";
        p.backedUp = win::copyFile(p.paths.settingsXml(), bak);
        log::write("first run: settings.xml %s settings.xml.bak", p.backedUp ? "copied to" : "NOT copied to");
    }
    p.settings = recommendedFor(p, desktop, adapters);
    p.firstRun = true;
    p.settingsDirty = true;
    p.prefsDirty = true;
    log::write("first run: %dx%d, preset High, language %d", p.settings.width, p.settings.height, p.settings.language);
}

void refineWithAdapters(Profile& p, DisplayMode desktop, const std::vector<Adapter>& adapters) {
    const Adapter* a = defaultAdapter(adapters);
    if (!a)
        return;
    if (p.firstRun) {
        const DisplayMode m = pickResolution(desktop, a->modes);
        if (m.width != p.settings.width || m.height != p.settings.height) {
            p.settings.width = m.width;
            p.settings.height = m.height;
            p.settingsDirty = true;
        }
    }
    // A GUID that names no adapter on this machine (new GPU, or a copied profile) is
    // replaced with the default adapter's; the game would otherwise fall back silently.
    bool known = false;
    for (const Adapter& x : adapters)
        known = known || x.id == p.settings.adapter;
    if (!known) {
        p.settings.adapter = a->id;
        p.settingsDirty = true;
    }
}

bool saveProfile(Profile& p) {
    bool ok = true;
    if (p.settingsDirty || p.prefsDirty)
        win::ensureDir(p.paths.sartDir);
    if (p.settingsDirty) {
        p.settingsDoc.write(p.settings);
        if (win::writeFileAtomic(p.paths.settingsXml(), p.settingsDoc.text())) {
            p.settingsDirty = false;
            p.settingsExisted = true;
        } else {
            log::write("couldn't write settings.xml (%lu)", static_cast<unsigned long>(GetLastError()));
            ok = false;
        }
    }
    if (p.prefsDirty) {
        writePrefs(p.ini, p.prefs);
        p.ini.setInt("launcher", "version", 1);  // the file's own layout, and the first-run marker
        p.ini.set("launcher", "patchVersion", TL_VERSION_FULL);
        if (win::writeFileAtomic(p.paths.launcherIni(), p.ini.text())) {
            p.prefsDirty = false;
        } else {
            log::write("couldn't write launcher.ini (%lu)", static_cast<unsigned long>(GetLastError()));
            ok = false;
        }
    }
    if (p.patchDirty && p.patchInstalled) {
        // Read again, so edits made to the file meanwhile survive.
        std::string text;
        win::readFile(p.paths.patchIni(), text);
        if (win::writeFileAtomic(p.paths.patchIni(), updatePatchSettings(text, p.patchSaved, p.patch))) {
            p.patchSaved = p.patch;
            p.patchDirty = false;
        } else {
            log::write("couldn't write TransformedFix.ini (%lu)", static_cast<unsigned long>(GetLastError()));
            ok = false;
        }
    }
    if (ok && p.trialSettled && !p.patchDirty) {  // only now: until the choice is written, the next game would try again
        DeleteFileW(p.paths.places().trial.c_str());
        p.trialSettled = false;
    }
    return ok;
}

} // namespace tl
