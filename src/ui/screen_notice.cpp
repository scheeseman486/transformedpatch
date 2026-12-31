// What the player has to know before anything else, over Main: a compatibility mode, or that FSR or DLSS didn't survive
// the last game.

#include "ui/screens.h"
#include "ui/widgets.h"

#include <algorithm>
#include <iterator>

namespace tl::ui {

namespace {

struct Choice {
    const char* id;
    std::string text;
    ButtonStyle style;
};

// The last choice is the one that's focused, and what Back does is `back`. Returns the one chosen, or -1.
template <std::size_t N>
int notice(Ctx& c, const char* title, const std::string& body, const Choice (&choices)[N], int back) {
    const Painter& p = c.p;
    const float w = std::min(760.0f, c.v.contentW), innerW = w - 72, bh = 52;
    const float bodyH = p.wrappedHeight(Font::Medium, 18, innerW, body, 26);
    const Rect panel = popoverPanel(c, w, 28 + 52 + 14 + bodyH + 32 + bh + 28);
    const float x = panel.x + 36, by = panel.b() - 28 - bh;
    p.text(Font::Title, 44, x, panel.y + 28, col::Navy, title, 0, 52);
    p.textWrapped(Font::Medium, 18, x, panel.y + 28 + 52 + 14, innerW, col::Ink2, body, 26);

    int chosen = -1;
    float right = panel.r() - 36;
    for (std::size_t i = N; i-- > 0;) {
        const float bw = std::max(110.0f, buttonWidth(c, choices[i].text, 16, false));
        if (button(c, makeId(choices[i].id), {right - bw, by, bw, bh}, choices[i].text, choices[i].style))
            chosen = static_cast<int>(i);
        right -= bw + 12;
    }
    c.ui.setDefaultFocus(makeId(choices[N - 1].id));
    static const Hint kHints[] = {{Btn::Dpad, "Navigate"}, {Btn::South, "Select"}, {Btn::East, "Close"}};
    hintBar(c, kHints);
    return chosen < 0 && c.ui.input().back ? back : chosen;
}

} // namespace

void drawNotice(Ctx& c) {
    AppState& st = c.st;
    Profile& prof = *st.profile;
    if (st.compatibility.any()) {
        // Steam's own setting is on Steam's file, which isn't ours to open.
        const bool ours = !st.compatibility.launcher.empty() || !st.compatibility.game.empty();
        const Choice kChoices[] = {{"compatnever", "Don't show again", ButtonStyle::Outline},
                                   {"compatgo", "Continue", ButtonStyle::Light},
                                   {"compatopen", ours ? "Open Properties" : "Quit", ButtonStyle::Primary}};
        const int i = notice(c, "COMPATIBILITY MODE", compatibilityText(st.compatibility), kChoices, 1);
        if (i == 0) {
            prof.prefs.compatibilityWarning = false;
            prof.prefsDirty = true;
        }
        if (i == 0 || i == 1)
            st.compatibility = {};
        if (i == 2 && ours)
            st.requestProperties = true;
        else if (i == 2)
            st.requestQuit = true, st.quitWhy = "the compatibility message";
        return;
    }
    if (!prof.trial)
        return;
    const std::string name = upscalerName(prof.trial->upscaler, prof.trial->fsrVersion);
    const std::string title = std::string(prof.trial->upscaler == 2 ? "DLSS" : "FSR") + " TURNED OFF";
    const std::string body = trialSaid(*prof.trial) + ", so anti-aliasing is back to FXAA." +
                             (wasFsr4(*prof.trial) ? " FSR 3.1 may still work. It's on the Display page." : " You can turn it on again on the Display page.");
    const Choice kChoices[] = {{"trialkeep", "Keep " + name, ButtonStyle::Light}, {"trialok", "OK", ButtonStyle::Primary}};
    if (const int i = notice(c, title.c_str(), body, kChoices, 1); i >= 0)
        st.trialAnswer = i == 1 ? 1 : 2;
}

} // namespace tl::ui
