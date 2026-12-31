#pragma once
// What the screens show and change. The shell (app.cpp) owns it; screens read it and
// set requests (launch, quit, window mode) that the shell carries out after the frame.

#include "app/profile.h"
#include "core/compatibility.h"
#include "core/binder.h"
#include "ui/art.h"
#include "ui/glyphs.h"
#include "ui/ui.h"
#include "ui/viewport.h"

#include <string>
#include <vector>

namespace tl::ui {

enum class Page { Main, Display, Quality, Fixes, Mods, Controls, Settings, Bindings, Count };
// The pages with a tab, in order.
inline constexpr Page kTabPages[] = {Page::Display, Page::Quality, Page::Fixes, Page::Mods, Page::Controls, Page::Settings};

// One connected controller as the UI shows it, in player order.
struct PadView {
    std::string name;  // "DualSense"
    std::string sub;   // "Steam Input", "XInput", "DirectInput"
    PadFamily family = PadFamily::Xbox;
    bool limited = false;            // a warning applies (docs/PLAN.md §5, point 4)
    std::string warning;             // "Triggers share one axis. Drifting won't work."
    std::vector<std::string> fixes;  // shown under the warning
    std::string note;                // "Triggers work as on/off buttons."
    unsigned sdlId = 0;              // for Identify (rumble) and rebinding; 0 if SDL doesn't see it

    // What the game will get. `device` is -1 until DirectInput has been asked.
    int device = -1;
    Guid instance;
    std::string model;  // custom bindings are kept per model: "054c:09cc"
    BindResult bind;
    int steamSlot = -1;    // through Steam Input: the pad Steam makes of it
    bool actions = false;  // on the game's own controls in Steam: those are changed there, and `bind` is automatic
    bool rebindable() const { return device >= 0 && sdlId != 0 && bind.layoutKnown; }
};

// Something that gets installed with a popover: Nvidia's DLSS library on Display (a download), or a set of
// extra racers on the Mods page (docs/PLAN.md §6, Racers): Avatar and Mii, or Hatsune
// Miku, who is downloaded instead of imported and goes straight to Running, or is made from
// downloads the user already has (Files).
struct RacersView {
    bool known = false;  // status read (at start, on the worker)
    bool installed = false;
    bool enabled = false;
    bool busy = false;     // switching on or off
    std::string error;     // the last switch failure, under the row
    // The import: a disc image beside the game is offered first (Found), else the file
    // prompt opens (Choosing covers the search too); then a popover with the progress and
    // the result. Miku from the user's own downloads starts with a popover asking for both (Files).
    enum class Stage { None, Choosing, Found, Files, Running, Cancelling, Done, Failed };
    Stage stage = Stage::None;
    std::string found;  // the disc image beside the game, UTF-8
    float progress = 0;
    bool downloading = false;  // Miku: Running, and still at the download
    bool fromFiles = false;    // Miku: from the user's own downloads
    std::string files[2];      // those: the model and the audio, UTF-8, "" until chosen
    bool prompting = false;    // Files: the file prompt is up
    std::string message;       // why it failed
    bool popover() const { return stage >= Stage::Found; }
    bool importing() const { return stage == Stage::Choosing || stage == Stage::Running || stage == Stage::Cancelling; }
};

// Transformed Fix, installed from the exe and kept current by itself.
struct FixView {
    bool busy = false;  // its files are being written
    std::string error;  // why they couldn't be: on Main and Fixes
    bool updated = false;  // this start updated another version: Main says so
};

// The upscalers folder beside the game (docs/TEMPORAL.md): the patch's helper and each maker's files.
// Nvidia's isn't included with the patch. Looked at when Display opens and when the window comes back.
struct UpscalerFiles {
    bool helper = false;  // TransformedUpscaler.exe
    bool fsr = false;     // AMD's loader and upscaler
    bool dlss = false;    // nvngx_dlss.dll
    std::string dlssVersion;  // "310.9.16"; empty if it doesn't say
    friend bool operator==(const UpscalerFiles&, const UpscalerFiles&) = default;
};

struct AppState {
    Profile* profile = nullptr;
    DisplayMode desktop;
    std::vector<Adapter> adapters;
    std::vector<std::string> cards;  // every graphics card, also one without a screen
    bool adaptersReady = false;
    bool wine = false;         // Proton, so Linux
    bool protonHdr = true;     // see protonShowsHdr
    std::vector<PadView> pads;
    bool padsReady = false;   // DirectInput has been asked at least once
    bool steamInput = false;  // Steam's virtual pads are present
    bool gameFound = true;

    Page page = Page::Main;
    int bindingsPlayer = 0;
    bool bindingsKeys = false;  // Player 1's keys, with a controller there too
    // What that player's pad has on each of steam::actions(), as Steam shows it. Empty until Steam has told.
    struct SteamBinding {
        std::string picture, name;  // a file on disk, and "Cross Button"; "" with nothing on it
        friend bool operator==(const SteamBinding&, const SteamBinding&) = default;
    };
    std::vector<SteamBinding> steamBindings;
    bool steamOn = false;  // Steam Input answers
    // Bindings: the channel waiting for a control on the player's pad, or -1.
    int listenChannel = -1;
    bool listenDigital = false;
    bool licencesOpen = false;
    int licenceIndex = 0;
    float licenceScroll = 0;

    PadFamily glyphs = PadFamily::Xbox;  // the last-used pad's family
    std::string glyphDevice;             // "DualSense · P1" in the hint bar

    bool banner = false;  // "Recommended settings applied" (first run)
    std::string error;    // shown on Main when a launch fails
    CompatibilityModes compatibility;  // to be told about
    // Something the player has to answer first (drawNotice).
    bool notice() const { return compatibility.any() || (profile->trial && !trialAnswer); }
    int trialAnswer = 0;  // to profile->trial: 1 off, 2 keep. Taken once the patch's settings are read (App::settleTrial)
    bool requestProperties = false;  // Windows' Properties of the files in a compatibility mode
    bool launchMenu = false;  // the menu beside LAUNCH is open

    // Auto launch (docs/PLAN.md §6): progress 0..1 while counting.
    bool counting = false;
    float countdownProgress = 0;
    int countdownLeft = 0;

    // Requests for the shell.
    bool requestLaunch = false;
    bool requestUnpatched = false;  // start the game without the patch
    bool requestQuit = false;
    const char* quitWhy = "";        // for the log
    bool quitByBack = false;         // with back, on the main page
    bool requestWindowMode = false;  // prefs.windowed changed
    unsigned requestIdentify = 0;    // SDL joystick id to rumble
    int requestSteamBindings = -1;   // open Steam's own page for the pad in this slot
    bool steamPageFailed = false;    // it didn't open
    int requestOpenFolder = 0;       // 1 settings, 2 game, 3 the game's upscalers (made if missing), 4 logs
    const wchar_t* requestOpenPage = nullptr;  // a web page, for the browser
    bool requestReset = false;
    bool requestRebind = false;  // custom bindings changed in launcher.ini
    bool requestImport = false;  // look for a disc image beside the game, else open the file prompt
    bool requestUseFound = false;  // import from racers.found
    bool requestBrowse = false;    // open the file prompt
    bool requestCancelImport = false;
    int requestRacers = -1;  // switch the racers off (0) or on (1)
    bool requestMiku = false;     // download and install Hatsune Miku
    bool requestMikuFiles = false;     // open the popover that asks for the downloads
    int requestMikuFile = -1;          // open the file prompt for the model (0) or the audio (1)
    bool requestUseMikuFiles = false;  // install from miku.files
    int requestMikuSwitch = -1;   // switch her off (0) or on (1)

    bool requestDlss = false;     // download Nvidia's library

    RacersView racers, miku, dlss;
    // One popover at a time: whichever is being installed.
    bool installPopover() const { return racers.popover() || miku.popover() || dlss.popover(); }
    bool installing() const { return racers.importing() || miku.importing() || dlss.importing(); }
    bool racersBusy() const { return racers.busy || miku.busy; }
    FixView fix;
    UpscalerFiles upscalers;
    std::string onlineCode;  // what players compare to race online (fix/content_id.h); empty until read
    bool onlineUnreadable = false;  // the game's files couldn't be read: online stays off
};

struct Ctx {
    Ui& ui;
    const Painter& p;
    const Viewport& v;
    AppState& st;
    ArtImages& art;
};

} // namespace tl::ui
