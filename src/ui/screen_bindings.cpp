// Bindings (docs/PLAN.md §6, mockup "Bindings"): what each of the game's controls is on
// one player's pad. South rebinds a race row, West clears it, North resets the pad. The
// menus' buttons are the game's own and only shown.

#include "ui/screens.h"
#include "ui/widgets.h"

#include "core/players.h"
#include "core/steam_layout.h"

#include <SDL3/SDL_keyboard.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <iterator>

namespace tl::ui {

namespace {

struct Row {
    const char* label;
    bool digital;
    int channel;  // vbutton or action
};

// controllers.xml's channels in the game's terms (docs/PLAN.md §1).
const Row kRace[] = {
    {"Steer left", false, action::Left},        {"Steer right", false, action::Right},
    {"Accelerate", false, action::Accelerate},  {"Drift / Brake", false, action::Drift},
    {"Fire", true, vbutton::A},                 {"Team weapon", true, vbutton::Y},
    {"Rear view", true, vbutton::X},            {"Pause", true, vbutton::Start},
    {"Roll left", false, action::RollLeft},     {"Roll right", false, action::RollRight},
    {"Flip forward", false, action::FlipForward}, {"Flip back", false, action::FlipBack},
};
// The menus' buttons (MenuButton order): what the game's prompts show, by Xbox position, and
// what it's for where that isn't obvious.
const Btn kMenuGlyphs[kMenuButtons] = {Btn::South, Btn::East, Btn::West, Btn::North,
                                       Btn::LB,    Btn::RB,   Btn::View, Btn::Menu};
const char* const kMenuLabels[kMenuButtons] = {"Select", "Back", nullptr, nullptr, nullptr, nullptr, nullptr, "Start"};

constexpr float kHeadH = 38, kRowH = 52;
const char* const kLeftArrow = "\xE2\x86\x90";
const char* const kRightArrow = "\xE2\x86\x92";
const char* const kUpArrow = "\xE2\x86\x91";
const char* const kDownArrow = "\xE2\x86\x93";

// The glyph for a control, and the arrow after it for a stick direction.
Btn glyphFor(const Source& s, const char*& arrow) {
    arrow = nullptr;
    switch (s.ctl) {
    case Ctl::A: return Btn::South;
    case Ctl::B: return Btn::East;
    case Ctl::X: return Btn::West;
    case Ctl::Y: return Btn::North;
    case Ctl::Back: return Btn::View;
    case Ctl::Guide:
    case Ctl::Start: return Btn::Menu;
    case Ctl::LeftStick: return Btn::LS;
    case Ctl::RightStick: return Btn::RS;
    case Ctl::LeftShoulder: return Btn::LB;
    case Ctl::RightShoulder: return Btn::RB;
    case Ctl::DpUp: return Btn::DpadU;
    case Ctl::DpDown: return Btn::DpadD;
    case Ctl::DpLeft: return Btn::DpadL;
    case Ctl::DpRight: return Btn::DpadR;
    case Ctl::LeftX: arrow = s.half < 0 ? kLeftArrow : kRightArrow; return Btn::LS;
    case Ctl::LeftY: arrow = s.half < 0 ? kUpArrow : kDownArrow; return Btn::LS;
    case Ctl::RightX: arrow = s.half < 0 ? kLeftArrow : kRightArrow; return Btn::RS;
    case Ctl::RightY: arrow = s.half < 0 ? kUpArrow : kDownArrow; return Btn::RS;
    case Ctl::LeftTrigger: return Btn::LT;
    case Ctl::RightTrigger: return Btn::RT;
    case Ctl::Count: break;
    }
    return Btn::South;
}

// A key's name on this keyboard's layout (the codes are positions: on AZERTY, Q's place
// reads A). `usage` is a USB HID keyboard usage, which SDL's scancodes share.
std::string keyName(int usage) {
    const auto sc = static_cast<SDL_Scancode>(usage);
    switch (sc) {
    case SDL_SCANCODE_LEFT: return kLeftArrow;
    case SDL_SCANCODE_RIGHT: return kRightArrow;
    case SDL_SCANCODE_UP: return kUpArrow;
    case SDL_SCANCODE_DOWN: return kDownArrow;
    default: break;
    }
    std::string name = SDL_GetKeyName(SDL_GetKeyFromScancode(sc, SDL_KMOD_NONE, false));
    if (name.empty())
        name = SDL_GetScancodeName(sc);
    for (char& ch : name)
        if (ch >= 'a' && ch <= 'z')
            ch = static_cast<char>(ch - 'a' + 'A');
    return name;
}

// The keyboard player's rows: the race rows plus Up and Down, which a stick covers on a pad.
const Row kKeys[] = {
    {"Steer left", false, action::Left},        {"Steer right", false, action::Right},
    {"Up", false, action::Up},                  {"Down", false, action::Down},
    {"Accelerate", false, action::Accelerate},  {"Drift / Brake", false, action::Drift},
    {"Fire", true, vbutton::A},                 {"Team weapon", true, vbutton::Y},
    {"Rear view", true, vbutton::X},            {"Pause", true, vbutton::Start},
    {"Roll left", false, action::RollLeft},     {"Roll right", false, action::RollRight},
    {"Flip forward", false, action::FlipForward}, {"Flip back", false, action::FlipBack},
};

// The keyboard player's keys (docs/PLAN.md §6): Enter or a click waits for the next key,
// Delete clears the row. Shows kKeys from `first` to before `last`. Returns the height.
float keyTable(Ctx& c, std::size_t first, std::size_t last, float x, float y, float w) {
    const Painter& p = c.p;
    AppState& st = c.st;
    Profile& prof = *st.profile;
    CustomKeys custom = readCustomKeys(prof.ini);
    const VirtualPad kb = keyboardPad(custom);
    const float h = kHeadH + static_cast<float>(last - first) * kRowH;
    const Rect box{x, y, w, h};
    p.fill(box, col::White, 14);
    p.pushClip(box);
    p.fill({x, y, w, kHeadH}, col::Row);
    p.text(Font::SemiBold, 15, x + 18, y, col::Subtle, "ACTION", 0.1f, kHeadH);
    const float cx = x + std::round(w * 0.52f);
    p.text(Font::SemiBold, 15, cx, y, col::Subtle, "KEY", 0.1f, kHeadH);
    float ry = y + kHeadH;
    bool changed = false;
    for (std::size_t r = first; r < last; ++r) {
        const Row& row = kKeys[r];
        const Rect rr{x, ry, w, kRowH};
        p.fill({x, ry - 1, w, 1}, col::RowEdge);
        const ItemState s = c.ui.item(makeId("keys", static_cast<int>(r)), rr);
        const bool listening = st.listenChannel == row.channel && st.listenDigital == row.digital;
        if (listening)
            p.fill(rr, col::Listening);
        else if (s.hovered || s.focused)
            p.fill(rr, col::HoverFill);
        p.text(Font::Medium, 17, x + 18, ry, col::Navy, row.label, 0, kRowH);
        const auto k = static_cast<std::size_t>(row.channel);
        const auto& b = row.digital ? kb.digital[k] : kb.analogue[k];
        auto& entry = row.digital ? custom.digital[k] : custom.analogue[k];
        if (listening)
            p.text(Font::SemiBold, 16, cx, ry, col::ListeningText, "Press a key", 0, kRowH);
        else if (b)
            drawKey(p, keyName(b->inputChannel), cx, rr.cy() - 18, 36);
        else
            p.text(Font::Medium, 17, cx, ry, col::Chevron, "\xE2\x80\x94", 0, kRowH);
        if (entry)  // changed from the default key
            p.circle({rr.r() - 22, rr.cy()}, 4, col::Focus);
        if (st.listenChannel < 0) {
            if (s.activated) {
                st.listenChannel = row.channel;
                st.listenDigital = row.digital;
            } else if (s.focused && (c.ui.input().del || c.ui.input().west)) {
                entry = defaultKey(row.digital, row.channel) ? std::optional<int>(0) : std::nullopt;
                changed = true;
            }
        }
        ry += kRowH;
    }
    p.popClip();
    p.border(box, col::RowEdge, 14, 1);
    for (std::size_t r = first; r < last; ++r)
        if (c.ui.focus() == makeId("keys", static_cast<int>(r)) && c.ui.ringVisible())
            p.ring({x, y + kHeadH + static_cast<float>(r - first) * kRowH, w, kRowH}, 4, 2);
    if (changed) {
        writeCustomKeys(prof.ini, custom);
        prof.prefsDirty = true;
    }
    return h;
}

// The game's own controls in Steam: what's worth showing of steam::actions(), each with the others that do the same.
struct SteamRow {
    const char* label;
    std::span<const char* const> actions;
};
constexpr const char *kSteer[] = {"steer"}, *kAccelerate[] = {"accelerate", "accelerate_full"}, *kDrift[] = {"drift", "drift_full"},
                     *kFire[] = {"fire"}, *kTeam[] = {"team_weapon"}, *kRear[] = {"rear_view"},
                     *kStunts[] = {"stunt", "roll_left", "roll_right", "flip_forward", "flip_back"}, *kPause[] = {"pause"},
                     *kTalk[] = {"talk"}, *kCentre[] = {"centre_gyro"};
constexpr const char *kMove[] = {"menu_move"}, *kSelect[] = {"menu_select"}, *kBack[] = {"menu_back"}, *kX[] = {"menu_x"},
                     *kY[] = {"menu_y"}, *kPrevious[] = {"menu_lb"}, *kNext[] = {"menu_rb"}, *kView[] = {"menu_view"}, *kStart[] = {"menu_start"};
const SteamRow kSteamRace[] = {
    {"Steer and fly", kSteer}, {"Accelerate", kAccelerate}, {"Drift / Brake", kDrift}, {"Stunts", kStunts}, {"Fire", kFire},
    {"Team weapon", kTeam}, {"Rear view", kRear}, {"Pause", kPause}, {"Push to talk", kTalk}, {"Centre the gyro", kCentre},
};
const SteamRow kSteamMenus[] = {
    {"Move", kMove}, {"Select", kSelect}, {"Back", kBack}, {"Option X", kX}, {"Option Y", kY},
    {"Previous", kPrevious}, {"Next", kNext}, {"View", kView}, {"Start", kStart},
};

// What Steam has on them, with its own pictures. Changed in Steam only. Returns the height.
float steamTable(Ctx& c, PadFamily family, std::span<const SteamRow> rows, float x, float y, float w) {
    const Painter& p = c.p;
    const auto& bound = c.st.steamBindings;
    const float h = kHeadH + static_cast<float>(rows.size()) * kRowH;
    const Rect box{x, y, w, h};
    p.fill(box, col::White, 14);
    p.pushClip(box);
    p.fill({x, y, w, kHeadH}, col::Row);
    p.text(Font::SemiBold, 15, x + 18, y, col::Subtle, "ACTION", 0.1f, kHeadH);
    const float cx = x + std::round(w * 0.42f);
    p.text(Font::SemiBold, 15, cx, y, col::Subtle, "CONTROL", 0.1f, kHeadH);
    float ry = y + kHeadH;
    for (const SteamRow& row : rows) {
        p.fill({x, ry - 1, w, 1}, col::RowEdge);
        p.text(Font::Medium, 17, x + 18, ry, col::Navy, row.label, 0, kRowH);
        float gx = cx;
        for (const char* name : row.actions)
            for (std::size_t i = 0; i < bound.size() && i < steam::actions().size(); ++i)
                if (std::string_view(steam::actions()[i].name) == name && !bound[i].picture.empty() && gx < x + w - 60) {
                    const steam::OwnMark mark = steam::ownMark(bound[i].picture);
                    gx += 8 + (mark == steam::OwnMark::None ? drawSteamGlyph(p, bound[i].picture, gx, ry + kRowH / 2 - 21, 42)
                                                            : drawGlyph(p, mark == steam::OwnMark::Start ? Btn::Menu : Btn::View, family, gx, ry + kRowH / 2 - 18, 36));
                    const float tw = p.textWidth(Font::Medium, 16, bound[i].name);
                    if (gx + tw < x + w - 18) {
                        p.text(Font::Medium, 16, gx, ry, col::Ink2, bound[i].name, 0, kRowH);
                        gx += tw + 20;
                    }
                }
        if (gx == cx)
            p.text(Font::Medium, 17, cx, ry, col::Chevron, "\xE2\x80\x94", 0, kRowH);
        ry += kRowH;
    }
    p.popClip();
    p.border(box, col::RowEdge, 14, 1);
    return h;
}

struct Table {
    const char* id;
    std::span<const Row> rows;
};

class BindingsPage {
public:
    BindingsPage(Ctx& c, const PadView* pad, CustomBindings custom) : c_(c), pad_(pad), custom_(std::move(custom)) {}

    // Returns the table's height.
    float table(const Table& t, float x, float y, float w) {
        const Painter& p = c_.p;
        const float h = kHeadH + static_cast<float>(t.rows.size()) * kRowH;
        const Rect box{x, y, w, h};
        p.fill(box, col::White, 14);
        p.pushClip(box);
        p.fill({x, y, w, kHeadH}, col::Row);
        p.text(Font::SemiBold, 15, x + 18, y, col::Subtle, "ACTION", 0.1f, kHeadH);
        const float cx = x + std::round(w * 0.52f);
        p.text(Font::SemiBold, 15, cx, y, col::Subtle, "CONTROL", 0.1f, kHeadH);
        float ry = y + kHeadH;
        for (std::size_t r = 0; r < t.rows.size(); ++r) {
            p.fill({x, ry - 1, w, 1}, col::RowEdge);
            row(t, r, {x, ry, w, kRowH}, cx);
            ry += kRowH;
        }
        p.popClip();
        p.border(box, col::RowEdge, 14, 1);
        for (std::size_t r = 0; r < t.rows.size(); ++r)
            if (c_.ui.focus() == makeId(t.id, static_cast<int>(r)) && c_.ui.ringVisible())
                p.ring({x, y + kHeadH + static_cast<float>(r) * kRowH, w, kRowH}, 4, 2);
        return h;
    }

    // The menus: the game's prompt on the left, what to press on this pad on the right.
    // Not rebindable: the game reads menus from the pad itself. Returns the height.
    float menuTable(float x, float y, float w) {
        const Painter& p = c_.p;
        const float h = kHeadH + static_cast<float>(kMenuButtons) * kRowH;
        const Rect box{x, y, w, h};
        p.fill(box, col::White, 14);
        p.pushClip(box);
        p.fill({x, y, w, kHeadH}, col::Row);
        p.text(Font::SemiBold, 15, x + 18, y, col::Subtle, "GAME SHOWS", 0.1f, kHeadH);
        const float cx = x + std::round(w * 0.52f);
        p.text(Font::SemiBold, 15, cx, y, col::Subtle, "PRESS", 0.1f, kHeadH);
        // The fix draws Player 1's own buttons for every player, unless it or its icons are off.
        const PadFamily shown = c_.st.profile->patch.buttonIcons ? c_.st.pads.front().family : PadFamily::Xbox;
        float ry = y + kHeadH;
        for (int i = 0; i < kMenuButtons; ++i) {
            const Rect rr{x, ry, w, kRowH};
            p.fill({x, ry - 1, w, 1}, col::RowEdge);
            const float gw = drawGlyph(p, kMenuGlyphs[i], shown, rr.x + 18, rr.cy() - 18, 36);
            if (const char* label = kMenuLabels[i])
                p.text(Font::Medium, 17, rr.x + 18 + gw + 12, rr.y, col::Navy, label, 0, kRowH);
            const auto& src = pad_->bind.menuSrc[static_cast<std::size_t>(i)];
            if (pad_->device >= 0 && src) {
                const char* arrow = nullptr;
                drawGlyph(p, glyphFor(Source{*src}, arrow), pad_->family, cx, rr.cy() - 18, 36);
            } else {
                p.text(Font::Medium, 17, cx, rr.y, col::Chevron, "\xE2\x80\x94", 0, kRowH);
            }
            ry += kRowH;
        }
        p.popClip();
        p.border(box, col::RowEdge, 14, 1);
        return h;
    }

private:
    void row(const Table& t, std::size_t r, Rect rr, float cx) {
        const Painter& p = c_.p;
        AppState& st = c_.st;
        const Row& row = t.rows[r];
        const Id id = makeId(t.id, static_cast<int>(r));
        const bool canBind = pad_ && pad_->rebindable();
        const ItemState s = c_.ui.item(id, rr);
        const bool listening = st.listenChannel == row.channel && st.listenDigital == row.digital;
        if (listening)
            p.fill(rr, col::Listening);
        else if (canBind && (s.hovered || s.focused))
            p.fill(rr, col::HoverFill);
        p.text(Font::Medium, 17, rr.x + 18, rr.y, col::Navy, row.label, 0, kRowH);

        const auto k = static_cast<std::size_t>(row.channel);
        const auto& customEntry = row.digital ? custom_.digital[k] : custom_.analogue[k];
        std::optional<Source> src;
        bool bound = false;
        if (pad_) {
            src = row.digital ? pad_->bind.digitalSrc[k] : pad_->bind.analogueSrc[k];
            bound = row.digital ? pad_->bind.pad.digital[k].has_value() : pad_->bind.pad.analogue[k].has_value();
        }
        if (listening) {
            p.text(Font::SemiBold, 16, cx, rr.y, col::ListeningText, "Press a control", 0, kRowH);
        } else if (bound && src) {
            const char* arrow = nullptr;
            const Btn b = glyphFor(*src, arrow);
            const float w = drawGlyph(p, b, pad_->family, cx, rr.cy() - 18, 36);
            if (arrow)
                p.text(Font::Medium, 17, cx + w + 8, rr.y, col::Navy, arrow, 0, kRowH);
        } else if (customEntry && *customEntry) {
            p.text(Font::Medium, 16, cx, rr.y, col::WarnText, "Not available", 0, kRowH);  // the game can't read it
        } else {
            p.text(Font::Medium, 17, cx, rr.y, col::Chevron, "\xE2\x80\x94", 0, kRowH);
        }
        // Changed from the automatic binding.
        if (customEntry)
            p.circle({rr.r() - 22, rr.cy()}, 4, col::Focus);

        if (!canBind || st.listenChannel >= 0)
            return;
        if (s.activated) {
            st.listenChannel = row.channel;
            st.listenDigital = row.digital;
        } else if (s.focused && c_.ui.input().west) {
            auto& entry = row.digital ? custom_.digital[k] : custom_.analogue[k];
            entry = std::optional<Source>{};
            save();
        }
    }

public:
    void save() {
        Profile& prof = *c_.st.profile;
        writeCustom(prof.ini, pad_->model, custom_);
        prof.prefsDirty = true;
        c_.st.requestRebind = true;
    }
    void reset() {
        custom_ = {};
        save();
    }
    bool customised() const { return !custom_.empty(); }
    static float raceHeight() { return kHeadH + static_cast<float>(std::size(kRace)) * kRowH; }

private:
    Ctx& c_;
    const PadView* pad_;
    CustomBindings custom_;
};

} // namespace

void drawBindings(Ctx& c) {
    AppState& st = c.st;
    const Painter& p = c.p;
    const Viewport& v = c.v;
    const int player = st.bindingsPlayer;
    const PadView* pad = player < static_cast<int>(st.pads.size()) ? &st.pads[static_cast<std::size_t>(player)] : nullptr;
    char title[32];
    std::snprintf(title, sizeof title, "PLAYER %d BINDINGS", player + 1);
    const bool listening = st.listenChannel >= 0;
    if ((pageHeader(c, title, false) || c.ui.input().back) && !listening)
        st.page = Page::Controls;

    // Player 1 has the keyboard as well as a controller.
    const bool both = pad && player == 0 && st.profile->prefs.keyboardFallback;
    const bool keys = !pad || (both && st.bindingsKeys);
    const auto otherButton = [&](float x, float y) {
        const char* label = keys ? "Controller" : "Keyboard";
        const Rect r{x, y, buttonWidth(c, label, 16, false, 24, 24), 52};
        if (button(c, makeId("bindother"), r, label, ButtonStyle::Outline, 16) && !listening)
            st.bindingsKeys = !st.bindingsKeys;
        return r.r() + 12;
    };

    // The device chip, right of the title.
    {
        std::string name = "Keyboard";
        if (!keys)
            name = pad->sub.empty() ? pad->name : pad->name + " \xC2\xB7 " + pad->sub;
        const float w = chipWidth(c, name, !keys && pad->limited);
        chip(c, {v.right - w, metric::TopPad + 36 - 20, w, 40}, player, name, !keys && pad->limited, false);
    }

    const float top = metric::TopPad + 72 + 36;
    if (keys) {
        const float colW = std::round((v.contentW - 48) / 2);
        float y = top;
        p.text(Font::Medium, 17, v.left, y - 6, col::Muted, "Select an action, then press its key. Delete clears it.", 0, 24);
        y += 26;
        sectionHead(c, v.left, y, "RACE");
        // Driving on the left, the rest on the right: one table would run under the hints.
        constexpr std::size_t kDriving = 6;
        const float tl = keyTable(c, 0, kDriving, v.left, y + 24 + 12, colW);
        const float th = std::max(tl, keyTable(c, kDriving, std::size(kKeys), v.left + colW + 48, y + 24 + 12, colW));
        c.ui.setDefaultFocus(makeId("keys", 0));
        const float by = y + 24 + 12 + th + 28;
        const char* reset = "Reset to default";
        const Rect r1{v.left, by, buttonWidth(c, reset, 16, false, 24, 24), 52};
        if (button(c, makeId("bindreset"), r1, reset, ButtonStyle::Outline, 16) && !listening) {
            writeCustomKeys(st.profile->ini, {});
            st.profile->prefsDirty = true;
        }
        const Rect r2{both ? otherButton(r1.r() + 12, by) : r1.r() + 12, by, buttonWidth(c, "Done", 16, false, 24, 24), 52};
        if (button(c, makeId("binddone"), r2, "Done", ButtonStyle::Primary, 16) && !listening)
            st.page = Page::Controls;
        static const Hint kHints[] = {{Btn::South, "Rebind"}, {Btn::East, "Back"}, {Btn::Menu, "Launch"}};
        hintBar(c, kHints);
        return;
    }

    // Steam's page for this pad, and what to do if it doesn't open.
    const bool steamPad = st.steamOn && pad->steamSlot >= 0 && st.profile->patch.enabled && st.profile->patch.steamInput;
    static const Btn kNorth = Btn::North;
    const auto steamButton = [&](float x, float y, bool north) {
        const char* label = "Change in Steam";
        const Rect r{x, y, buttonWidth(c, label, 16, north, north ? 20.0f : 24.0f, north ? 20.0f : 24.0f), 52};
        if ((button(c, makeId("bindsteam"), r, label, ButtonStyle::Outline, 16, north ? &kNorth : nullptr) || (north && c.ui.input().north)) && !listening)
            st.requestSteamBindings = pad->steamSlot;
        return r.r() + 12;
    };
    const char* const kFailed = "Steam's page didn't open. In Steam, it's the controller icon on the game's page.";

    if (pad->actions) {  // on the game's own controls in Steam
        const float colW = std::round((v.contentW - 48) / 2), x2 = v.left + colW + 48;
        const char* line = st.steamPageFailed ? kFailed
                           : st.steamBindings.empty() ? "Asking Steam\xE2\x80\xA6" : "Steam keeps these, for each controller.";
        p.text(Font::Medium, 17, v.left, top - 6, st.steamPageFailed ? col::WarnText : col::Muted, line, 0, 24);
        const float y = top + 26;
        sectionHead(c, v.left, y, "RACE");
        const float th = steamTable(c, pad->family, kSteamRace, v.left, y + 24 + 12, colW);
        sectionHead(c, x2, y, "MENUS");
        steamTable(c, pad->family, kSteamMenus, x2, y + 24 + 12, colW);
        const float by = y + 24 + 12 + th + 28;
        float bx = steamButton(v.left, by, true);
        c.ui.setDefaultFocus(makeId("bindsteam"));
        if (both)
            bx = otherButton(bx, by);
        const Rect done{bx, by, buttonWidth(c, "Done", 16, false, 24, 24), 52};
        if (button(c, makeId("binddone"), done, "Done", ButtonStyle::Primary, 16))
            st.page = Page::Controls;
        static const Hint kHints[] = {{Btn::Dpad, "Navigate"}, {Btn::North, "Change in Steam"}, {Btn::East, "Back"}, {Btn::Menu, "Launch"}};
        hintBar(c, kHints);
        return;
    }

    BindingsPage page(c, pad, pad->model.empty() ? CustomBindings{} : readCustom(st.profile->ini, pad->model));
    float y = top;
    // Why rows can't be changed, when they can't.
    const char* why = nullptr;
    if (pad->device < 0)
        why = st.padsReady ? "The game doesn't see this controller." : "Checking controllers\xE2\x80\xA6";
    else if (!pad->bind.layoutKnown)
        why = "Unknown layout: these are an Xbox pad's controls.";
    else if (!pad->sdlId)
        why = "This controller can't be rebound here.";
    else if (steamPad)
        why = st.steamPageFailed ? kFailed
                                 : "It has another layout in Steam, so it works as a gamepad. For the game's own controls, choose Transformed Patch's.";
    if (why) {
        p.text(Font::Medium, 17, v.left, y - 6, why == kFailed ? col::WarnText : col::Muted, why, 0, 24);
        y += 26;
    }

    const float colW = std::round((v.contentW - 48) / 2);
    sectionHead(c, v.left, y, "RACE");
    page.table({"race", kRace}, v.left, y + 24 + 12, colW);
    c.ui.setDefaultFocus(makeId("race", 0));

    const float x2 = v.left + colW + 48;
    sectionHead(c, x2, y, "MENUS");
    const float th = std::max(page.raceHeight(), page.menuTable(x2, y + 24 + 12, colW));

    const float by = y + 24 + 12 + th + 28;
    const char* reset = "Reset to automatic";
    const bool canBind = pad->rebindable();
    float bx = v.left;
    if (canBind) {
        const Rect r1{bx, by, buttonWidth(c, reset, 16, true, 20, 20), 52};
        if ((button(c, makeId("bindreset"), r1, reset, ButtonStyle::Outline, 16, &kNorth) || c.ui.input().north) &&
            !listening && page.customised())
            page.reset();
        bx = r1.r() + 12;
    }
    if (steamPad)
        bx = steamButton(bx, by, false);
    if (both)
        bx = otherButton(bx, by);
    const Rect r2{bx, by, buttonWidth(c, "Done", 16, false, 24, 24), 52};
    if (button(c, makeId("binddone"), r2, "Done", ButtonStyle::Primary, 16) && !listening)
        st.page = Page::Controls;

    if (listening) {
        static const Hint kHints[] = {{Btn::South, "Press a control to bind"}};
        hintBar(c, kHints);
    } else if (canBind) {
        static const Hint kHints[] = {{Btn::DpadV, "Navigate"}, {Btn::South, "Rebind"}, {Btn::West, "Clear"},
                                      {Btn::North, "Reset"},    {Btn::East, "Back"},    {Btn::Menu, "Launch"}};
        hintBar(c, kHints);
    } else {
        static const Hint kHints[] = {{Btn::DpadV, "Navigate"}, {Btn::East, "Back"}, {Btn::Menu, "Launch"}};
        hintBar(c, kHints);
    }
}

} // namespace tl::ui
