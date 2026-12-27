// Fixes (docs/PLAN.md §6, mockup R4): the patch's fixes for the game's own bugs, each with a switch.

#include "ui/screens.h"
#include "ui/widgets.h"

#include <algorithm>

namespace tl::ui {

void drawFixes(Ctx& c) {
    AppState& st = c.st;
    Profile& prof = *st.profile;
    PatchSettings& p = prof.patch;
    const PatchSettings before = p;
    const Viewport& v = c.v;

    if (pageHeader(c, "FIXES", true) || c.ui.input().back)
        st.page = Page::Main;

    const float x = v.left, w = std::min(820.0f, v.contentW);
    float y = metric::TopPad + 72 + 44;
    sectionHead(c, x, y, "FIXES");
    y += 24 + 6 + 10;
    if (!st.fix.error.empty()) {
        warnBox(c, {x, y, w, 52}, "The patch couldn't be installed. " + st.fix.error);
        y += 62;
    }
    p.fixTrackDecals = switchRow(c, makeId("trackdecals"), {x, y, w, 60},
                                 "Fix incorrect scorch marks appearing in Rogue's Landing Lap 1", p.fixTrackDecals);
    c.ui.setDefaultFocus(makeId("trackdecals"));
    y += 70;
    p.steamInput = switchRow(c, makeId("steaminput"), {x, y, w, 60}, "Steam Input support", p.steamInput);
    y += 70;
    p.dpiAware = switchRow(c, makeId("dpi"), {x, y, w, 60}, "Ignore Windows scaling", p.dpiAware);
    y += 70;
    p.buttonIcons = switchRow(c, makeId("icons"), {x, y, w, 60}, "Match controller glyphs to Player 1's controller", p.buttonIcons);
    y += 70;
    static const char* const kSkip[] = {"Off", "Allow Skip", "Auto Skip"};
    p.skipIntro = optionRow(c, makeId("skipintro"), {x, y, w, 60}, "Skip logos, intro and credits", kSkip, p.skipIntro, 14);

    if (!(p == before))
        prof.patchDirty = true;
    static const Hint kHints[] = {{Btn::Dpad, "Navigate"}, {Btn::South, "Change"}, {Btn::East, "Back"},
                                  {Btn::LB, "Pages", true, Btn::RB}, {Btn::Menu, "Launch"}};
    hintBar(c, kHints);
}

} // namespace tl::ui
