#include "ui/pads.h"

#include "core/pad_slots.h"
#include "core/players.h"
#include "launch/game_launcher.h"
#include "platform/log.h"

#include <algorithm>
#include <cstdio>

namespace tl::ui {

namespace {

std::string hexModel(std::uint16_t vid, std::uint16_t pid) {
    char buf[16];
    std::snprintf(buf, sizeof buf, "%04x:%04x", vid, pid);
    return buf;
}

std::vector<PadView> sdlOnly(const std::vector<SdlPad>& sdl, unsigned launching) {
    std::vector<PadView> out;
    for (int pass = 0; pass < 2; ++pass)
        for (const SdlPad& s : sdl) {
            if ((s.id == launching) != (pass == 0) || out.size() == 4)
                continue;
            PadView pv;
            pv.name = s.name;
            pv.family = s.steamHandle ? throughSteam(s.family) : s.family;
            pv.sdlId = s.id;
            pv.sub = s.steamHandle ? "Steam Input" : "";
            out.push_back(std::move(pv));
        }
    return out;
}

// "DualSense (Steam Input), 045e:028e {instance}, XInput slot 0"
std::string playerText(const PadView& v, const ControllerScan& scan) {
    std::string t = v.name + (v.sub.empty() ? "" : " (" + v.sub + ")");
    if (v.device >= 0 && v.device < static_cast<int>(scan.pads.size())) {
        const PadDevice& d = scan.pads[static_cast<std::size_t>(v.device)];
        t += ", " + hexModel(d.vid, d.pid) + " " + d.instance.toString();
        if (d.xinputPath)
            t += d.slot < 0 ? std::string(d.asleep ? ", not connected" : ", XInput slot unknown") : ", XInput slot " + std::to_string(d.slot);
        if (d.xinputPath && d.slot != d.number)
            t += ", the game starts with slot " + std::to_string(d.number);
    }
    return t + (v.limited ? ", limited" : "") + (v.bind.layoutKnown ? "" : ", unknown layout");
}

// Whom controllersXmlFor gives which pad, or the keyboard.
std::string plannedPadsFor(const std::vector<PadView>& views, const ControllerScan& scan, const Profile& profile) {
    std::vector<PlannedPad> players;
    for (const PadView& v : views)
        if (v.device >= 0 && v.device < static_cast<int>(scan.pads.size())) {
            const PadDevice& d = scan.pads[static_cast<std::size_t>(v.device)];
            players.push_back({d.instance, d.vid, d.pid, d.xinputPath});
        }
    if (players.empty() && profile.prefs.keyboardFallback)
        players.push_back({kSysKeyboard, 0, 0, false, true});
    return plannedText(players);
}

} // namespace

std::vector<PadView> buildPadViews(const ControllerScan* scan, const std::vector<SdlPad>& sdl, unsigned launching,
                                   const Ini& ini, const std::string& db, unsigned actions) {
    if (!scan || !scan->directInputOk)
        return sdlOnly(sdl, launching);

    std::vector<SdlPadId> ids;
    for (const SdlPad& s : sdl)
        ids.push_back({s.vid, s.pid, s.slot});
    const std::vector<int> match = matchSdlPads(ids, scan->pads, scan->steamSlots);
    std::vector<const SdlPad*> sdlOf(scan->pads.size(), nullptr);
    int launchingDevice = -1;
    for (std::size_t i = 0; i < sdl.size(); ++i)
        if (match[i] >= 0) {
            sdlOf[static_cast<std::size_t>(match[i])] = &sdl[i];
            if (launching && sdl[i].id == launching)
                launchingDevice = match[i];
        }

    std::vector<PadView> out;
    for (const int d : playerOrder(scan->pads, launchingDevice)) {
        const PadDevice& dev = scan->pads[static_cast<std::size_t>(d)];
        const SdlPad* s = sdlOf[static_cast<std::size_t>(d)];
        const SteamVirtualPad* steam = steamPadFor(dev, scan->steamSlots);
        PadView pv;
        pv.device = d;
        pv.family = padFamily(dev.vid, dev.pid, steam);  // as the fix decides it in the game
        pv.instance = dev.instance;
        pv.sdlId = s ? s->id : 0;
        if (steam) {
            pv.name = steam->name;
            pv.sub = "Steam Input";
            pv.model = hexModel(steam->vid, steam->pid);
            pv.steamSlot = steam->slot;
            pv.actions = steam->slot >= 0 && steam->slot < 4 && (actions >> steam->slot & 1);
        } else {
            pv.name = s && !s->name.empty() ? s->name : dev.name;
            pv.sub = dev.xinputPath ? "XInput" : "DirectInput";
            pv.model = modelKey(dev);
        }
        const std::optional<GamepadMapping> mapping = findMapping(db, dev.vid, dev.pid);
        pv.bind = bindPad(dev, mapping ? &*mapping : nullptr, pv.actions ? CustomBindings{} : readCustom(ini, pv.model));
        PadWarnings w = warningsFor(dev, pv.bind, scan->wmiOk);
        pv.limited = !w.warning.empty();
        pv.warning = std::move(w.warning);
        pv.fixes = std::move(w.fixes);
        pv.note = std::move(w.note);
        out.push_back(std::move(pv));
    }
    return out;
}

bool hasCustomBindings(const std::vector<PadView>& views, const Ini& ini) {
    for (const PadView& pv : views)
        if (pv.steamSlot >= 0 && !readCustom(ini, pv.model).empty())
            return true;
    return false;
}

std::string controllersXmlFor(const std::vector<PadView>& views, const Profile& profile) {
    std::vector<PlayerBinding> players;
    for (const PadView& pv : views)
        if (pv.device >= 0)
            players.push_back({pv.instance, pv.bind.pad});
    std::optional<VirtualPad> keyboard;
    if (profile.prefs.keyboardFallback)
        keyboard = keyboardPad(readCustomKeys(profile.ini));
    return controllersText(makeControllerConfig(players, keyboard));
}

void setPlayers(LaunchRequest& req, const std::vector<PadView>& views, const ControllerScan& scan, const Profile& profile) {
    req.controllersXml = controllersXmlFor(views, profile);
    req.pads = plannedPadsFor(views, scan, profile);
    if (std::none_of(views.begin(), views.end(), [](const PadView& v) { return v.device >= 0; }))
        log::write("players: %s", profile.prefs.keyboardFallback ? "the keyboard only" : "none");
    for (std::size_t i = 0; i < views.size(); ++i)
        log::write("player %u: %s", static_cast<unsigned>(i + 1), playerText(views[i], scan).c_str());
}

} // namespace tl::ui
