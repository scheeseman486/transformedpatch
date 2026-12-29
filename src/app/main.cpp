// Transformed Launcher: entry point and the headless commands (docs/PLAN.md §3).

#include "app/profile.h"
#include "app/report.h"
#include "app/steam_controls.h"
#include "assets/embedded.h"
#include "core/options.h"
#include "launch/game_launcher.h"
#include "platform/controllers.h"
#include "platform/crash.h"
#include "platform/display.h"
#include "platform/log.h"
#include "platform/paths.h"
#include "platform/process.h"
#include "platform/system_info.h"
#include "platform/win.h"
#include "ui/app.h"
#include "ui/pads.h"

#include <shellapi.h>

#include <cstdio>

namespace {

// A GUI exe has no console of its own: print to the parent's, unless output is already
// redirected (a pipe, a file, or Wine's terminal).
void useParentConsole() {
    if (GetFileType(GetStdHandle(STD_OUTPUT_HANDLE)) != FILE_TYPE_UNKNOWN)
        return;
    if (AttachConsole(ATTACH_PARENT_PROCESS))
        std::freopen("CONOUT$", "w", stdout);
}

void openLog(const tl::Paths& paths) {
    tl::logCrashes();
    tl::win::ensureDir(paths.sartDir);
    tl::log::open(paths.logFile());
    tl::logSystem(paths);
}

// controllers.xml for the pads connected now, in the default player order. `patched`: for the game with the patch, which
// also gets `planned`.
std::string controllersNow(const tl::Profile& profile, bool patched, std::string* planned = nullptr) {
    const tl::ControllerScan scan = tl::scanControllers();
    const std::string db = tl::controllerDatabase(profile.paths.exeDir);
    auto views = tl::ui::buildPadViews(&scan, {}, 0, profile.ini, db);
    // Bindings made in the launcher don't apply on top of the game's own controls in Steam. Which it is takes Steam a moment.
    if (patched && profile.patch.enabled && profile.patch.steamInput && tl::ui::hasCustomBindings(views, profile.ini)) {
        tl::SteamControls steam;
        steam.start(profile.paths);
        for (steam.update(); !steam.settled(); steam.update())
            Sleep(50);
        unsigned actions = 0;
        for (int slot = 0; slot < 4; ++slot)
            actions |= static_cast<unsigned>(steam.ours(slot)) << slot;
        views = tl::ui::buildPadViews(&scan, {}, 0, profile.ini, db, actions);
    }
    for (std::size_t i = 0; i < views.size(); ++i)
        tl::log::write("player %u: %s", static_cast<unsigned>(i + 1), tl::ui::playerText(views[i], scan).c_str());
    if (planned)
        *planned = tl::ui::plannedPadsFor(views, scan, profile);
    return tl::ui::controllersXmlFor(views, profile);
}

// Steam's install script runs `Launcher.exe Default` once. It writes the recommended
// profile only when there's no settings.xml yet, and always exits 0.
int runDefault(const tl::Options& opts) {
    const tl::Paths paths = tl::findPaths(opts.gameDir);
    openLog(paths);
    if (tl::win::fileExists(paths.settingsXml())) {
        tl::log::write("Default: settings.xml exists; nothing to do");
        return 0;
    }
    tl::Profile profile = tl::loadProfile(paths);
    tl::applyFirstRun(profile, tl::desktopMode(), tl::enumerateAdapters());
    if (!tl::saveProfile(profile))
        tl::log::write("Default: couldn't save the profile");
    if (!tl::win::fileExists(paths.controllersXml()) &&
        !tl::win::writeFileAtomic(paths.controllersXml(), controllersNow(profile, false)))
        tl::log::write("Default: couldn't write controllers.xml");
    return 0;
}

// --report: the diagnostics report, printed and saved as Documents\SART\launcher-report.txt.
int runReport(const tl::Options& opts) {
    useParentConsole();
    const tl::Paths paths = tl::findPaths(opts.gameDir);
    openLog(paths);
    const tl::Profile profile = tl::loadProfile(paths);
    const std::string report = tl::diagnosticsReport(profile);
    std::fwrite(report.data(), 1, report.size(), stdout);
    const std::wstring file = paths.sartDir + L"\\launcher-report.txt";
    if (tl::win::writeFileAtomic(file, report))
        std::printf("\r\nSaved as %s\r\n", tl::win::u8(file).c_str());
    std::fflush(stdout);
    return 0;
}

// Once the game is started and the window is gone, the launcher stays a few seconds,
// unseen, to log a game that quits at once (and how). Proton keeps the session open for
// the game either way.
constexpr unsigned kWatchGameMs = 10000;

void watchGame(const tl::Paths& paths) {
    if (tl::watchGame(paths, kWatchGameMs))
        MessageBoxW(nullptr, L"Steam started the game again, without the patch.\n\nQuit the game, then choose Configure in Steam and launch it from there.",
                    L"Transformed Launcher", MB_OK | MB_ICONWARNING | MB_SETFOREGROUND | MB_TOPMOST);
}

// No command: the launcher window.
int runUiCommand(const tl::Options& opts) {
    const tl::Paths paths = tl::findPaths(opts.gameDir);
    openLog(paths);
    tl::Profile profile = tl::loadProfile(paths);
    const int rc = tl::ui::runUi(profile, opts);
    watchGame(paths);
    return rc;
}

// --launch and --launch-unpatched: no window. Writes the configs and starts the game.
int runLaunch(const tl::Options& opts) {
    const tl::Paths paths = tl::findPaths(opts.gameDir);
    openLog(paths);
    tl::Profile profile = tl::loadProfile(paths);
    if (profile.firstRun || !profile.settingsExisted) {
        const auto adapters = tl::enumerateAdapters();
        tl::applyFirstRun(profile, tl::desktopMode(), adapters);
    }
    tl::LaunchRequest req;
    req.gameArgs = opts.gameArgs;
    req.unpatched = opts.unpatched;
    req.controllersXml = controllersNow(profile, !opts.unpatched, &req.pads);
    std::string error;
    if (!tl::launchGame(profile, req, error)) {
        tl::log::write("--launch failed: %s", error.c_str());
        MessageBoxW(nullptr, tl::win::wide(error).c_str(), L"Transformed Launcher", MB_OK | MB_ICONERROR);
        return 1;
    }
    watchGame(paths);
    return 0;
}

int run(const tl::Options& opts) {
    switch (opts.command) {
    case tl::Command::Version:
        useParentConsole();
        std::printf("Transformed Launcher %s\n", TL_VERSION);
        return 0;
    case tl::Command::Licenses:
        useParentConsole();
        for (const auto& [name, text] : tl::licenseTexts())
            std::printf("== %s ==\n\n%s\n", name.c_str(), text.c_str());
        return 0;
    case tl::Command::Default:
        return runDefault(opts);
    case tl::Command::Launch:
        return runLaunch(opts);
    case tl::Command::Ui:
        return runUiCommand(opts);
    case tl::Command::Report:
        return runReport(opts);
    }
    return 0;
}

} // namespace

int WINAPI wWinMain(HINSTANCE, HINSTANCE, PWSTR, int) {
    int argc = 0;
    LPWSTR* argv = CommandLineToArgvW(GetCommandLineW(), &argc);
    std::vector<std::wstring> args;
    for (int i = 1; i < argc; ++i)
        args.emplace_back(argv[i]);
    LocalFree(argv);
    const int rc = run(tl::parseOptions(args));
    // Without this line the launcher crashed or was ended from outside.
    tl::log::write("done, exit code %d", rc);
    return rc;
}
