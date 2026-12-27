#include "core/steam_layout.h"

#include <cmath>
#include <cstdlib>
#include <string_view>

namespace tl::steam {

namespace {

using enum Kind;

constexpr Action kActions[] = {
    {Set::Race, Stick, "steer", "Steer and fly", Part::LeftStick},
    {Set::Race, Stick, "stunt", "Stunts", Part::RightStick},
    {Set::Race, Trigger, "accelerate", "Accelerate", Part::RightTrigger},
    {Set::Race, Trigger, "drift", "Drift / Brake", Part::LeftTrigger},
    {Set::Race, Button, "accelerate_full", "Accelerate (button)", Part::RightTrigger},
    {Set::Race, Button, "drift_full", "Drift / Brake (button)", Part::LeftTrigger},
    {Set::Race, Button, "fire", "Fire", Part::Button, xbutton::A},
    {Set::Race, Button, "team_weapon", "Team weapon", Part::Button, xbutton::Y},
    {Set::Race, Button, "rear_view", "Rear view", Part::Button, xbutton::X},
    {Set::Race, Button, "race_b", "Special (B)", Part::Button, xbutton::B},
    {Set::Race, Button, "race_lb", "Left shoulder", Part::Button, xbutton::LB},
    {Set::Race, Button, "race_rb", "Right shoulder", Part::Button, xbutton::RB},
    {Set::Race, Button, "steer_left", "Steer left", Part::Button, xbutton::Left},
    {Set::Race, Button, "steer_right", "Steer right", Part::Button, xbutton::Right},
    {Set::Race, Button, "steer_up", "Up", Part::Button, xbutton::Up},
    {Set::Race, Button, "steer_down", "Down", Part::Button, xbutton::Down},
    {Set::Race, Button, "roll_left", "Roll left", Part::RightLeft},
    {Set::Race, Button, "roll_right", "Roll right", Part::RightRight},
    {Set::Race, Button, "flip_forward", "Flip forward", Part::RightUp},
    {Set::Race, Button, "flip_back", "Flip back", Part::RightDown},
    {Set::Race, Button, "talk", "Push to talk", Part::Button, xbutton::R3},
    {Set::Race, Button, "race_l3", "Left stick click", Part::Button, xbutton::L3},
    {Set::Race, Button, "pause", "Pause", Part::Button, xbutton::Start},
    {Set::Race, Button, "race_view", "View", Part::Button, xbutton::Back},
    {Set::Race, Button, "centre_gyro", "Centre the gyro", Part::CentreGyro},

    {Set::Menu, Stick, "menu_move", "Move", Part::LeftStick},
    {Set::Menu, Stick, "menu_look", "Look", Part::RightStick},
    {Set::Menu, Button, "menu_up", "Up", Part::Button, xbutton::Up},
    {Set::Menu, Button, "menu_down", "Down", Part::Button, xbutton::Down},
    {Set::Menu, Button, "menu_left", "Left", Part::Button, xbutton::Left},
    {Set::Menu, Button, "menu_right", "Right", Part::Button, xbutton::Right},
    {Set::Menu, Button, "menu_select", "Select", Part::Button, xbutton::A},
    {Set::Menu, Button, "menu_back", "Back", Part::Button, xbutton::B},
    {Set::Menu, Button, "menu_x", "Option X", Part::Button, xbutton::X},
    {Set::Menu, Button, "menu_y", "Option Y", Part::Button, xbutton::Y},
    {Set::Menu, Button, "menu_lb", "Previous", Part::Button, xbutton::LB},
    {Set::Menu, Button, "menu_rb", "Next", Part::Button, xbutton::RB},
    {Set::Menu, Button, "menu_lt", "Left trigger", Part::LeftTrigger},
    {Set::Menu, Button, "menu_rt", "Right trigger", Part::RightTrigger},
    {Set::Menu, Button, "menu_l3", "Left stick click", Part::Button, xbutton::L3},
    {Set::Menu, Button, "menu_r3", "Right stick click", Part::Button, xbutton::R3},
    {Set::Menu, Button, "menu_start", "Start", Part::Button, xbutton::Start},
    {Set::Menu, Button, "menu_view", "View", Part::Button, xbutton::Back},
};
constexpr const char* kSetLabels[] = {"Without the patch", "Racing", "Menus"};

// ---- Valve's text format: quoted keys, each with a quoted value or a block.

class Vdf {
public:
    void open(std::string_view key) { line(key); text_ += '\n'; indent(); text_ += "{\n"; ++depth_; }
    void close() { --depth_; indent(); text_ += "}\n"; }
    void value(std::string_view key, std::string_view v) { line(key); text_ += "\t\t\""; text_ += v; text_ += "\"\n"; }
    std::string take() { return static_cast<std::string&&>(text_); }

private:
    void indent() { text_.append(static_cast<std::size_t>(depth_), '\t'); }
    void line(std::string_view key) { indent(); text_ += '"'; text_ += key; text_ += '"'; }
    std::string text_;
    int depth_ = 0;
};

std::string token(std::string_view name) { return "#" + std::string(name); }

void writeActions(Vdf& f) {
    f.open("actions");
    for (int s = 0; s < static_cast<int>(Set::Count); ++s) {
        const Set set = static_cast<Set>(s);
        f.open(setName(set));
        f.value("title", token("Set_" + std::string(setName(set))));
        f.value("legacy_set", set == Set::Gamepad ? "1" : "0");
        static constexpr const char* const kGroups[] = {"StickPadGyro", "AnalogTrigger", "Button"};
        for (int k = 0; k < 3; ++k) {
            bool any = false;
            for (const Action& a : kActions) {
                if (a.set != set || static_cast<int>(a.kind) != k)
                    continue;
                if (!any)
                    f.open(kGroups[k]);
                any = true;
                if (a.kind == Stick) {
                    f.open(a.name);
                    f.value("title", token(a.name));
                    f.value("input_mode", "joystick_move");
                    f.close();
                } else {
                    f.value(a.name, token(a.name));
                }
            }
            if (any)
                f.close();
        }
        f.close();
    }
    f.close();
}

void writeWords(Vdf& f) {
    f.open("localization");
    f.open("english");
    f.value("title", "Transformed Patch");
    f.value("description", "The game's own controls, with separate ones for the menus.");
    for (int s = 0; s < static_cast<int>(Set::Count); ++s)
        f.value("Set_" + std::string(setName(static_cast<Set>(s))), kSetLabels[s]);
    for (const Action& a : kActions)
        f.value(a.name, a.label);
    f.close();
    f.close();
}

// ---- Layouts

// The controls most pads have, by where they are, and what each does in the three sets: an Xbox pad's button as Steam names
// it, then an action of ours.
struct Input {
    const char* source; // Steam's name for this part of the controller
    const char* mode;   // and for what it is
    const char* input;
    const char *gamepad, *race, *menu;
};
constexpr Input kInputs[] = {
    {"switch", "switches", "button_escape", "START", "pause", "menu_start"},
    {"switch", "switches", "button_menu", "SELECT", "race_view", "menu_view"},
    {"switch", "switches", "left_bumper", "SHOULDER_LEFT", "race_lb", "menu_lb"},
    {"switch", "switches", "right_bumper", "SHOULDER_RIGHT", "race_rb", "menu_rb"},
    {"button_diamond", "four_buttons", "button_a", "A", "fire", "menu_select"},
    {"button_diamond", "four_buttons", "button_b", "B", "race_b", "menu_back"},
    {"button_diamond", "four_buttons", "button_x", "X", "rear_view", "menu_x"},
    {"button_diamond", "four_buttons", "button_y", "Y", "team_weapon", "menu_y"},
    {"dpad", "dpad", "dpad_north", "DPAD_UP", "steer_up", "menu_up"},
    {"dpad", "dpad", "dpad_south", "DPAD_DOWN", "steer_down", "menu_down"},
    {"dpad", "dpad", "dpad_west", "DPAD_LEFT", "steer_left", "menu_left"},
    {"dpad", "dpad", "dpad_east", "DPAD_RIGHT", "steer_right", "menu_right"},
    {"joystick", "joystick_move", "click", "JOYSTICK_LEFT", "race_l3", "menu_l3"},
    {"right_joystick", "joystick_move", "click", "JOYSTICK_RIGHT", "talk", "menu_r3"},
    {"left_trigger", "trigger", "click", "TRIGGER_LEFT", nullptr, "menu_lt"},
    {"right_trigger", "trigger", "click", "TRIGGER_RIGHT", nullptr, "menu_rt"},
};
// Sticks and triggers as a whole.
struct Whole {
    const char *source, *race, *menu;
};
constexpr Whole kWholes[] = {
    {"joystick", "steer", "menu_move"},
    {"right_joystick", "stunt", "menu_look"},
    {"left_trigger", "drift", nullptr},
    {"right_trigger", "accelerate", nullptr},
};
constexpr const char* kSources[] = {"switch", "button_diamond", "dpad", "joystick", "right_joystick", "left_trigger", "right_trigger"};

struct Type {
    const char* name;
    // The first Steam Controller has pads where others have a D-pad and a right stick.
    bool trackpads = false;
};
constexpr Type kTypes[] = {
    {"controller_xbox360"},  {"controller_xboxone"},     {"controller_xboxelite"},  {"controller_ps3"},
    {"controller_ps4"},      {"controller_ps5"},         {"controller_ps5_edge"},   {"controller_switch_pro"},
    {"controller_switch2_pro"}, {"controller_switch_joycon_pair"}, {"controller_generic"}, {"controller_neptune"},
    {"controller_steamcontroller_gordon", true},
};

const char* sourceOn(const Type& t, std::string_view source) {
    if (t.trackpads && source == "dpad")
        return "left_trackpad";
    if (t.trackpads && source == "right_joystick")
        return "right_trackpad";
    return source.data(); // one of the literals above
}

std::string layout(const Type& type) {
    Vdf f;
    f.open("controller_mappings");
    f.value("version", "3");
    f.value("title", "#title");
    f.value("description", "#description");
    f.value("controller_type", type.name);
    f.value("major_revision", std::to_string(kRevision));
    f.value("minor_revision", "0");
    writeActions(f);
    writeWords(f);
    int id = 0;
    constexpr int kSets = static_cast<int>(Set::Count);
    for (int s = 0; s < kSets; ++s)
        for (const std::string_view source : kSources) {
            const Set set = static_cast<Set>(s);
            f.open("group");
            f.value("id", std::to_string(id++));
            for (const Input& i : kInputs)
                if (i.source == source) {
                    f.value("mode", i.mode);
                    break;
                }
            f.open("inputs");
            for (const Input& i : kInputs) {
                const char* to = set == Set::Gamepad ? i.gamepad : set == Set::Race ? i.race : i.menu;
                if (i.source != source || !to)
                    continue;
                f.open(i.input);
                f.open("activators");
                f.open("Full_Press");
                f.open("bindings");
                f.value("binding", set == Set::Gamepad ? "xinput_button " + std::string(to)
                                                       : "game_action " + std::string(setName(set)) + " " + to);
                f.close();
                f.close();
                f.close();
                f.close();
            }
            f.close();
            if (set == Set::Gamepad && (source == "left_trigger" || source == "right_trigger")) {
                f.open("settings");
                f.value("output_trigger", source == "left_trigger" ? "1" : "2");
                f.close();
            }
            for (const Whole& w : kWholes) {
                const char* to = set == Set::Race ? w.race : set == Set::Menu ? w.menu : nullptr;
                if (w.source != source || !to)
                    continue;
                f.open("gameactions");
                f.value(setName(set), to);
                f.close();
            }
            f.close();
        }
    id = 0;
    for (int s = 0; s < kSets; ++s) {
        f.open("preset");
        f.value("id", std::to_string(s));
        f.value("name", setName(static_cast<Set>(s)));
        f.open("group_source_bindings");
        for (const std::string_view source : kSources)
            f.value(std::to_string(id++), std::string(sourceOn(type, source)) + " active");
        f.close();
        f.close();
    }
    f.open("settings");
    f.close();
    f.close();
    return f.take();
}

std::string manifest() {
    Vdf f;
    f.open("Action Manifest");
    f.value("major_revision", std::to_string(kRevision));
    f.value("minor_revision", "0");
    // A layout the player chose for the plain gamepad stays theirs.
    f.value("major_revision_affects_xinput", "0");
    f.value("major_revision_affects_mousekb", "0");
    f.open("configurations");
    for (const Type& t : kTypes) {
        f.open(t.name);
        f.open("0");
        f.value("path", std::string(t.name) + ".vdf");
        f.close();
        f.close();
    }
    f.close();
    writeActions(f);
    writeWords(f);
    f.close();
    return f.take();
}

std::int16_t axis(float v) { return static_cast<std::int16_t>(std::lround((v < -1 ? -1 : v > 1 ? 1 : v) * 32767)); }
void stronger(std::int16_t& at, std::int16_t v) {
    if (std::abs(v) > std::abs(at))
        at = v;
}

} // namespace

const char* setName(Set s) {
    static constexpr const char* const kNames[] = {"Gamepad", "Race", "Menu"};
    return kNames[static_cast<int>(s)];
}

std::span<const Action> actions() { return kActions; }

bool Gap::bridge(bool ours, std::uint32_t ms) {
    if (ours || !was_) {
        was_ = ours;
        missing_ = false;
        return false;
    }
    if (!missing_)
        since_ = ms;
    missing_ = true;
    return was_ = ms - since_ < kLongest;
}

void put(Pad& pad, const Action& a, const Value& v) {
    auto trigger = [&](std::uint8_t& at) {
        const float x = a.kind == Button ? (v.down ? 1.f : 0.f) : v.x < 0 ? 0 : v.x > 1 ? 1 : v.x;
        const auto n = static_cast<std::uint8_t>(std::lround(x * 255));
        if (n > at)
            at = n;
    };
    switch (a.part) {
    case Part::Button: if (v.down) pad.buttons |= a.button; break;
    case Part::LeftTrigger: trigger(pad.lt); break;
    case Part::RightTrigger: trigger(pad.rt); break;
    case Part::LeftStick: stronger(pad.lx, axis(v.x)); stronger(pad.ly, axis(v.y)); break;
    case Part::RightStick: stronger(pad.rx, axis(v.x)); stronger(pad.ry, axis(v.y)); break;
    case Part::RightLeft: if (v.down) pad.rx = -32767; break;
    case Part::RightRight: if (v.down) pad.rx = 32767; break;
    case Part::RightUp: if (v.down) pad.ry = 32767; break;
    case Part::RightDown: if (v.down) pad.ry = -32767; break;
    case Part::CentreGyro: break;
    }
}

std::vector<File> files() {
    std::vector<File> out{{kManifest, manifest()}};
    for (const Type& t : kTypes)
        out.push_back({std::string(t.name) + ".vdf", layout(t)});
    return out;
}

OwnMark ownMark(std::string_view picture) {
    const auto has = [&](std::string_view part) { return picture.find(part) != std::string_view::npos; };
    if (has("_button_options_") || has("_button_start_"))
        return OwnMark::Start;
    if (has("_button_share_") || has("_button_create_") || has("_button_select_"))
        return OwnMark::Select;
    return OwnMark::None;
}

} // namespace tl::steam
