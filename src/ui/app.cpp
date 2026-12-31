#include "ui/app.h"

#include "app/dlss_download.h"
#include "app/setup.h"
#include "app/steam_controls.h"
#include "core/launch_check.h"
#include "core/players.h"
#include "launch/game_launcher.h"
#include "platform/controllers.h"
#include "platform/display.h"
#include "platform/event_log.h"
#include "platform/log.h"
#include "platform/process.h"
#include "platform/system_info.h"
#include "platform/win.h"
#include "fix/content_id.h"
#include "racers/install.h"
#include "ui/art.h"
#include "ui/fonts.h"
#include "ui/pads.h"
#include "ui/screens.h"
#include "ui/widgets.h"
#include "ui/worker.h"

#include <functional>
#include <SDL3/SDL.h>
#include <shellapi.h>
#include <imgui.h>
#include <imgui_impl_sdlrenderer3.h>

#include <algorithm>
#include <cmath>
#include <map>
#include <memory>
#include <set>

namespace tl::ui {

namespace {

constexpr Uint64 kRepeatDelay = 300, kRepeatRate = 80;  // ms, D-pad and arrows
constexpr float kStickOn = 0.5f, kStickOff = 0.35f;
constexpr Uint64 kRescanDelay = 300;   // ms after a device arrives or leaves
constexpr Uint64 kListenTimeout = 6000;  // ms a rebind waits for a control
constexpr float kListenAxis = 0.6f;
// Auto launch (docs/PLAN.md §6): what a pad reports in its first moments is what was
// already held when the launcher opened, and doesn't stop the countdown.
constexpr Uint64 kOpenGrace = 250;  // ms
constexpr float kStopAxis = 0.5f;   // a stick or trigger pushed past halfway, from its first reading
constexpr Uint64 kSteamWait = 3000;   // ms a launch waits for Steam Input
constexpr Uint64 kFrameMs = 16;     // longest sleep while something animates (V-Sync paces the frames)

PadFamily familyOf(SDL_GamepadType t) {
    switch (t) {
    case SDL_GAMEPAD_TYPE_PS3:
    case SDL_GAMEPAD_TYPE_PS4: return PadFamily::PlayStation4;
    case SDL_GAMEPAD_TYPE_PS5: return PadFamily::PlayStation;
    case SDL_GAMEPAD_TYPE_NINTENDO_SWITCH_PRO:
    case SDL_GAMEPAD_TYPE_NINTENDO_SWITCH_JOYCON_LEFT:
    case SDL_GAMEPAD_TYPE_NINTENDO_SWITCH_JOYCON_RIGHT:
    case SDL_GAMEPAD_TYPE_NINTENDO_SWITCH_JOYCON_PAIR: return PadFamily::Nintendo;
    default: return PadFamily::Xbox;
    }
}

// --page for screenshots: "display", optionally with ":pad", ":keys", ":ps", ":ps4", ":nintendo", ":nintendosteam",
// ":demo" (sample controllers), ":rtx" (a sample Nvidia RTX card) and ":p2" to ":p4" (whose Bindings).
struct PageSpec {
    Page page = Page::Main;
    InputMode mode = InputMode::Mouse;
    PadFamily family = PadFamily::Xbox;
    bool demo = false;
    bool rtx = false;
    bool hdr = false;                                    // "hdr": on, with the output that's best here
    bool hdrOther = false;                               // "hdrother": on, with the other one
    bool windows = false;                                // "windows": as on Windows, for "hdr"
    bool valve = false;                                  // "valve": Valve's own Proton, for "hdr"
    bool laptop = false;                                 // "laptop": the Nvidia card has no screen
    bool noDlss = false;                                 // "nodlss": Nvidia's file isn't there
    RacersView::Stage dlss = RacersView::Stage::None;    // "dlssrun", "dlssdone", "dlssfail"
    bool online = false;                                 // "online": patched online play on
    bool licences = false;
    bool launchMenu = false;                             // "launchmenu": open beside LAUNCH
    bool noFix = false;                                  // "nofix": the patch couldn't be installed
    bool updated = false;                                // "updated": this start updated another version
    bool counting = false;
    bool listening = false;
    int player = 0;
    bool otherLayout = false;                            // "steamother": Steam Input with a layout that isn't ours
    bool actions = false;                                // "steam": on the game's own controls in Steam
    bool keyboard = false;                               // "keyboard": Player 1's keys, with a controller there
    RacersView::Stage racers = RacersView::Stage::None;  // "found", "import", "imported", "importfail"
    bool noRacers = false;                               // "noracers": as before an import
    RacersView::Stage miku = RacersView::Stage::None;    // "miku", "mikudone", "mikufail", "mikufiles"
    bool mikuDownloading = false;                        // "mikudownload"
    bool mikuChosen = false;                             // "mikuchosen": "mikufiles" with both files chosen
    bool radeon = false;                                 // "radeon": a sample card with FSR 4, and FSR on
    int compat = 0;                                      // "compat", "compatall", "compatsteam": the compatibility message
    int trial = 0;                                       // "trial3", "trial4", "trialdlss": what stopped working
};

PageSpec parsePageSpec(const std::string& spec) {
    PageSpec ps;
    std::size_t pos = 0;
    while (pos <= spec.size()) {
        const std::size_t end = std::min(spec.find(':', pos), spec.size());
        const std::string t = spec.substr(pos, end - pos);
        if (t == "display") ps.page = Page::Display;
        else if (t == "quality") ps.page = Page::Quality;
        else if (t == "fixes") ps.page = Page::Fixes;
        else if (t == "mods") ps.page = Page::Mods;
        else if (t == "launchmenu") ps.launchMenu = true;
        else if (t == "nofix") ps.noFix = true;
        else if (t == "updated") ps.updated = true;
        else if (t == "controls") ps.page = Page::Controls;
        else if (t == "settings") ps.page = Page::Settings;
        else if (t == "bindings") ps.page = Page::Bindings;
        else if (t == "licences" || t == "licenses") { ps.page = Page::Settings; ps.licences = true; }
        else if (t == "pad") ps.mode = InputMode::Gamepad;
        else if (t == "keys") ps.mode = InputMode::Keyboard;
        else if (t == "ps") ps.family = PadFamily::PlayStation;
        else if (t == "ps4") ps.family = PadFamily::PlayStation4;
        else if (t == "nintendo") ps.family = PadFamily::Nintendo;
        else if (t == "nintendosteam") ps.family = PadFamily::NintendoSteam;
        else if (t == "demo") ps.demo = true;
        else if (t == "steam") ps.demo = ps.actions = true;
        else if (t == "steamother") ps.demo = ps.otherLayout = true;
        else if (t == "keyboard") ps.keyboard = true;
        else if (t == "rtx") ps.rtx = true;
        else if (t == "hdr") ps.hdr = true;
        else if (t == "hdrother") ps.hdr = ps.hdrOther = true;
        else if (t == "windows") ps.windows = true;
        else if (t == "valve") ps.valve = true;
        else if (t == "laptop") ps.laptop = true;
        else if (t == "nodlss") ps.noDlss = true;
        else if (t == "dlssrun") { ps.page = Page::Display; ps.dlss = RacersView::Stage::Running; }
        else if (t == "dlssdone") { ps.page = Page::Display; ps.dlss = RacersView::Stage::Done; }
        else if (t == "dlssfail") { ps.page = Page::Display; ps.dlss = RacersView::Stage::Failed; }
        else if (t == "online") ps.online = true;
        else if (t == "countdown") ps.counting = true;
        else if (t == "listening") ps.listening = true;
        else if (t == "import") { ps.page = Page::Mods; ps.racers = RacersView::Stage::Running; }
        else if (t == "imported") { ps.page = Page::Mods; ps.racers = RacersView::Stage::Done; }
        else if (t == "importfail") { ps.page = Page::Mods; ps.racers = RacersView::Stage::Failed; }
        else if (t == "found") { ps.page = Page::Mods; ps.racers = RacersView::Stage::Found; }
        else if (t == "noracers") ps.noRacers = true;
        else if (t == "miku") { ps.page = Page::Mods; ps.miku = RacersView::Stage::Running; }
        else if (t == "mikudownload") { ps.page = Page::Mods; ps.miku = RacersView::Stage::Running; ps.mikuDownloading = true; }
        else if (t == "mikudone") { ps.page = Page::Mods; ps.miku = RacersView::Stage::Done; }
        else if (t == "mikufiles") { ps.page = Page::Mods; ps.miku = RacersView::Stage::Files; }
        else if (t == "mikuchosen") { ps.page = Page::Mods; ps.miku = RacersView::Stage::Files; ps.mikuChosen = true; }
        else if (t == "radeon") { ps.page = Page::Display; ps.radeon = true; }
        else if (t == "compat") ps.compat = 1;
        else if (t == "compatall") ps.compat = 2;
        else if (t == "compatsteam") ps.compat = 3;
        else if (t == "trial3") ps.trial = 3;
        else if (t == "trial4") ps.trial = 4;
        else if (t == "trialdlss") ps.trial = 2;
        else if (t == "mikufail") { ps.page = Page::Mods; ps.miku = RacersView::Stage::Failed; }
        else if (t.size() == 2 && t[0] == 'p' && t[1] >= '1' && t[1] <= '4') ps.player = t[1] - '1';
        pos = end + 1;
    }
    return ps;
}

// Sample controllers for screenshots: a DualSense through Steam Input, an Xbox pad, an
// Xbox-style pad that misses the XInput path, and a DS4 on DirectInput.
std::vector<PadView> demoPads(const Ini& ini, const std::string& db, unsigned actions) {
    ControllerScan scan;
    scan.directInputOk = scan.wmiOk = true;
    scan.steamSlots = {SteamVirtualPad{0, "DualSense", 0x054c, 0x0ce6, "ps5"}};
    PadDevice x;
    x.name = "Controller (XBOX 360 For Windows)";
    x.vid = 0x045e;
    x.pid = 0x028e;
    x.xinputPath = x.igPath = true;
    x.buttons = 10;
    x.axes = {DiAxis::X, DiAxis::Y, DiAxis::Z, DiAxis::Rx, DiAxis::Ry};
    PadDevice steam = x, xbox = x, generic = x;
    steam.igSlot = 1;
    xbox.pid = 0x0b12;
    xbox.igSlot = 0;
    generic.name = "USB Gamepad";
    generic.vid = 0x0079;
    generic.pid = 0x181c;
    generic.xinputPath = false;
    generic.igSlot = 0;
    PadDevice ds4;
    ds4.name = "Wireless Controller";
    ds4.vid = 0x054c;
    ds4.pid = 0x09cc;
    ds4.buttons = 14;
    ds4.axes = {DiAxis::X, DiAxis::Y, DiAxis::Z, DiAxis::Rx, DiAxis::Ry, DiAxis::Rz};
    scan.pads = {steam, xbox, generic, ds4};
    const std::vector<SdlPad> sdl = {{1, 0x045e, 0x028e, "DualSense", PadFamily::PlayStation, true},
                                     {2, 0x045e, 0x0b12, "Xbox Wireless", PadFamily::Xbox, false},
                                     {3, 0x0079, 0x181c, "USB Gamepad", PadFamily::Xbox, false},
                                     {4, 0x054c, 0x09cc, "PS4 Controller", PadFamily::PlayStation4, false}};
    // The generic pad keeps an unknown layout: only the DS4 gets the database.
    std::vector<PadView> views = buildPadViews(&scan, sdl, 0, ini, db, actions);
    const std::vector<PadView> unknown = buildPadViews(&scan, sdl, 0, ini, "");
    for (std::size_t i = 0; i < views.size(); ++i)
        if (views[i].name == "USB Gamepad")
            views[i] = unknown[i];
    return views;
}

// What Steam says a DualSense has on the game's own controls. Its pictures come from TL_STEAM_ART, Steam's folder of them, if set.
std::vector<AppState::SteamBinding> demoBindings() {
    static const struct { const char *action, *picture, *name; } kSome[] = {
        {"steer", "shared_lstick", "Left Stick"}, {"stunt", "shared_rstick", "Right Stick"},
        {"accelerate", "ps5_r2", "R2"}, {"drift", "ps5_l2", "L2"}, {"accelerate_full", "ps5_r1", "R1"},
        {"fire", "ps_color_button_x", "Cross"}, {"team_weapon", "ps_color_button_triangle", "Triangle"},
        {"rear_view", "ps_color_button_square", "Square"}, {"pause", "ps5_button_options", "Options"},
        {"menu_move", "shared_lstick", "Left Stick"}, {"menu_select", "ps_color_button_x", "Cross"},
        {"menu_back", "ps_color_button_circle", "Circle"}, {"menu_x", "ps_color_button_square", "Square"},
        {"menu_y", "ps_color_button_triangle", "Triangle"}, {"menu_lb", "ps5_l1", "L1"}, {"menu_rb", "ps5_r1", "R1"},
        {"menu_start", "ps5_button_options", "Options"}, {"menu_view", "ps5_button_create", "Create"}};
    const std::string art = win::u8(win::envVar(L"TL_STEAM_ART"));
    std::vector<AppState::SteamBinding> out;
    for (const steam::Action& a : steam::actions()) {
        out.emplace_back();
        for (const auto& s : kSome)
            if (std::string_view(s.action) == a.name)
                out.back() = {art + "\\" + s.picture + "_md.png", s.name};
    }
    return out;
}

class App {
public:
    App(Profile& profile, const Options& opts) : prof_(profile), opts_(opts) {
        st_.profile = &profile;
    }
    int run();

private:
    bool createWindow();
    void initImGui();
    void shutdown();
    void startBackgroundWork();
    void begin();
    void settleTrial();
    void openProperties();
    void refreshPads();
    void rebuildPads();
    std::string sdlPadText(SDL_JoystickID id);
    void requestScan(Uint64 delayMs);
    void startScan();
    bool listenEvent(const SDL_Event& e);
    bool listenKeyEvent(const SDL_Event& e);
    void finishListen(std::optional<Source> src);
    void finishKeyListen(std::optional<int> usage);
    void startCountdown();
    void stopCountdown(const char* why);
    bool countdownEvent(const SDL_Event& e);
    void updateCountdown();
    void pollEvents(bool wait);
    void handleEvent(const SDL_Event& e);
    void navPressed(NavDir d, int source);
    void updateHeldNav();
    NavDir heldDirection(int source) const;
    void setMode(InputMode m);
    void frame();
    void applyRequests();
    void applyWindowMode();
    void launch(bool unpatched);
    int screenshot();
    // The Avatar and Mii racers (docs/PLAN.md §6, Racers).
    void refreshRacers();
    void switchRacers(racers::Who who, bool on);
    void refreshOnlineCode();
    void refreshUpscalers();
    void installFix();
    void updateSteam();
    unsigned steamActions() const;
    void readSteamBindings();
    void lookForImage();
    void chooseImage();
    void chooseMikuFile(int which);
    // From the disc image, or for Miku from the user's own downloads, else from GameBanana.
    void startImport(racers::Who who, const std::wstring& file = L"", const std::wstring& audio = L"");
    RacersView& view(racers::Who who) { return who == racers::Who::Miku ? st_.miku : st_.racers; }
    // The control on the Mods page that a set's popover came from.
    Id racersRow(racers::Who who) const {
        return makeId(who != racers::Who::Miku ? "racers" : st_.miku.fromFiles && !st_.miku.installed ? "mikufiles" : "miku");
    }
    void startDlss();
    void startJob(RacersView& view, const char* name, Id row, std::function<std::string(racers::ImportProgress&)> run);
    void finishImport();
    static void SDLCALL imageChosen(void* self, const char* const* files, int filter);
    static void SDLCALL mikuFileChosen(void* self, const char* const* files, int filter);
    static int SDLCALL importMain(void* self);

    Profile& prof_;
    const Options& opts_;
    AppState st_;
    Ui ui_;
    Worker worker_;
    ArtPack pack_;
    ArtImages art_;
    GlyphImages glyphImages_;
    SDL_Window* window_ = nullptr;
    SDL_Renderer* renderer_ = nullptr;
    Viewport v_;
    InputMode mode_ = InputMode::Mouse;
    bool userInput_ = false;  // any input yet (the initial mode follows the controllers until then)
    FrameInput in_;
    std::map<SDL_JoystickID, SDL_Gamepad*> gamepads_;
    SDL_JoystickID lastPad_ = 0;
    std::string padsLogged_;  // the last list of controllers in the log
    std::string backBy_;      // what back was last pressed on, for the log
    // DirectInput scans (docs/PLAN.md §5): on the worker, again after hotplug.
    ControllerScan scan_;
    bool scanned_ = false;
    bool scanBusy_ = false;
    Uint64 scanDue_ = 0;  // when the next scan starts; 0: none due
    bool launchWaiting_ = false;  // Launch waits for the scan in flight, or for the patch's files
    bool launchUnpatched_ = false;  // which launch that is
    // The game's own controls in Steam (docs/INPUT.md). Started on the worker.
    SteamControls steam_;
    enum class SteamState { Off, Starting, Ready } steamState_ = SteamState::Off;
    Uint64 steamDue_ = 0;            // when to ask Steam next
    unsigned steamActions_ = 0;      // the slots whose pads the last rebuildPads took to be on them
    int steamShown_ = -1;            // how many of them the log has
    Uint64 launchForSteam_ = 0;      // Launch waits for Steam to say which pads are, until then at most
    Uint64 listenUntil_ = 0;
    // Auto launch.
    bool begun_ = false, shown_ = false, counted_ = false;  // see begin()
    Uint64 countdownStart_ = 0, countdownMs_ = 0;
    bool countdownFired_ = false;
    std::map<SDL_JoystickID, Uint64> padOpened_;
    std::set<std::pair<SDL_JoystickID, int>> heldAtStart_;
    std::map<std::pair<SDL_JoystickID, int>, float> axisBase_;
    // Held navigation: one press, then repeats while it stays held.
    NavDir held_ = NavDir::None;
    int heldSource_ = 0;  // 1 keyboard, 2 D-pad, 3 left stick
    Uint64 nextRepeat_ = 0;
    std::map<SDL_JoystickID, NavDir> stickDir_;
    float mouseTravel_ = 0;
    int redraw_ = 2;  // frames still to draw; input asks for two, so focus can settle
    bool running_ = true;
    bool launched_ = false;
    bool screenshot_ = false;
    Id pageFocus_[static_cast<int>(Page::Count)] = {};
    Uint64 lastFrame_ = 0;
    // The racer import, or a download, on a thread of its own so the worker stays free for controller scans.
    struct ImportJob {
        RacersView* view = nullptr;
        const char* name = "";  // in the log
        Id row{};               // the control it came from
        std::function<std::string(racers::ImportProgress&)> run;
        racers::ImportProgress progress;
        std::string result;
    };
    std::unique_ptr<ImportJob> import_;
    SDL_Thread* importThread_ = nullptr;
    bool quitAfterImport_ = false;
    int mikuFile_ = 0;      // the one the file prompt is asking for: the model or the audio
    int importShown_ = -1;  // the percentage on screen
};

bool App::createWindow() {
    SDL_SetHint(SDL_HINT_RENDER_DRIVER, win::isWine() ? "opengl" : "direct3d11");
    SDL_SetHint(SDL_HINT_RENDER_VSYNC, "1");
    SDL_SetHint(SDL_HINT_JOYSTICK_ALLOW_BACKGROUND_EVENTS, "1");
    SDL_SetHint(SDL_HINT_VIDEO_MINIMIZE_ON_FOCUS_LOSS, "0");
    if (!SDL_Init(SDL_INIT_VIDEO)) {
        log::write("SDL_Init: %s", SDL_GetError());
        return false;
    }
    const LauncherPrefs& pr = prof_.prefs;
    SDL_WindowFlags flags = SDL_WINDOW_HIDDEN | SDL_WINDOW_HIGH_PIXEL_DENSITY;
    int w = kMinWindowWidth, h = kMinWindowHeight;
    if (pr.windowed) {
        flags |= SDL_WINDOW_RESIZABLE;
        if (pr.windowWidth >= kMinWindowWidth && pr.windowHeight >= kMinWindowHeight) {
            w = pr.windowWidth;
            h = pr.windowHeight;
        }
    } else {
        flags |= SDL_WINDOW_FULLSCREEN;  // borderless at the desktop's size
        if (st_.desktop.width > 0) {
            w = st_.desktop.width;
            h = st_.desktop.height;
        }
    }
    window_ = SDL_CreateWindow("Transformed Launcher", w, h, flags);
    if (!window_) {
        log::write("SDL_CreateWindow: %s", SDL_GetError());
        return false;
    }
    SDL_SetWindowMinimumSize(window_, kMinWindowWidth, kMinWindowHeight);
    renderer_ = SDL_CreateRenderer(window_, nullptr);
    if (!renderer_) {
        log::write("SDL_CreateRenderer: %s", SDL_GetError());
        return false;
    }
    SDL_SetRenderVSync(renderer_, 1);
    log::write("renderer %s", SDL_GetRendererName(renderer_));
    return true;
}

void App::initImGui() {
    ImGui::CreateContext();
    ImGuiIO& io = ImGui::GetIO();
    io.IniFilename = nullptr;
    io.LogFilename = nullptr;
    loadFonts();
    ImGui_ImplSDLRenderer3_Init(renderer_);
}

void App::shutdown() {
    if (importThread_) {  // only if the loop ended some other way: cancel, which puts everything back
        import_->progress.cancel = true;
        SDL_WaitThread(importThread_, nullptr);
        importThread_ = nullptr;
    }
    worker_.stop();
    art_.shutdown();
    glyphImages_.shutdown();
    if (renderer_) {
        ImGui_ImplSDLRenderer3_Shutdown();
        ImGui::DestroyContext();
        SDL_DestroyRenderer(renderer_);
        renderer_ = nullptr;
    }
    for (auto& [id, pad] : gamepads_)
        SDL_CloseGamepad(pad);
    gamepads_.clear();
    if (window_)
        SDL_DestroyWindow(window_);
    window_ = nullptr;
    SDL_Quit();
}

// What waits for the player to have read the messages: the launcher has closed by itself in a compatibility mode, most
// likely while it lists the graphics cards, so the message about that is answered first.
void App::begin() {
    if (!begun_ && !st_.compatibility.any()) {
        begun_ = true;
        startBackgroundWork();
    }
    settleTrial();
    if (begun_ && shown_ && !counted_ && !st_.notice() && !prof_.trial) {
        counted_ = true;
        startCountdown();
    }
}

// The answer to "FSR turned off". Not while the patch is being set up: its settings are read again after that.
void App::settleTrial() {
    if (!begun_ || !st_.trialAnswer || st_.fix.busy)
        return;
    log::write("%s: %s", upscalerName(prof_.trial->upscaler, prof_.trial->fsrVersion).c_str(), st_.trialAnswer == 1 ? "turned off" : "kept");
    if (st_.trialAnswer == 1) {
        const bool was = prof_.settings.antialias;
        chooseAntialiasing(kAaFxaa, prof_.settings.antialias, prof_.patch);
        prof_.settingsDirty |= was != prof_.settings.antialias;
        prof_.patchDirty = true;
    }
    prof_.trial.reset();
    prof_.trialSettled = true;
    st_.trialAnswer = 0;
    redraw_ = std::max(redraw_, 2);
}

// Windows' own windows for them, with the Compatibility page.
void App::openProperties() {
    wchar_t self[MAX_PATH * 2] = {};
    GetModuleFileNameW(nullptr, self, static_cast<DWORD>(std::size(self)));
    for (const std::wstring& file : {st_.compatibility.launcherOwn ? std::wstring(self) : L"", st_.compatibility.game.empty() ? L"" : prof_.paths.gameExe()}) {
        if (file.empty())
            continue;
        SHELLEXECUTEINFOW e = {};
        e.cbSize = sizeof e;
        e.fMask = SEE_MASK_INVOKEIDLIST | SEE_MASK_FLAG_NO_UI;
        e.hwnd = static_cast<HWND>(SDL_GetPointerProperty(SDL_GetWindowProperties(window_), SDL_PROP_WINDOW_WIN32_HWND_POINTER, nullptr));
        e.lpVerb = L"properties";
        e.lpFile = file.c_str();
        if (!ShellExecuteExW(&e))
            log::write("properties don't open (%lu)", static_cast<unsigned long>(GetLastError()));
    }
}

void App::startBackgroundWork() {
    const DisplayMode desktop = st_.desktop;
    worker_.post([this, desktop] {
        std::vector<Adapter> adapters = enumerateAdapters();
        std::vector<std::string> cards = graphicsCards();
        log::write("%u adapter(s), %u graphics card(s)", static_cast<unsigned>(adapters.size()), static_cast<unsigned>(cards.size()));
        worker_.toMain([this, desktop, adapters = std::move(adapters), cards = std::move(cards)]() mutable {
            st_.adapters = std::move(adapters);
            st_.cards = std::move(cards);
            st_.adaptersReady = true;
            refineWithAdapters(prof_, desktop, st_.adapters);
            redraw_ = 2;
        });
    });
    requestScan(0);
    installFix();
    refreshRacers();
    refreshUpscalers();
    logOthers(prof_.paths);
    if (std::string text; win::readFile(prof_.paths.patchLog(), text))
        if (const std::string line = antialiasingLine(text); !line.empty())
            log::write("the last game: %s", line.c_str());
    worker_.post([dir = prof_.paths.gameDir] {  // the last, as nobody waits for it
        const std::vector<std::string> notes = windowsNotes(dir);
        log::write("Windows' own notes, last 14 days: %s", notes.empty() ? "nothing about the game or the graphics driver" : "");
        for (const std::string& n : notes)
            log::write("  %s", n.c_str());
    });
}

// Which of FSR's and DLSS's files are beside the game, for Display's anti-aliasing. A few file
// checks: cheap enough for the main thread.
void App::refreshUpscalers() {
    const std::wstring d = prof_.paths.upscalersDir() + L"\\";
    UpscalerFiles f;
    f.helper = win::fileExists(d + L"TransformedUpscaler.exe");
    f.fsr = win::fileExists(d + L"amd_fidelityfx_loader_vk.dll") && win::fileExists(d + L"amd_fidelityfx_upscaler_vk.dll");
    f.dlss = win::fileExists(d + L"nvngx_dlss.dll");
    if (f.dlss)
        f.dlssVersion = win::fileVersion(d + L"nvngx_dlss.dll");
    if (!(f == st_.upscalers)) {
        st_.upscalers = f;
        redraw_ = std::max(redraw_, 2);
    }
}

// The patch is always there, and its files follow the exe's copies, so they never drift apart. The
// first start after an update also sorts out what the older version left (app/setup.h).
void App::installFix() {
    if (!st_.gameFound)
        return;
    st_.fix.busy = true;
    worker_.post([this, paths = prof_.paths] {
        const SetupResult r = setUpFolder(paths);
        worker_.toMain([this, r] {
            if (!r.error.empty())
                log::write("setup: %s", r.error.c_str());
            st_.fix.busy = false;
            st_.fix.error = r.error;
            st_.fix.updated = r.updated;
            adoptPatch(prof_);
            settleTrial();
            refreshUpscalers();
            redraw_ = std::max(redraw_, 1);
            if (launchWaiting_ && !scanBusy_ && !scanDue_) {
                launchWaiting_ = false;
                launch(launchUnpatched_);
            }
        });
    });
}

void App::refreshRacers() {
    worker_.post([this, paths = prof_.paths] {
        const racers::RacerStatus s[2] = {racers::racerStatus(paths, racers::Who::AvatarMii),
                                          racers::racerStatus(paths, racers::Who::Miku)};
        worker_.toMain([this, a = s[0], b = s[1]] {
            for (int i = 0; i < 2; ++i) {
                RacersView& r = view(static_cast<racers::Who>(i));
                r.known = true;
                r.installed = i ? b.installed : a.installed;
                if (!r.busy)
                    r.enabled = i ? b.enabled : a.enabled;
            }
            redraw_ = std::max(redraw_, 1);
            refreshOnlineCode();
        });
    });
}

// Worked out by the fix's own code, so it's the tag the game will use. Read when the Mods page opens (tracks may
// have been added meanwhile) and after anything there that changes it.
void App::refreshOnlineCode() {
    if (st_.page != Page::Mods)
        return;
    worker_.post([this, paths = prof_.paths] {
        const content_id::Result r = content_id::compute(paths.gameDir + L"\\", paths.places());
        worker_.toMain([this, r] {
            st_.onlineCode = r.ok ? content_id::code(r) : "";
            st_.onlineUnreadable = !r.ok;
            redraw_ = std::max(redraw_, 1);
        });
    });
}

void App::switchRacers(racers::Who who, bool on) {
    log::write("%s: turning %s", who == racers::Who::Miku ? "miku" : "racers", on ? "on" : "off");
    worker_.post([this, paths = prof_.paths, who, on] {
        const std::string error = racers::setRacersEnabled(paths, who, on);
        const racers::RacerStatus s = racers::racerStatus(paths, who);
        worker_.toMain([this, error, who, s] {
            if (!error.empty())
                log::write("racers: %s", error.c_str());
            RacersView& r = view(who);
            r.busy = false;
            r.error = error;
            r.installed = s.installed;
            r.enabled = s.enabled;
            redraw_ = std::max(redraw_, 2);
            refreshOnlineCode();
        });
    });
}

void App::lookForImage() {
    // A disc image the user put beside the game is offered before the file prompt.
    st_.racers.stage = RacersView::Stage::Choosing;
    const std::wstring dir = prof_.paths.gameDir;
    worker_.post([this, dir] {
        const std::wstring found = racers::findDiscImage(dir);
        worker_.toMain([this, found] {
            if (st_.racers.stage != RacersView::Stage::Choosing)
                return;
            if (found.empty()) {
                chooseImage();
            } else {
                log::write("racers: found %s", win::u8(found).c_str());
                st_.racers.stage = RacersView::Stage::Found;
                st_.racers.found = win::u8(found);
            }
            redraw_ = 2;
        });
    });
}

void App::chooseImage() {
    // The system's own file prompt. Its callback may come on another thread.
    static const SDL_DialogFileFilter kFilters[] = {{"Xbox 360 disc image", "iso"}, {"All files", "*"}};
    st_.racers.stage = RacersView::Stage::Choosing;
    SDL_ShowOpenFileDialog(&App::imageChosen, this, window_, kFilters, 2, nullptr, false);
}

void SDLCALL App::imageChosen(void* self, const char* const* files, int) {
    auto* app = static_cast<App*>(self);
    const bool failed = !files;
    std::string path = files && files[0] ? files[0] : "";
    std::string why = failed ? SDL_GetError() : "";  // SDL's errors belong to the thread that set them
    app->worker_.toMain([app, failed, path = std::move(path), why = std::move(why)] {
        if (failed) {
            log::write("racers: file prompt: %s", why.c_str());
            app->st_.racers.stage = RacersView::Stage::Failed;
            app->st_.racers.message = "The file prompt didn't open.";
        } else if (path.empty()) {
            app->st_.racers.stage = RacersView::Stage::None;  // closed without a choice
        } else {
            app->startImport(racers::Who::AvatarMii, win::wide(path));
        }
        app->redraw_ = 2;
    });
}

void App::chooseMikuFile(int which) {
    static const SDL_DialogFileFilter kFilters[2][2] = {{{"Zip file", "zip"}, {"All files", "*"}},
                                                        {{"RAR file", "rar"}, {"All files", "*"}}};
    mikuFile_ = which;
    st_.miku.prompting = true;
    SDL_ShowOpenFileDialog(&App::mikuFileChosen, this, window_, kFilters[which], 2, nullptr, false);
}

void SDLCALL App::mikuFileChosen(void* self, const char* const* files, int) {
    auto* app = static_cast<App*>(self);
    const bool failed = !files;
    std::string path = files && files[0] ? files[0] : "";
    std::string why = failed ? SDL_GetError() : "";
    app->worker_.toMain([app, failed, path = std::move(path), why = std::move(why)] {
        RacersView& r = app->st_.miku;
        r.prompting = false;
        if (failed) {
            log::write("miku: file prompt: %s", why.c_str());
            r.stage = RacersView::Stage::Failed;
            r.message = "The file prompt didn't open.";
        } else if (!path.empty()) {
            r.files[app->mikuFile_] = path;
            // On to what's left to do.
            app->ui_.setFocus(makeId(r.files[0].empty() ? "mikumodelfile" : r.files[1].empty() ? "mikuaudiofile" : "filescontinue"));
        }
        app->redraw_ = 2;
    });
}

void App::startImport(racers::Who who, const std::wstring& file, const std::wstring& audio) {
    const Paths paths = prof_.paths;
    if (who == racers::Who::Miku) {
        log::write("miku: installing from %s", file.empty() ? "GameBanana" : (win::u8(file) + " and " + win::u8(audio)).c_str());
        st_.miku.downloading = file.empty();
        startJob(st_.miku, "miku", racersRow(who),
                 [paths, file, audio](racers::ImportProgress& p) { return racers::installMiku(paths, p, file, audio); });
    } else {
        log::write("racers: import from %s", win::u8(file).c_str());
        st_.racers.downloading = false;
        startJob(st_.racers, "racers", racersRow(who), [paths, file](racers::ImportProgress& p) { return racers::importRacers(paths, file, p); });
    }
}

void App::startDlss() {
    log::write("dlss: downloading");
    st_.dlss.downloading = true;
    startJob(st_.dlss, "dlss", makeId("dlssget"),
             [dir = prof_.paths.upscalersDir()](racers::ImportProgress& p) { return installDlss(dir, p); });
}

void App::startJob(RacersView& r, const char* name, Id row, std::function<std::string(racers::ImportProgress&)> run) {
    import_ = std::make_unique<ImportJob>();
    import_->view = &r;
    import_->name = name;
    import_->row = row;
    import_->run = std::move(run);
    import_->progress.downloading = r.downloading;
    r.stage = RacersView::Stage::Running;
    r.progress = 0;
    r.error.clear();
    importThread_ = SDL_CreateThread(&App::importMain, name, this);
    if (!importThread_) {
        import_.reset();
        r.stage = RacersView::Stage::Failed;
        r.message = "It couldn't start.";
    }
}

int SDLCALL App::importMain(void* self) {
    auto* app = static_cast<App*>(self);
    ImportJob& job = *app->import_;
    job.result = job.run(job.progress);
    app->worker_.toMain([app] { app->finishImport(); });
    return 0;
}

void App::finishImport() {
    SDL_WaitThread(importThread_, nullptr);
    importThread_ = nullptr;
    const std::string result = import_->result;
    const char* name = import_->name;
    const Id row = import_->row;
    RacersView& r = *import_->view;
    import_.reset();
    if (result.empty()) {
        log::write("%s: installed", name);
        r.stage = RacersView::Stage::Done;
        r.installed = r.enabled = true;
        r.files[0].clear();
        r.files[1].clear();
    } else if (result == racers::kCancelled) {
        log::write("%s: cancelled", name);
        r.stage = RacersView::Stage::None;
        ui_.setFocus(row);
    } else {
        log::write("%s: failed: %s", name, result.c_str());
        r.stage = RacersView::Stage::Failed;
        r.message = result;
    }
    if (&r == &st_.dlss)
        refreshUpscalers();
    else
        refreshRacers();
    if (quitAfterImport_)
        running_ = false;
    redraw_ = 2;
}

void App::requestScan(Uint64 delayMs) {
    const Uint64 due = SDL_GetTicks() + delayMs;
    scanDue_ = scanDue_ ? std::max(scanDue_, due) : due;
}

void App::startScan() {
    scanDue_ = 0;
    scanBusy_ = true;
    worker_.post([this] {
        ControllerScan scan = scanControllers();
        worker_.toMain([this, scan = std::move(scan)]() mutable {
            scan_ = std::move(scan);
            scanned_ = true;
            scanBusy_ = false;
            st_.padsReady = true;
            rebuildPads();
            if (launchWaiting_ && !scanDue_) {
                launchWaiting_ = false;
                (launchUnpatched_ ? st_.requestUnpatched : st_.requestLaunch) = true;
            }
        });
    });
}

void App::refreshPads() {
    for (auto it = gamepads_.begin(); it != gamepads_.end();) {
        if (!SDL_GamepadConnected(it->second)) {
            SDL_CloseGamepad(it->second);
            it = gamepads_.erase(it);
        } else {
            ++it;
        }
    }
    int n = 0;
    SDL_JoystickID* ids = SDL_GetGamepads(&n);
    for (int i = 0; i < n; ++i)
        if (!gamepads_.count(ids[i]))
            if (SDL_Gamepad* g = SDL_OpenGamepad(ids[i])) {
                gamepads_[ids[i]] = g;
                padOpened_[ids[i]] = SDL_GetTicks();
            }
    SDL_free(ids);
    if (lastPad_ && !gamepads_.count(lastPad_))
        lastPad_ = 0;
    std::string seen;
    for (const auto& [id, g] : gamepads_)
        seen += "\n  " + sdlPadText(id);
    if (seen != padsLogged_) {
        padsLogged_ = seen;
        log::write("SDL sees %u controller(s)", static_cast<unsigned>(gamepads_.size()));
        for (const auto& [id, g] : gamepads_)
            log::write("  %s", sdlPadText(id).c_str());
    }
    rebuildPads();
}

// For the log: "DualSense 054c:0ce6, Steam Input, XInput slot 0".
std::string App::sdlPadText(SDL_JoystickID id) {
    const auto it = gamepads_.find(id);
    if (it == gamepads_.end())
        return "unknown";
    const char* name = SDL_GetGamepadName(it->second);
    const char* path = SDL_GetGamepadPath(it->second);
    const int slot = slotFromSdlPath(path ? path : "");
    char ids[16];
    std::snprintf(ids, sizeof ids, " %04x:%04x", SDL_GetGamepadVendor(it->second), SDL_GetGamepadProduct(it->second));
    return (name ? name : "Controller") + std::string(ids) + (SDL_GetGamepadSteamHandle(it->second) ? ", Steam Input" : "") +
           (slot >= 0 ? ", XInput slot " + std::to_string(slot) : "");
}

void App::rebuildPads() {
    std::vector<SdlPad> sdl;
    for (auto& [id, g] : gamepads_) {
        SdlPad s;
        s.id = id;
        s.vid = SDL_GetGamepadVendor(g);
        s.pid = SDL_GetGamepadProduct(g);
        const char* name = SDL_GetGamepadName(g);
        s.name = name ? name : "Controller";
        s.family = familyOf(SDL_GetGamepadType(g));
        s.steamHandle = SDL_GetGamepadSteamHandle(g) != 0;
        const char* path = SDL_GetGamepadPath(g);
        s.slot = slotFromSdlPath(path ? path : "");
        sdl.push_back(std::move(s));
    }
    const unsigned launching = prof_.prefs.launchingPadIsPlayer1 ? lastPad_ : 0;
    st_.pads = buildPadViews(scanned_ ? &scan_ : nullptr, sdl, launching, prof_.ini,
                             controllerDatabase(prof_.paths.exeDir), steamActions_ = steamActions());
    st_.steamInput = std::any_of(st_.pads.begin(), st_.pads.end(), [](const PadView& p) { return p.sub == "Steam Input"; });
    if (st_.bindingsPlayer >= static_cast<int>(std::max<std::size_t>(st_.pads.size(), 1)))
        st_.bindingsPlayer = 0;
    if (!userInput_ && !st_.pads.empty())
        setMode(InputMode::Gamepad);
    if (!lastPad_ && !gamepads_.empty())
        lastPad_ = gamepads_.begin()->first;
    st_.glyphDevice.clear();
    for (std::size_t i = 0; i < st_.pads.size(); ++i)
        if (st_.pads[i].sdlId == lastPad_) {
            st_.glyphs = st_.pads[i].family;
            st_.glyphDevice = st_.pads[i].name + " \xC2\xB7 P" + std::to_string(i + 1);
        }
    redraw_ = 2;
}

void App::setMode(InputMode m) {
    if (m == mode_)
        return;
    mode_ = m;
    if (m == InputMode::Mouse)
        SDL_ShowCursor();
    else if (m == InputMode::Gamepad)
        SDL_HideCursor();  // shown again as soon as the mouse moves
    redraw_ = 2;
}

void App::navPressed(NavDir d, int source) {
    in_.nav = d;
    held_ = d;
    heldSource_ = source;
    nextRepeat_ = SDL_GetTicks() + kRepeatDelay;
}

NavDir App::heldDirection(int source) const {
    if (source == 1) {
        const bool* k = SDL_GetKeyboardState(nullptr);
        if (k[SDL_SCANCODE_UP]) return NavDir::Up;
        if (k[SDL_SCANCODE_DOWN]) return NavDir::Down;
        if (k[SDL_SCANCODE_LEFT]) return NavDir::Left;
        if (k[SDL_SCANCODE_RIGHT]) return NavDir::Right;
        return NavDir::None;
    }
    for (const auto& [id, g] : gamepads_) {
        if (source == 2) {
            if (SDL_GetGamepadButton(g, SDL_GAMEPAD_BUTTON_DPAD_UP)) return NavDir::Up;
            if (SDL_GetGamepadButton(g, SDL_GAMEPAD_BUTTON_DPAD_DOWN)) return NavDir::Down;
            if (SDL_GetGamepadButton(g, SDL_GAMEPAD_BUTTON_DPAD_LEFT)) return NavDir::Left;
            if (SDL_GetGamepadButton(g, SDL_GAMEPAD_BUTTON_DPAD_RIGHT)) return NavDir::Right;
        } else {
            const auto it = stickDir_.find(id);
            if (it != stickDir_.end() && it->second != NavDir::None)
                return it->second;
        }
    }
    return NavDir::None;
}

void App::updateHeldNav() {
    if (held_ == NavDir::None)
        return;
    if (heldDirection(heldSource_) != held_) {
        held_ = NavDir::None;
        return;
    }
    const Uint64 now = SDL_GetTicks();
    if (now >= nextRepeat_) {
        in_.nav = held_;
        nextRepeat_ = now + kRepeatRate;
    }
}

// Bindings: the next control pressed on the player's pad becomes the channel's binding.
// Returns true if the event was used up.
bool App::listenEvent(const SDL_Event& e) {
    if (st_.listenChannel < 0)
        return false;
    const auto player = static_cast<std::size_t>(st_.bindingsPlayer);
    if (player >= st_.pads.size() || (player == 0 && st_.bindingsKeys))
        return listenKeyEvent(e);  // the keyboard
    const unsigned pad = st_.pads[player].sdlId;
    switch (e.type) {
    case SDL_EVENT_GAMEPAD_BUTTON_DOWN: {
        if (e.gbutton.which != pad)
            return true;
        static const std::pair<int, Ctl> kButtons[] = {
            {SDL_GAMEPAD_BUTTON_SOUTH, Ctl::A},          {SDL_GAMEPAD_BUTTON_EAST, Ctl::B},
            {SDL_GAMEPAD_BUTTON_WEST, Ctl::X},           {SDL_GAMEPAD_BUTTON_NORTH, Ctl::Y},
            {SDL_GAMEPAD_BUTTON_BACK, Ctl::Back},        {SDL_GAMEPAD_BUTTON_START, Ctl::Start},
            {SDL_GAMEPAD_BUTTON_LEFT_STICK, Ctl::LeftStick}, {SDL_GAMEPAD_BUTTON_RIGHT_STICK, Ctl::RightStick},
            {SDL_GAMEPAD_BUTTON_LEFT_SHOULDER, Ctl::LeftShoulder}, {SDL_GAMEPAD_BUTTON_RIGHT_SHOULDER, Ctl::RightShoulder},
            {SDL_GAMEPAD_BUTTON_DPAD_UP, Ctl::DpUp},     {SDL_GAMEPAD_BUTTON_DPAD_DOWN, Ctl::DpDown},
            {SDL_GAMEPAD_BUTTON_DPAD_LEFT, Ctl::DpLeft}, {SDL_GAMEPAD_BUTTON_DPAD_RIGHT, Ctl::DpRight},
        };
        for (const auto& [b, ctl] : kButtons)
            if (b == e.gbutton.button)
                finishListen(Source{ctl});
        return true;
    }
    case SDL_EVENT_GAMEPAD_AXIS_MOTION: {
        if (e.gaxis.which != pad)
            return true;
        const float value = static_cast<float>(e.gaxis.value) / 32767.0f;
        if (std::fabs(value) < kListenAxis)
            return true;
        // The left stick also navigates: it counts as held until it's let go.
        switch (e.gaxis.axis) {
        case SDL_GAMEPAD_AXIS_LEFTX:
            stickDir_[e.gaxis.which] = value < 0 ? NavDir::Left : NavDir::Right;
            finishListen(Source{Ctl::LeftX, value < 0 ? -1 : 1});
            break;
        case SDL_GAMEPAD_AXIS_LEFTY:
            stickDir_[e.gaxis.which] = value < 0 ? NavDir::Up : NavDir::Down;
            finishListen(Source{Ctl::LeftY, value < 0 ? -1 : 1});
            break;
        case SDL_GAMEPAD_AXIS_RIGHTX: finishListen(Source{Ctl::RightX, value < 0 ? -1 : 1}); break;
        case SDL_GAMEPAD_AXIS_RIGHTY: finishListen(Source{Ctl::RightY, value < 0 ? -1 : 1}); break;
        case SDL_GAMEPAD_AXIS_LEFT_TRIGGER: finishListen(Source{Ctl::LeftTrigger}); break;
        case SDL_GAMEPAD_AXIS_RIGHT_TRIGGER: finishListen(Source{Ctl::RightTrigger}); break;
        default: break;
        }
        return true;
    }
    case SDL_EVENT_GAMEPAD_BUTTON_UP:
        return true;
    case SDL_EVENT_KEY_DOWN:
    case SDL_EVENT_MOUSE_BUTTON_DOWN:
        // Keys and clicks cancel; the press does nothing else.
        finishListen(std::nullopt);
        return true;
    default:
        return false;
    }
}

// The keyboard player's Bindings: the next key pressed becomes the channel's key. Esc
// and a click cancel; the Windows keys are skipped, as the old launcher did.
bool App::listenKeyEvent(const SDL_Event& e) {
    switch (e.type) {
    case SDL_EVENT_KEY_DOWN:
        if (e.key.repeat)
            return true;  // still held from the press that chose the row
        switch (e.key.scancode) {
        case SDL_SCANCODE_ESCAPE: finishKeyListen(std::nullopt); break;
        case SDL_SCANCODE_LGUI:
        case SDL_SCANCODE_RGUI: break;
        default:
            if (e.key.scancode > SDL_SCANCODE_UNKNOWN && e.key.scancode <= SDL_SCANCODE_RGUI)
                finishKeyListen(static_cast<int>(e.key.scancode));
            break;
        }
        return true;
    case SDL_EVENT_KEY_UP:
    case SDL_EVENT_GAMEPAD_BUTTON_DOWN:
    case SDL_EVENT_GAMEPAD_BUTTON_UP:
        return true;
    case SDL_EVENT_MOUSE_BUTTON_DOWN:
        finishKeyListen(std::nullopt);
        return true;
    default:
        return false;
    }
}

void App::finishKeyListen(std::optional<int> usage) {
    const int channel = st_.listenChannel;
    const bool digital = st_.listenDigital;
    st_.listenChannel = -1;
    listenUntil_ = 0;
    redraw_ = 2;
    if (!usage || channel < 0)
        return;
    CustomKeys c = readCustomKeys(prof_.ini);
    auto& entry = digital ? c.digital[static_cast<std::size_t>(channel)] : c.analogue[static_cast<std::size_t>(channel)];
    // The default key needs no entry of its own.
    entry = *usage == defaultKey(digital, channel) ? std::nullopt : usage;
    writeCustomKeys(prof_.ini, c);
    prof_.prefsDirty = true;
    log::write("binding: keyboard %s channel %d = 0x%02x (%s)", digital ? "digital" : "analogue", channel, *usage,
               SDL_GetScancodeName(static_cast<SDL_Scancode>(*usage)));
}

void App::finishListen(std::optional<Source> src) {
    const int channel = st_.listenChannel;
    const bool digital = st_.listenDigital;
    st_.listenChannel = -1;
    listenUntil_ = 0;
    redraw_ = 2;
    const auto player = static_cast<std::size_t>(st_.bindingsPlayer);
    if (!src || player >= st_.pads.size() || channel < 0)
        return;
    const std::string& model = st_.pads[player].model;
    CustomBindings c = readCustom(prof_.ini, model);
    const auto k = static_cast<std::size_t>(channel);
    // The automatic choice needs no entry of its own.
    if (digital)
        c.digital[k] = *src == digitalTarget(channel) && channel != vbutton::LT && channel != vbutton::RT
                           ? std::nullopt
                           : std::optional<std::optional<Source>>(src);
    else
        c.analogue[k] = *src == analogueTarget(channel) ? std::nullopt : std::optional<std::optional<Source>>(src);
    writeCustom(prof_.ini, model, c);
    prof_.prefsDirty = true;
    log::write("binding: %s %s channel %d = %s", model.c_str(), digital ? "digital" : "analogue", channel,
               sourceText(*src).c_str());
    rebuildPads();
}

// The slots whose pads are on the game's own controls in Steam, or 0 if the game is to start without those.
unsigned App::steamActions() const {
    if (!prof_.patch.nativeSteamInput() || launchUnpatched_ || steamState_ == SteamState::Off)
        return 0;
    return steamState_ == SteamState::Starting ? 0xf : steam_.actions();
}

void App::updateSteam() {
    const Uint64 now = SDL_GetTicks();
    if (steamState_ == SteamState::Off && prof_.patch.nativeSteamInput() && !launched_) {
        steamState_ = SteamState::Starting;
        worker_.post([this] {
            steam_.start(prof_.paths);
            worker_.toMain([this] {
                steamState_ = SteamState::Ready;
                steamDue_ = SDL_GetTicks();
            });
        });
        return;
    }
    if (launchForSteam_ && now >= launchForSteam_) {
        log::write("Steam Input: no answer yet, launching");
        st_.requestLaunch = true;
    }
    if (steamState_ != SteamState::Ready || (steamDue_ && now < steamDue_))
        return;
    st_.steamOn = steam_.on();
    if (steam_.on())
        steam_.update();
    const bool settled = steam_.settled();
    steamDue_ = !steam_.on() ? 0 : now + (settled ? 500 : 100);
    if (steamActions() != steamActions_)
        rebuildPads();
    if (int n = 0; settled && steam_.on()) {
        for (int slot = 0; slot < 4; ++slot)
            n += steam_.ours(slot);
        if (n != steamShown_)
            log::write("Steam Input: %d controller(s) on the game's own controls", n);
        steamShown_ = n;
    }
    if (steam_.on())
        readSteamBindings();
    if (launchForSteam_ && settled)
        st_.requestLaunch = true;
}

void App::readSteamBindings() {
    std::vector<AppState::SteamBinding> now;
    const auto player = static_cast<std::size_t>(st_.bindingsPlayer);
    const steam::Controller* c = st_.page == Page::Bindings && player < st_.pads.size() && st_.pads[player].actions
                                     ? steam_.pad(st_.pads[player].steamSlot) : nullptr;
    if (c && c->away)
        return;
    if (c && c->ours)
        for (const steam::Action& a : steam::actions()) {
            const int origin = steam_.client().origin(*c, a);
            now.push_back({steam_.client().glyph(origin, steam::Client::Style::Dark), steam_.client().originName(origin)});
        }
    if (now != st_.steamBindings) {
        st_.steamBindings = std::move(now);
        redraw_ = 2;
    }
}

void App::startCountdown() {
    const int secs = prof_.prefs.autoLaunchSeconds;
    if (secs <= 0 || st_.banner || !st_.gameFound || st_.page != Page::Main)
        return;
    countdownStart_ = SDL_GetTicks();
    countdownMs_ = static_cast<Uint64>(secs) * 1000;
    st_.counting = true;
    st_.countdownProgress = 0;
    st_.countdownLeft = secs;
    log::write("auto launch in %d s", secs);
}

void App::stopCountdown(const char* why) {
    st_.counting = false;
    redraw_ = 2;
    log::write("auto launch stopped: %s", why);
}

// While counting down, the first real press stops the countdown and does nothing else.
// Returns true if the event was used up.
bool App::countdownEvent(const SDL_Event& e) {
    if (!st_.counting || countdownFired_)
        return false;
    const Uint64 now = SDL_GetTicks();
    auto justOpened = [&](SDL_JoystickID id) {
        const auto it = padOpened_.find(id);
        return it != padOpened_.end() && now < it->second + kOpenGrace;
    };
    switch (e.type) {
    case SDL_EVENT_GAMEPAD_BUTTON_DOWN: {
        const std::pair<SDL_JoystickID, int> key{e.gbutton.which, e.gbutton.button};
        if (justOpened(e.gbutton.which)) {
            heldAtStart_.insert(key);  // the A that pressed Play in Steam
            return true;
        }
        if (heldAtStart_.count(key))
            return true;
        const std::string why = std::string("controller button ") +
                                SDL_GetGamepadStringForButton(static_cast<SDL_GamepadButton>(e.gbutton.button));
        stopCountdown(why.c_str());
        return true;
    }
    case SDL_EVENT_GAMEPAD_BUTTON_UP:
        heldAtStart_.erase({e.gbutton.which, e.gbutton.button});
        return true;
    case SDL_EVENT_GAMEPAD_AXIS_MOTION: {
        const float v = static_cast<float>(e.gaxis.value) / 32767.0f;
        const auto [it, first] = axisBase_.try_emplace({e.gaxis.which, e.gaxis.axis}, v);
        if (first || justOpened(e.gaxis.which)) {
            it->second = v;
            return true;
        }
        if (std::fabs(v - it->second) <= kStopAxis)
            return true;  // drift
        const std::string why = std::string("controller axis ") +
                                SDL_GetGamepadStringForAxis(static_cast<SDL_GamepadAxis>(e.gaxis.axis));
        stopCountdown(why.c_str());
        // The push that stopped it doesn't navigate either: the stick counts as held.
        if (SDL_Gamepad* g = SDL_GetGamepadFromID(e.gaxis.which)) {
            const float x = SDL_GetGamepadAxis(g, SDL_GAMEPAD_AXIS_LEFTX) / 32767.0f;
            const float y = SDL_GetGamepadAxis(g, SDL_GAMEPAD_AXIS_LEFTY) / 32767.0f;
            if (std::max(std::fabs(x), std::fabs(y)) > kStickOn)
                stickDir_[e.gaxis.which] = std::fabs(x) > std::fabs(y) ? (x < 0 ? NavDir::Left : NavDir::Right)
                                                                       : (y < 0 ? NavDir::Up : NavDir::Down);
        }
        return true;
    }
    case SDL_EVENT_KEY_DOWN:
        if (e.key.repeat)
            return true;  // a key held since before the window opened
        stopCountdown((std::string("key ") + SDL_GetKeyName(e.key.key)).c_str());
        return true;
    case SDL_EVENT_MOUSE_BUTTON_DOWN:
    case SDL_EVENT_FINGER_DOWN:
        stopCountdown("mouse button or touch");
        return true;
    default:
        return false;  // the cursor moving doesn't count
    }
}

void App::updateCountdown() {
    if (!st_.counting)
        return;
    if (st_.page != Page::Main) {
        stopCountdown("left Main");
        return;
    }
    const Uint64 elapsed = SDL_GetTicks() - countdownStart_;
    st_.countdownProgress = std::min(1.0f, static_cast<float>(elapsed) / static_cast<float>(countdownMs_));
    st_.countdownLeft = static_cast<int>((countdownMs_ - std::min(elapsed, countdownMs_) + 999) / 1000);
    redraw_ = std::max(redraw_, 1);  // smooth fill: draw every frame while counting
    if (elapsed >= countdownMs_ && !countdownFired_) {
        countdownFired_ = true;  // launch() waits for the controller scan if need be
        st_.requestLaunch = true;
        log::write("auto launch");
    }
}

void App::handleEvent(const SDL_Event& e) {
    if (listenEvent(e) || countdownEvent(e))
        return;
    switch (e.type) {
    case SDL_EVENT_QUIT:
        st_.requestQuit = true;
        st_.quitWhy = "the window was closed, or the system asked";
        break;
    case SDL_EVENT_WINDOW_FOCUS_GAINED:
        refreshUpscalers();  // back from putting Nvidia's file in place
        break;
    case SDL_EVENT_WINDOW_PIXEL_SIZE_CHANGED:
    case SDL_EVENT_WINDOW_EXPOSED:
    case SDL_EVENT_WINDOW_DISPLAY_SCALE_CHANGED:
        redraw_ = 2;
        break;
    case SDL_EVENT_WINDOW_RESIZED:
        // Remember a size the user dragged the window to (docs/PLAN.md §6).
        if (prof_.prefs.windowed && !(SDL_GetWindowFlags(window_) & (SDL_WINDOW_MAXIMIZED | SDL_WINDOW_FULLSCREEN))) {
            prof_.prefs.windowWidth = std::max(e.window.data1, kMinWindowWidth);
            prof_.prefs.windowHeight = std::max(e.window.data2, kMinWindowHeight);
            prof_.prefsDirty = true;
        }
        redraw_ = 2;
        break;
    case SDL_EVENT_WINDOW_MOUSE_LEAVE:
        in_.mouseInWindow = false;
        redraw_ = 2;
        break;
    case SDL_EVENT_MOUSE_MOTION:
        in_.mouse = {e.motion.x / v_.s * SDL_GetWindowPixelDensity(window_), e.motion.y / v_.s * SDL_GetWindowPixelDensity(window_)};
        in_.mouseInWindow = true;
        mouseTravel_ += std::fabs(e.motion.xrel) + std::fabs(e.motion.yrel);
        if (mouseTravel_ > 6) {
            setMode(InputMode::Mouse);
            SDL_ShowCursor();
        }
        redraw_ = 2;
        break;
    case SDL_EVENT_MOUSE_BUTTON_DOWN:
    case SDL_EVENT_MOUSE_BUTTON_UP: {
        userInput_ = true;
        const bool down = e.type == SDL_EVENT_MOUSE_BUTTON_DOWN;
        in_.mouse = {e.button.x / v_.s * SDL_GetWindowPixelDensity(window_), e.button.y / v_.s * SDL_GetWindowPixelDensity(window_)};
        in_.mouseInWindow = true;
        if (e.button.button == SDL_BUTTON_LEFT) {
            setMode(InputMode::Mouse);
            SDL_ShowCursor();
            in_.mouseDown = down;
            (down ? in_.mousePressed : in_.mouseReleased) = true;
        } else if (e.button.button == SDL_BUTTON_X1 && down) {
            in_.back = true;
            backBy_ = "the mouse";
        }
        redraw_ = 2;
        break;
    }
    case SDL_EVENT_MOUSE_WHEEL:
        in_.wheel += e.wheel.y;
        redraw_ = 2;
        break;
    case SDL_EVENT_KEY_DOWN: {
        userInput_ = true;
        redraw_ = 2;
        if (e.key.repeat)
            break;  // our own repeat timing applies
        mouseTravel_ = 0;
        setMode(InputMode::Keyboard);
        switch (e.key.key) {
        case SDLK_UP: navPressed(NavDir::Up, 1); break;
        case SDLK_DOWN: navPressed(NavDir::Down, 1); break;
        case SDLK_LEFT: navPressed(NavDir::Left, 1); break;
        case SDLK_RIGHT: navPressed(NavDir::Right, 1); break;
        case SDLK_TAB: ((e.key.mod & SDL_KMOD_SHIFT) ? in_.tabPrev : in_.tabNext) = true; break;
        case SDLK_RETURN:
        case SDLK_KP_ENTER:
        case SDLK_SPACE: in_.accept = true; break;
        case SDLK_ESCAPE:
        case SDLK_BACKSPACE:
            in_.back = true;
            backBy_ = SDL_GetKeyName(e.key.key);
            break;
        case SDLK_DELETE: in_.del = true; break;
        case SDLK_PAGEUP: in_.pagePrev = true; break;
        case SDLK_PAGEDOWN: in_.pageNext = true; break;
        default: break;
        }
        break;
    }
    case SDL_EVENT_GAMEPAD_ADDED:
    case SDL_EVENT_GAMEPAD_REMOVED:
        refreshPads();
        requestScan(kRescanDelay);
        break;
    case SDL_EVENT_JOYSTICK_ADDED:
    case SDL_EVENT_JOYSTICK_REMOVED:
        // A pad SDL can't map is still one the game may see.
        requestScan(kRescanDelay);
        break;
    case SDL_EVENT_GAMEPAD_BUTTON_DOWN: {
        userInput_ = true;
        redraw_ = 2;
        mouseTravel_ = 0;
        setMode(InputMode::Gamepad);
        if (lastPad_ != e.gbutton.which) {
            lastPad_ = e.gbutton.which;
            refreshPads();
        }
        switch (e.gbutton.button) {
        case SDL_GAMEPAD_BUTTON_DPAD_UP: navPressed(NavDir::Up, 2); break;
        case SDL_GAMEPAD_BUTTON_DPAD_DOWN: navPressed(NavDir::Down, 2); break;
        case SDL_GAMEPAD_BUTTON_DPAD_LEFT: navPressed(NavDir::Left, 2); break;
        case SDL_GAMEPAD_BUTTON_DPAD_RIGHT: navPressed(NavDir::Right, 2); break;
        case SDL_GAMEPAD_BUTTON_SOUTH: in_.accept = true; break;
        case SDL_GAMEPAD_BUTTON_EAST:
            in_.back = true;
            backBy_ = "a controller, " + sdlPadText(e.gbutton.which);
            break;
        case SDL_GAMEPAD_BUTTON_WEST: in_.west = true; break;
        case SDL_GAMEPAD_BUTTON_NORTH: in_.north = true; break;
        case SDL_GAMEPAD_BUTTON_LEFT_SHOULDER: in_.pagePrev = true; break;
        case SDL_GAMEPAD_BUTTON_RIGHT_SHOULDER: in_.pageNext = true; break;
        case SDL_GAMEPAD_BUTTON_START: in_.launch = true; break;
        default: break;
        }
        break;
    }
    case SDL_EVENT_GAMEPAD_AXIS_MOTION: {
        if (e.gaxis.axis != SDL_GAMEPAD_AXIS_LEFTX && e.gaxis.axis != SDL_GAMEPAD_AXIS_LEFTY)
            break;
        SDL_Gamepad* g = SDL_GetGamepadFromID(e.gaxis.which);
        if (!g)
            break;
        const float x = SDL_GetGamepadAxis(g, SDL_GAMEPAD_AXIS_LEFTX) / 32767.0f;
        const float y = SDL_GetGamepadAxis(g, SDL_GAMEPAD_AXIS_LEFTY) / 32767.0f;
        NavDir& cur = stickDir_[e.gaxis.which];
        const float mag = std::max(std::fabs(x), std::fabs(y));
        NavDir d = cur;
        if (cur == NavDir::None && mag > kStickOn)
            d = std::fabs(x) > std::fabs(y) ? (x < 0 ? NavDir::Left : NavDir::Right) : (y < 0 ? NavDir::Up : NavDir::Down);
        else if (cur != NavDir::None && mag < kStickOff)
            d = NavDir::None;
        if (d != cur) {
            cur = d;
            if (d != NavDir::None) {
                userInput_ = true;
                setMode(InputMode::Gamepad);
                navPressed(d, 3);
                redraw_ = 2;
            }
        }
        break;
    }
    default:
        if (e.type == Worker::wakeEventType()) {
            worker_.runMainJobs();
            redraw_ = std::max(redraw_, 1);
        }
        break;
    }
}

void App::pollEvents(bool wait) {
    SDL_Event e;
    bool got = false;
    if (wait) {
        // Sleep until something happens, or until a held direction repeats.
        Sint32 timeout = -1;
        const Uint64 now = SDL_GetTicks();
        auto until = [&](Uint64 t) {
            const auto ms = static_cast<Sint32>(std::max<Sint64>(1, static_cast<Sint64>(t) - static_cast<Sint64>(now)));
            timeout = timeout < 0 ? ms : std::min(timeout, ms);
        };
        if (held_ != NavDir::None)
            until(nextRepeat_);
        if (scanDue_)
            until(scanDue_);
        if (listenUntil_)
            until(listenUntil_);
        if (st_.counting)
            until(now + kFrameMs);  // the countdown moves without any input
        if (steamDue_)
            until(steamDue_);
        if (launchForSteam_)
            until(launchForSteam_);
        if (importThread_)
            until(now + 2 * kFrameMs);  // the import's progress bar
        if (SDL_WaitEventTimeout(&e, timeout)) {
            handleEvent(e);
            got = true;
        }
    }
    while (SDL_PollEvent(&e)) {
        handleEvent(e);
        got = true;
    }
    (void)got;
    updateHeldNav();
    if (in_.nav != NavDir::None)
        redraw_ = std::max(redraw_, 2);
}

void App::frame() {
    int pw = 0, ph = 0;
    SDL_GetCurrentRenderOutputSize(renderer_, &pw, &ph);
    v_ = computeViewport(pw, ph);

    const Page pageAtStart = st_.page;
    const Id focusAtStart = ui_.focus();
    const bool popoverAtStart = st_.installPopover(), mikuAtStart = st_.miku.popover(), dlssAtStart = st_.dlss.popover();
    const bool menuAtStart = st_.launchMenu;

    // The system file prompt is up: the launcher behind it takes no input.
    if (st_.racers.stage == RacersView::Stage::Choosing || st_.miku.prompting) {
        const FrameInput keep = in_;
        in_ = FrameInput{};
        in_.mouse = keep.mouse;
        in_.mouseInWindow = keep.mouseInWindow;
    }

    // Page shortcuts that apply everywhere.
    const bool modal = st_.licencesOpen || st_.installPopover() || st_.launchMenu || st_.notice();
    if (!modal && (in_.pagePrev || in_.pageNext) &&
        std::find(std::begin(kTabPages), std::end(kTabPages), st_.page) != std::end(kTabPages)) {
        const int n = static_cast<int>(std::size(kTabPages));
        const int i = static_cast<int>(std::find(std::begin(kTabPages), std::end(kTabPages), st_.page) - std::begin(kTabPages));
        st_.page = kTabPages[(i + (in_.pageNext ? 1 : n - 1)) % n];
    }
    if (in_.launch && !modal && !st_.installing())
        st_.requestLaunch = true;
    // Leaving their page dismisses these.
    if (st_.page != Page::Main) {
        st_.banner = st_.launchMenu = st_.fix.updated = false;
        st_.error.clear();
    }

    ImGuiIO& io = ImGui::GetIO();
    io.DisplaySize = ImVec2(static_cast<float>(pw), static_cast<float>(ph));
    const Uint64 now = SDL_GetTicksNS();
    io.DeltaTime = lastFrame_ ? std::max(1e-4f, static_cast<float>(now - lastFrame_) / 1e9f) : 1.0f / 60;
    lastFrame_ = now;
    ImGui_ImplSDLRenderer3_NewFrame();
    ImGui::NewFrame();

    glyphImages_.beginFrame(v_.s);
    Painter painter(ImGui::GetBackgroundDrawList(), v_.s, &glyphImages_);
    if (import_) {
        RacersView& r = *import_->view;
        r.progress = import_->progress.done.load();
        r.downloading = import_->progress.downloading.load();
    }
    if (st_.notice()) {
        // Main underneath is inert.
        Ui inert;
        inert.beginFrame(FrameInput{}, InputMode::Mouse);
        Ctx under{inert, painter, v_, st_, art_};
        drawMain(under);
        st_.page = Page::Main;
        ui_.beginFrame(in_, mode_);
        Ctx c{ui_, painter, v_, st_, art_};
        drawNotice(c);
        if (!st_.notice())
            redraw_ = std::max(redraw_, 2);
    } else if (st_.dlss.popover()) {
        // The Display page underneath is inert.
        Ui inert;
        inert.beginFrame(FrameInput{}, InputMode::Mouse);
        Ctx under{inert, painter, v_, st_, art_};
        drawDisplay(under);
        st_.page = Page::Display;
        st_.requestDlss = false;
        st_.requestOpenFolder = 0;
        ui_.beginFrame(in_, mode_);
        Ctx c{ui_, painter, v_, st_, art_};
        drawDlssInstall(c);
    } else if (st_.installPopover()) {
        // The Mods page underneath is inert.
        Ui inert;
        inert.beginFrame(FrameInput{}, InputMode::Mouse);
        Ctx under{inert, painter, v_, st_, art_};
        st_.page = Page::Mods;
        drawMods(under);
        st_.page = Page::Mods;
        st_.requestImport = st_.requestMiku = st_.requestMikuFiles = false;
        st_.requestRacers = st_.requestMikuSwitch = -1;
        ui_.beginFrame(in_, mode_);
        Ctx c{ui_, painter, v_, st_, art_};
        drawRacerImport(c);
    } else if (st_.launchMenu) {
        // Main underneath is inert.
        Ui inert;
        inert.beginFrame(FrameInput{}, InputMode::Mouse);
        Ctx under{inert, painter, v_, st_, art_};
        drawMain(under);
        ui_.beginFrame(in_, mode_);
        Ctx c{ui_, painter, v_, st_, art_};
        drawLaunchMenu(c);
    } else if (st_.licencesOpen) {
        // The page underneath is inert.
        Ui inert;
        inert.beginFrame(FrameInput{}, InputMode::Mouse);
        Ctx under{inert, painter, v_, st_, art_};
        drawSettings(under);
        st_.page = Page::Settings;
        st_.requestOpenFolder = 0;
        st_.requestReset = false;
        st_.licencesOpen = true;
        ui_.beginFrame(in_, mode_);
        Ctx c{ui_, painter, v_, st_, art_};
        drawLicences(c);
    } else {
        ui_.beginFrame(in_, mode_);
        Ctx c{ui_, painter, v_, st_, art_};
        switch (st_.page) {
        case Page::Main: drawMain(c); break;
        case Page::Display: drawDisplay(c); break;
        case Page::Quality: drawQuality(c); break;
        case Page::Fixes: drawFixes(c); break;
        case Page::Mods: drawMods(c); break;
        case Page::Controls: drawControls(c); break;
        case Page::Settings: drawSettings(c); break;
        case Page::Bindings: drawBindings(c); break;
        case Page::Count: break;
        }
    }
    if (ui_.endFrame())
        redraw_ = std::max(redraw_, 1);
    if (st_.page == Page::Mods && pageAtStart != Page::Mods)
        refreshOnlineCode();
    if (st_.page == Page::Display && pageAtStart != Page::Display)
        refreshUpscalers();

    // Closing the popover gives focus back to the row it came from. Installed, DLSS's own row is gone.
    if (popoverAtStart && !st_.installPopover()) {
        ui_.setFocus(dlssAtStart ? makeId(st_.upscalers.dlss ? "Anti-aliasing" : "dlssget")
                                 : racersRow(mikuAtStart ? racers::Who::Miku : racers::Who::AvatarMii));
        redraw_ = std::max(redraw_, 2);
    }

    // The launch menu takes the focus while it's open, and gives it back to its button.
    if (menuAtStart != st_.launchMenu) {
        ui_.setFocus(makeId(st_.launchMenu ? "unpatched" : "launchmenu"));
        redraw_ = std::max(redraw_, 2);
    }

    // A page change restores where focus was on the new page.
    if (st_.page != pageAtStart) {
        pageFocus_[static_cast<int>(pageAtStart)] = focusAtStart;
        ui_.setFocus(pageFocus_[static_cast<int>(st_.page)]);
        redraw_ = std::max(redraw_, 2);
    }

    ImGui::Render();
    SDL_SetRenderDrawColor(renderer_, 255, 255, 255, 255);
    SDL_RenderClear(renderer_);
    ImGui_ImplSDLRenderer3_RenderDrawData(ImGui::GetDrawData(), renderer_);
    if (!screenshot_)
        SDL_RenderPresent(renderer_);

    // One frame's input is used once.
    const FrameInput keep = in_;
    in_ = FrameInput{};
    in_.mouse = keep.mouse;
    in_.mouseInWindow = keep.mouseInWindow;
    in_.mouseDown = keep.mouseDown;
}

void App::applyWindowMode() {
    LauncherPrefs& pr = prof_.prefs;
    if (pr.windowed) {
        SDL_SetWindowFullscreen(window_, false);
        SDL_SetWindowResizable(window_, true);
        SDL_SetWindowSize(window_, kMinWindowWidth, kMinWindowHeight);
        SDL_SetWindowPosition(window_, SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED);
    } else {
        // Fullscreen forgets the windowed size (docs/PLAN.md §6).
        pr.windowWidth = pr.windowHeight = 0;
        SDL_SetWindowFullscreen(window_, true);
    }
    prof_.prefsDirty = true;
    redraw_ = 2;
}

void App::launch(bool unpatched) {
    launchUnpatched_ = unpatched;
    // controllers.xml comes from a scan of what's connected now.
    if (scanBusy_ || scanDue_ || !scanned_ || st_.fix.busy) {
        launchWaiting_ = true;
        if (!scanBusy_ && (scanDue_ || !scanned_))
            scanDue_ = SDL_GetTicks();
        return;
    }
    rebuildPads();
    // Steam has to say which pads are on the game's own controls: bindings made here don't apply to those.
    if (!unpatched && prof_.patch.nativeSteamInput() && (steamState_ == SteamState::Starting ||
                       (steamState_ == SteamState::Ready && !steam_.settled() && hasCustomBindings(st_.pads, prof_.ini)))) {
        const Uint64 now = SDL_GetTicks();
        if (!launchForSteam_)
            launchForSteam_ = now + kSteamWait;
        if (now < launchForSteam_)
            return;
    }
    launchForSteam_ = 0;
    st_.counting = false;
    LaunchRequest req;
    req.gameArgs = opts_.gameArgs;
    req.unpatched = unpatched;
    st_.error.clear();
    setPlayers(req, st_.pads, scan_, prof_);
    // The game gets the screen to itself: no window, no GPU context left behind.
    SDL_HideWindow(window_);
    std::string error;
    if (steamState_ == SteamState::Ready) {  // the game's turn
        steam_.stop();
        steamState_ = SteamState::Off;
        steamDue_ = 0;
    }
    if (launchGame(prof_, req, error)) {
        launched_ = true;
        running_ = false;
        return;
    }
    launchUnpatched_ = false;
    log::write("launch failed: %s", error.c_str());
    st_.error = error;
    st_.page = Page::Main;  // which shows it
    SDL_ShowWindow(window_);
    redraw_ = 2;
}

void App::applyRequests() {
    if (st_.requestWindowMode) {
        st_.requestWindowMode = false;
        applyWindowMode();
    }
    if (st_.requestOpenFolder) {
        if (st_.requestOpenFolder == 3)
            win::ensureDir(prof_.paths.upscalersDir());
        openFolder(st_.requestOpenFolder == 1   ? prof_.paths.sartDir
                   : st_.requestOpenFolder == 3 ? prof_.paths.upscalersDir()
                   : st_.requestOpenFolder == 4 ? win::dirOf(prof_.paths.logsDir())
                                                : prof_.paths.gameDir);
        st_.requestOpenFolder = 0;
    }
    if (st_.requestOpenPage) {
        openPage(st_.requestOpenPage);
        st_.requestOpenPage = nullptr;
    }
    if (st_.requestProperties) {
        st_.requestProperties = false;
        openProperties();
    }
    if (st_.requestReset) {
        st_.requestReset = false;
        const bool wasWindowed = prof_.prefs.windowed;
        prof_.settings = recommendedFor(prof_, st_.desktop, st_.adapters);
        prof_.prefs = LauncherPrefs{};
        prof_.settingsDirty = prof_.prefsDirty = true;
        prof_.patch = PatchSettings{};
        prof_.patchDirty = true;
        if (wasWindowed != prof_.prefs.windowed)
            applyWindowMode();
    }
    if (st_.requestRebind) {
        st_.requestRebind = false;
        rebuildPads();
    }
    if (st_.requestSteamBindings >= 0) {
        const steam::Controller* c = steam_.on() ? steam_.pad(st_.requestSteamBindings) : nullptr;
        st_.steamPageFailed = !c || !steam_.client().showBindings(*c);
        log::write("Steam's controller page: %s", st_.steamPageFailed ? "didn't open" : "open");
        st_.requestSteamBindings = -1;
        redraw_ = 2;
    }
    if (st_.listenChannel >= 0 && !listenUntil_)
        listenUntil_ = SDL_GetTicks() + kListenTimeout;
    if (st_.requestIdentify) {
        if (SDL_Gamepad* g = SDL_GetGamepadFromID(st_.requestIdentify))
            SDL_RumbleGamepad(g, 0xC000, 0xC000, 400);
        st_.requestIdentify = 0;
    }
    if (st_.requestImport) {
        st_.requestImport = false;
        if (!st_.installing() && !st_.installPopover() && !st_.racersBusy())
            lookForImage();
    }
    if (st_.requestMiku || st_.requestMikuFiles) {
        const bool files = st_.requestMikuFiles;
        st_.requestMiku = st_.requestMikuFiles = false;
        if (!st_.installing() && !st_.installPopover() && !st_.racersBusy() && !st_.fix.busy) {
            st_.miku.fromFiles = files;
            if (files)
                st_.miku.stage = RacersView::Stage::Files;
            else
                startImport(racers::Who::Miku);
            redraw_ = std::max(redraw_, 2);
        }
    }
    if (st_.requestDlss) {
        st_.requestDlss = false;
        if (!st_.installing() && !st_.installPopover() && !st_.fix.busy) {
            startDlss();
            redraw_ = std::max(redraw_, 2);
        }
    }
    if (st_.requestMikuFile >= 0) {
        if (st_.miku.stage == RacersView::Stage::Files && !st_.miku.prompting)
            chooseMikuFile(st_.requestMikuFile);
        st_.requestMikuFile = -1;
    }
    if (st_.requestUseMikuFiles) {
        st_.requestUseMikuFiles = false;
        if (st_.miku.stage == RacersView::Stage::Files)
            startImport(racers::Who::Miku, win::wide(st_.miku.files[0]), win::wide(st_.miku.files[1]));
    }
    if (st_.requestUseFound) {
        st_.requestUseFound = false;
        if (st_.racers.stage == RacersView::Stage::Found)
            startImport(racers::Who::AvatarMii, win::wide(st_.racers.found));
    }
    if (st_.requestBrowse) {
        st_.requestBrowse = false;
        if (st_.racers.stage == RacersView::Stage::Found)
            chooseImage();
    }
    if (st_.requestCancelImport) {
        st_.requestCancelImport = false;
        if (import_) {
            import_->progress.cancel = true;
            import_->view->stage = RacersView::Stage::Cancelling;
        }
    }
    if (st_.requestRacers >= 0) {
        switchRacers(racers::Who::AvatarMii, st_.requestRacers == 1);
        st_.requestRacers = -1;
    }
    if (st_.requestMikuSwitch >= 0) {
        switchRacers(racers::Who::Miku, st_.requestMikuSwitch == 1);
        st_.requestMikuSwitch = -1;
    }
    if (st_.requestLaunch || st_.requestUnpatched) {
        const bool unpatched = st_.requestUnpatched;
        st_.requestLaunch = st_.requestUnpatched = false;
        // Never while the game folder is changing.
        if (!st_.installing() && !st_.installPopover())
            launch(unpatched);
    }
    if (st_.requestQuit) {
        st_.requestQuit = false;
        log::write("closing: %s%s%s", st_.quitWhy, st_.quitByBack ? ", on " : "", st_.quitByBack ? backBy_.c_str() : "");
        st_.quitByBack = false;
        if (importThread_) {
            // Closing cancels the import, which puts everything back first.
            import_->progress.cancel = true;
            import_->view->stage = RacersView::Stage::Cancelling;
            quitAfterImport_ = true;
            redraw_ = 2;
        } else {
            running_ = false;
        }
    }
}

int App::screenshot() {
    const PageSpec ps = parsePageSpec(win::u8(opts_.page));
    const int w = opts_.width > 0 ? opts_.width : 1920, h = opts_.height > 0 ? opts_.height : 1080;
    // The real renderer when there's a display (a hidden window, drawing into a texture);
    // SDL's software renderer otherwise, which mis-draws some large shapes.
    SDL_Surface* soft = nullptr;
    SDL_Texture* target = nullptr;
    SDL_SetHint(SDL_HINT_RENDER_DRIVER, win::isWine() ? "opengl" : "direct3d11");
    if (SDL_Init(SDL_INIT_VIDEO) && (window_ = SDL_CreateWindow("Transformed Launcher", 320, 200, SDL_WINDOW_HIDDEN)) &&
        (renderer_ = SDL_CreateRenderer(window_, nullptr)) &&
        (target = SDL_CreateTexture(renderer_, SDL_PIXELFORMAT_ARGB8888, SDL_TEXTUREACCESS_TARGET, w, h))) {
        SDL_SetRenderTarget(renderer_, target);
    } else {
        if (renderer_)
            SDL_DestroyRenderer(renderer_);
        soft = SDL_CreateSurface(w, h, SDL_PIXELFORMAT_XRGB8888);
        renderer_ = soft ? SDL_CreateSoftwareRenderer(soft) : nullptr;
    }
    if (!renderer_) {
        log::write("screenshot renderer: %s", SDL_GetError());
        return 1;
    }
    log::write("screenshot with %s", SDL_GetRendererName(renderer_));
    screenshot_ = true;
    initImGui();
    pack_.load(prof_.paths.artPack());
    art_.init(renderer_, nullptr, &pack_);
    glyphImages_.init(renderer_);
    art_.setSynchronous(true);
    st_.page = ps.page;
    st_.licencesOpen = ps.licences;
    st_.adaptersReady = true;
    st_.adapters = enumerateAdapters();
    if (ps.rtx)
        for (Adapter& a : st_.adapters)
            a.name = "NVIDIA GeForce RTX 3090";
    if (ps.laptop) {
        for (Adapter& a : st_.adapters)
            a.name = "Intel(R) Iris(R) Xe Graphics";
        st_.cards = {"Intel(R) Iris(R) Xe Graphics", "NVIDIA GeForce RTX 4060 Laptop GPU"};
    }
    st_.wine = !ps.windows;
    st_.protonHdr = !ps.valve;
    prof_.patch.hdr = prof_.patch.hdr || ps.hdr;
    if (ps.hdr)
        prof_.patch.hdrOutput = ps.hdrOther ? kHdr10 + kScrgb - bestHdrOutput(st_.wine) : kHdrAuto;
    refreshUpscalers();
    if (ps.noDlss || (ps.dlss != RacersView::Stage::None && ps.dlss != RacersView::Stage::Done)) {
        st_.upscalers.dlss = false;
        st_.upscalers.dlssVersion.clear();
    }
    if (ps.radeon) {
        st_.cards = {"AMD Radeon RX 6850M XT"};
        st_.adapters.clear();
        st_.upscalers.helper = st_.upscalers.fsr = true;
        prof_.patch.upscaler = 1;
    }
    if (ps.compat)  // as in GitHub issue 6, with the game's for all users, and from Steam alone
        st_.compatibility = ps.compat == 3 ? CompatibilityModes{"Windows 7", false, "", false, "steam.exe"}
                                           : CompatibilityModes{"Windows 7", true, "Windows 8", ps.compat == 2, "steam.exe"};
    if (ps.trial)
        prof_.trial = UpscalerTrial{ps.trial != 3, ps.trial == 2 ? 2 : 1, ps.trial == 4 ? 4 : 3, ps.trial == 4 ? "FSR 4.1.2" : "", ""};
    st_.dlss.stage = ps.dlss;
    st_.dlss.progress = 0.37f;
    st_.dlss.message = "The download broke off.";
    mode_ = ps.mode;
    st_.glyphs = ps.family;
    if (ps.demo) {
        st_.pads = demoPads(prof_.ini, controllerDatabase(prof_.paths.exeDir), ps.actions ? 1 : 0);
        st_.steamOn = ps.actions || ps.otherLayout;
        if (ps.actions)
            st_.steamBindings = demoBindings();
        st_.padsReady = true;
        st_.steamInput = true;
        st_.glyphs = st_.pads[0].family = ps.family;
        st_.glyphDevice = st_.pads[0].name + " \xC2\xB7 P1";
    }
    st_.bindingsPlayer = ps.player;
    st_.bindingsKeys = ps.keyboard;
    if (ps.listening) {
        st_.listenChannel = action::Accelerate;
        st_.listenDigital = false;
    }
    st_.launchMenu = ps.launchMenu;
    if (ps.noFix)
        st_.fix.error = "The game folder can't be written to.";
    st_.fix.updated = ps.updated;
    if (ps.counting) {
        st_.counting = true;
        st_.countdownProgress = 1.0f / 3;
        st_.countdownLeft = 2;
    }
    {
        const racers::RacerStatus ms = racers::racerStatus(prof_.paths, racers::Who::Miku);
        st_.miku.known = true;
        st_.miku.installed = (ms.installed && !ps.noRacers) || ps.miku == RacersView::Stage::Done;
        st_.miku.enabled = (ms.enabled && !ps.noRacers) || ps.miku == RacersView::Stage::Done;
        st_.miku.stage = ps.miku;
        st_.miku.downloading = ps.mikuDownloading;
        if (ps.mikuChosen) {
            st_.miku.files[0] = "C:\\Users\\Player\\Downloads\\hatsune_miku_58f4f.zip";
            st_.miku.files[1] = "C:\\Users\\Player\\Downloads\\hatsune_miku_voice_replacement_mod_v11_1512f (1).rar";
        }
        st_.miku.progress = ps.mikuDownloading ? 0.31f : 0.86f;
        st_.miku.message = "The download from GameBanana broke off.";
        const racers::RacerStatus rs = racers::racerStatus(prof_.paths, racers::Who::AvatarMii);
        st_.racers.known = true;
        st_.racers.installed = rs.installed && !ps.noRacers;
        st_.racers.enabled = rs.enabled && !ps.noRacers;
        st_.racers.stage = ps.racers;
        st_.racers.progress = 0.42f;
        st_.racers.message = "That's not an Xbox 360 disc image.";
        st_.racers.found = "Z:\\Games\\SART\\Sonic & All-Stars Racing Transformed (USA, Europe).iso";
        if (ps.racers == RacersView::Stage::Done)
            st_.racers.installed = st_.racers.enabled = true;
    }
    if (ps.online) {
        prof_.patch.online = true;
        st_.onlineCode = "tp1-4f35bb32";
    }
    st_.banner = prof_.firstRun;
    for (int i = 0; i < 3; ++i)  // focus settles on the page's default
        frame();
    SDL_Surface* shot = soft ? soft : SDL_RenderReadPixels(renderer_, nullptr);
    const std::string path = win::u8(opts_.screenshot);
    const bool ok = shot && SDL_SaveBMP(shot, path.c_str());
    if (!ok)
        log::write("screenshot: %s", SDL_GetError());
    if (shot && shot != soft)
        SDL_DestroySurface(shot);
    art_.shutdown();
    glyphImages_.shutdown();
    ImGui_ImplSDLRenderer3_Shutdown();
    ImGui::DestroyContext();
    SDL_DestroyRenderer(renderer_);
    renderer_ = nullptr;
    if (soft)
        SDL_DestroySurface(soft);
    if (window_)
        SDL_DestroyWindow(window_);
    window_ = nullptr;
    SDL_Quit();
    return ok ? 0 : 1;
}

int App::run() {
    st_.desktop = desktopMode();
    st_.gameFound = win::fileExists(prof_.paths.gameExe());
    st_.wine = win::isWine();
    st_.protonHdr = protonShowsHdr();
    if (prof_.firstRun || !prof_.settingsExisted) {
        applyFirstRun(prof_, st_.desktop, {});
        st_.banner = true;
    }
    if (!opts_.screenshot.empty())
        return screenshot();

    if (!createWindow()) {
        log::write("closing: no window");
        shutdown();
        return 1;
    }
    initImGui();
    pack_.load(prof_.paths.artPack());
    art_.init(renderer_, &worker_, &pack_);
    glyphImages_.init(renderer_);
    worker_.start();
    if (prof_.prefs.compatibilityWarning)
        st_.compatibility = compatibilityModes(prof_.paths);
    if (st_.notice())
        log::write("message shown: %s", st_.compatibility.any() ? "compatibility mode" : "FSR or DLSS turned off");
    begin();

    // The first frame decodes the art on the spot, so the window never shows without it.
    art_.setSynchronous(true);
    frame();
    art_.setSynchronous(false);
    SDL_ShowWindow(window_);
    frame();
    log::write("first frame at %.0f ms", log::sinceStartMs());
    shown_ = true;
    begin();

    // Controllers after the window is up: enumerating them can take a while. Under Proton
    // with Steam Input on, Wine shows only Steam's virtual pads, as 045e:028e, and Steam's
    // ignore list (meant to hide the physical pads) names that ID too: drop the list.
    if (win::isWine())
        SDL_SetHintWithPriority(SDL_HINT_GAMECONTROLLER_IGNORE_DEVICES, "", SDL_HINT_OVERRIDE);
    SDL_InitSubSystem(SDL_INIT_GAMEPAD);
    refreshPads();

    while (running_) {
        pollEvents(redraw_ == 0);
        const Uint64 now = SDL_GetTicks();
        if (scanDue_ && now >= scanDue_ && !scanBusy_)
            startScan();
        if (listenUntil_ && now >= listenUntil_)
            finishListen(std::nullopt);
        updateCountdown();
        updateSteam();
        if (import_) {
            const int pct = static_cast<int>(import_->progress.done.load() * 100);
            if (pct != importShown_) {
                importShown_ = pct;
                redraw_ = std::max(redraw_, 1);
            }
        }
        if (redraw_ > 0) {
            --redraw_;  // frame() may ask for more
            frame();
        }
        applyRequests();
        begin();
    }
    if (!launched_) {
        log::write("closed without launching");
        worker_.stop();  // it may be writing TransformedFix.ini
        if (prof_.settingsDirty || prof_.prefsDirty || prof_.patchDirty || prof_.trialSettled || prof_.firstRun)
            saveProfile(prof_);
    }
    shutdown();
    return 0;
}

} // namespace

int runUi(Profile& profile, const Options& opts) {
    App app(profile, opts);
    return app.run();
}

} // namespace tl::ui
