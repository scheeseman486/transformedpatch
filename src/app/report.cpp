#include "app/report.h"

#include "core/launch_check.h"
#include "core/players.h"
#include "fix/content_id.h"
#include "platform/controllers.h"
#include "platform/display.h"
#include "platform/event_log.h"
#include "platform/system_info.h"
#include "platform/win.h"
#include "racers/install.h"
#include "ui/pads.h"
#include "ui/screens.h"

#include <cstdarg>
#include <cstdio>

namespace tl {

namespace {

class Text {
public:
    void line(const char* fmt, ...) __attribute__((format(printf, 2, 3))) {
        char buf[1024];
        va_list ap;
        va_start(ap, fmt);
        std::vsnprintf(buf, sizeof buf, fmt, ap);
        va_end(ap);
        out_ += buf;
        out_ += "\r\n";
    }
    void blank() { out_ += "\r\n"; }
    void raw(const std::string& s) { out_ += s; }
    std::string take() { return std::move(out_); }

private:
    std::string out_;
};

const char* presetName(Preset p) {
    switch (p) {
    case Preset::Low: return "Low";
    case Preset::Normal: return "Normal";
    case Preset::High: return "High";
    case Preset::Custom: return "Custom";
    }
    return "?";
}

const char* tableName(GameTable t) {
    switch (t) {
    case GameTable::XInput: return "XInput";
    case GameTable::Xbox: return "DirectInput, Xbox 360 table";
    case GameTable::Generic: return "DirectInput, generic table";
    }
    return "?";
}

} // namespace

std::string diagnosticsReport(const Profile& profile) {
    Text t;
    const Paths& paths = profile.paths;
    t.line("Transformed Launcher %s", TL_VERSION);
    t.line("%s", osVersion().c_str());
    t.blank();
    t.line("Launcher: %s", win::u8(paths.exeDir).c_str());
    t.line("Game:     %s (%s)", win::u8(paths.gameExe()).c_str(), win::fileExists(paths.gameExe()) ? "found" : "missing");
    t.line("Configs:  %s", win::u8(paths.sartDir).c_str());
    t.line("Patch's settings and racers: %s", paths.inDocuments() ? "in TransformedPatch there" : "in the game's folder");
    t.line("Steam:    %s", steamText().c_str());
    if (const std::string c = compatibilityOf(paths.gameExe()); !c.empty())
        t.line("Compatibility settings for the game: %s", c.c_str());

    int hz = 0;
    const DisplayMode desktop = desktopMode(&hz);
    t.blank();
    t.line("Desktop: %d x %d at %d Hz", desktop.width, desktop.height, hz);
    const std::vector<Adapter> adapters = enumerateAdapters();
    for (const Adapter& a : adapters) {
        const std::string largest =
            a.modes.empty() ? "none" : std::to_string(a.modes.back().width) + " x " + std::to_string(a.modes.back().height);
        t.line("Adapter %u: %s, %s; %u sizes at 60 Hz, largest %s", a.index, a.name.c_str(), a.id.toString().c_str(),
               static_cast<unsigned>(a.modes.size()), largest.c_str());
    }
    if (adapters.empty())
        t.line("No D3D9 adapters.");
    for (const std::string& card : graphicsCards())
        t.line("Graphics card: %s", card.c_str());

    const GameSettings& s = profile.settings;
    t.blank();
    if (profile.settingsExisted) {
        bool known = false;
        for (const Adapter& a : adapters)
            known = known || a.id == s.adapter;
        t.line("settings.xml: %d x %d %s, preset %s, V-Sync %s, %s; adapter %s%s", s.width, s.height,
               s.fullscreen ? "fullscreen" : "windowed", presetName(s.preset), s.vsync ? "on" : "off",
               ui::languageName(s.language), s.adapter.toString().c_str(), known ? "" : " (no adapter has it)");
    } else {
        t.line("settings.xml: missing or unreadable");
    }
    const LauncherPrefs& pr = profile.prefs;
    t.line("launcher.ini: %s; auto launch %d s; %s; launching pad is P1 %s", profile.firstRun ? "missing (first run)" : "present",
           pr.autoLaunchSeconds, pr.windowed ? "windowed" : "fullscreen", pr.launchingPadIsPlayer1 ? "on" : "off");

    const PatchSettings& pt = profile.patch;
    const bool avatarMii = profile.patchInstalled && racers::racerStatus(paths, racers::Who::AvatarMii).enabled;
    const bool miku = profile.patchInstalled && racers::racerStatus(paths, racers::Who::Miku).enabled;
    const bool racersOn = avatarMii || miku;
    std::string hdr = "off";
    if (pt.hdr)
        hdr = std::string("on (") + std::string(hdrOutputName(hdrOutputUsed(pt.hdrOutput, win::isWine()))) +
              (pt.hdrOutput == kHdrAuto ? ", chosen for this system)" : ", chosen by hand)") + (protonShowsHdr() ? "" : ", which this Proton can't show");
    if (profile.patchInstalled)
        t.line("Runtime patch: %s; frame rate %d, scale %g, HDR %s, AF %d, shadows %d to %d, 2-player split %s, racers %s, Online %s",
               pt.enabled ? "on" : "off", pt.frameRate, static_cast<double>(pt.renderScale), hdr.c_str(), pt.anisotropic, pt.shadowMapSize,
               pt.shadowDistance, pt.splitScreenLayout ? "side by side" : "top/bottom", racersOn ? "on" : "off",
               pt.enabled ? pt.online ? "patched players only" : "off" : racersOn ? "off" : "on");
    else
        t.line("Runtime patch: not installed");
    if (std::string text; win::readFile(paths.patchLog(), text))
        if (const std::string line = antialiasingLine(text); !line.empty())
            t.line("The last game: %s", line.c_str());
    if (racersOn)
        t.line("Added racers: %s%s%s", avatarMii ? "Avatar and Mii" : "", avatarMii && miku ? ", " : "", miku ? "Hatsune Miku" : "");
    if (profile.patchInstalled && pt.enabled && pt.online) {
        const content_id::Result r = content_id::compute(paths.gameDir + L"\\", paths.places());
        t.line("Online match code: %s (%s)", r.ok ? content_id::code(r).c_str() : "unreadable", r.parts.c_str());
    }

    const ControllerScan scan = scanControllers();
    t.blank();
    t.line("Controllers: DirectInput %s, WMI %s, %u Steam Input slot(s)", scan.directInputOk ? "ok" : "failed",
           !scan.wmiAsked ? "not needed" : scan.wmiOk ? "ok" : "failed", static_cast<unsigned>(scan.steamSlots.size()));
    for (const SteamVirtualPad& sp : scan.steamSlots)
        t.line("  Steam slot %d: %s %04x:%04x, type %s", sp.slot, sp.name.c_str(), sp.vid, sp.pid, sp.type.c_str());
    t.line("XInput slots: %s", slotsText(scan.slots).c_str());
    static const char* const kAxisNames[] = {"X", "Y", "Z", "Rx", "Ry", "Rz", "Slider0", "Slider1"};
    for (const PadDevice& d : scan.pads) {
        std::string axes;
        for (DiAxis a : d.axes)
            axes += std::string(axes.empty() ? "" : " ") + kAxisNames[static_cast<int>(a)];
        t.line("  \"%s\" %04x:%04x %s, %d buttons, axes %s%s", d.name.c_str(), d.vid, d.pid, d.instance.toString().c_str(),
               d.buttons, axes.c_str(), (std::string(d.igPath ? ", IG_ path" : "") + (d.duplicate ? ", the same controller again" : "") +
                                         (d.slot >= 0 ? ", XInput slot " + std::to_string(d.slot) : "")).c_str());
    }
    const std::string& db = controllerDatabase(paths.exeDir);
    const auto views = ui::buildPadViews(&scan, {}, 0, profile.ini, db);
    for (std::size_t i = 0; i < views.size(); ++i) {
        const ui::PadView& v = views[i];
        const PadDevice& d = scan.pads[static_cast<std::size_t>(v.device)];
        const auto mapping = findMapping(db, d.vid, d.pid);
        t.line("Player %u: %s (%s); %s buttons; %s; layout %s", static_cast<unsigned>(i + 1), v.name.c_str(), v.sub.c_str(),
               padFamilyName(v.family), tableName(v.bind.table),
               d.xinputPath ? "XInput" : d.igPath ? "Xbox 360 DirectInput" : mapping ? mapping->guid.c_str() : "unknown");
        if (!v.warning.empty())
            t.line("  Warning: %s", v.warning.c_str());
        if (!v.note.empty())
            t.line("  Note: %s", v.note.c_str());
        if (!readCustom(profile.ini, v.model).empty())
            t.line("  Custom bindings for %s", v.model.c_str());
    }
    if (profile.prefs.keyboardFallback)
        t.line(views.empty() ? "No controllers: the keyboard is Player 1." : "The keyboard is Player 1's too.");
    else if (views.empty())
        t.line("No controllers, and the keyboard is off: no players.");

    if (const std::vector<std::string> notes = windowsNotes(paths.gameDir); !notes.empty()) {
        t.blank();
        t.line("Windows' own notes, last 14 days:");
        for (const std::string& n : notes)
            t.line("  %s", n.c_str());
    }

    t.blank();
    t.line("controllers.xml for the next launch:");
    t.raw(ui::controllersXmlFor(views, profile));
    return t.take();
}

} // namespace tl
