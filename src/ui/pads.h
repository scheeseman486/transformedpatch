#pragma once
// The connected pads as the UI and the game see them (docs/PLAN.md §5): the DirectInput
// scan says what the game gets; SDL adds names, glyphs, rumble and rebinding.

#include "platform/controllers.h"
#include "ui/state.h"

#include <string>
#include <vector>

namespace tl::ui {

struct SdlPad {
    unsigned id = 0;
    std::uint16_t vid = 0, pid = 0;
    std::string name;
    PadFamily family = PadFamily::Xbox;
    bool steamHandle = false;
};

// Player order. `scan` is null until the first scan is back: the views then come from SDL
// alone. `launching` is the SDL id of the pad that goes first, or 0. `actions` has a bit for each of Steam's slots whose pad is
// on the game's own controls: bindings made in the launcher would come on top of those, so they don't apply.
std::vector<PadView> buildPadViews(const ControllerScan* scan, const std::vector<SdlPad>& sdl, unsigned launching,
                                   const Ini& ini, const std::string& db, unsigned actions = 0);
bool hasCustomBindings(const std::vector<PadView>& views, const Ini& ini);  // on a pad that comes through Steam Input

// controllers.xml for these pads; Player 1 also gets the keyboard, unless that is switched off.
std::string controllersXmlFor(const std::vector<PadView>& views, const Profile& profile);

} // namespace tl::ui
