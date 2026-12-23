#include "core/binder.h"

#include <algorithm>
#include <cstdio>

namespace tl {

namespace {

const Source kDigitalTargets[vbutton::Count] = {
    {Ctl::DpUp},      {Ctl::DpDown},       {Ctl::DpLeft},        {Ctl::DpRight},      {Ctl::Start},     {Ctl::Back},
    {Ctl::LeftShoulder}, {Ctl::LeftTrigger}, {Ctl::RightShoulder}, {Ctl::RightTrigger}, {Ctl::LeftStick}, {Ctl::RightStick},
    {Ctl::A},         {Ctl::X},            {Ctl::Y},             {Ctl::B},
};
const Source kAnalogueTargets[action::Count] = {
    {Ctl::LeftX, -1},  {Ctl::LeftX, 1},  {Ctl::LeftY, -1},  {Ctl::LeftY, 1},  {Ctl::RightX, -1},
    {Ctl::RightX, 1},  {Ctl::RightY, -1}, {Ctl::RightY, 1}, {Ctl::LeftTrigger}, {Ctl::RightTrigger},
};

// DirectInput buttons 0-9 through the game's digital table. 10-13 alias the D-pad and
// 14 and up are never read, so those can't be bound.
constexpr int kDiButtonBits[10] = {devbit::A, devbit::B, devbit::X,     devbit::Y,     devbit::LB,
                                   devbit::RB, devbit::Back, devbit::Start, devbit::L3, devbit::R3};

int identityBit(Ctl c) {
    switch (c) {
    case Ctl::A: return devbit::A;
    case Ctl::B: return devbit::B;
    case Ctl::X: return devbit::X;
    case Ctl::Y: return devbit::Y;
    case Ctl::LeftStick: return devbit::L3;
    case Ctl::RightStick: return devbit::R3;
    case Ctl::Start: return devbit::Start;
    case Ctl::Back: return devbit::Back;
    case Ctl::LeftShoulder: return devbit::LB;
    case Ctl::RightShoulder: return devbit::RB;
    case Ctl::DpUp: return devbit::Up;
    case Ctl::DpDown: return devbit::Down;
    case Ctl::DpLeft: return devbit::Left;
    case Ctl::DpRight: return devbit::Right;
    default: return 0;
    }
}

// The game reads its Y axes (1 and 4) up-positive: the DirectInput value negated.
bool upPositive(int devAxis) { return devAxis == devaxis::LY || devAxis == devaxis::RY; }

struct Resolved {
    Binding binding;
    int diAxis = -1;  // the DirectInput axis read, for the shared-trigger check
};

class Resolver {
public:
    Resolver(const PadDevice& d, const GamepadMapping* m) : dev_(d), map_(m) {
        table_ = gameTableFor(d);
        if (table_ == GameTable::XInput)
            map_ = nullptr;
        else if (d.igPath)
            map_ = &xbox360DirectInput();
        if (!map_)
            return;
        // Stand-ins for analogue triggers the table drops: pads that report their
        // triggers as axes often also have a button for each (the DS4's L2 and R2 are b6
        // and b7). Those are the first two buttons the mapping leaves unused.
        if (map_ != &xbox360DirectInput()) {
            bool used[10] = {};
            for (const Element& e : map_->ctl)
                if (e.kind == Element::Button && e.index < 10)
                    used[e.index] = true;
            const int n = std::min(d.buttons, 10);
            for (int i = 0; i < n && standInCount_ < 2; ++i)
                if (!used[i])
                    standIn_[standInCount_++] = i;
        }
    }

    GameTable table() const { return table_; }
    bool identity() const { return map_ == nullptr; }

    // The control that sets device bit `bit` through the game's own table: what the
    // menus see. Identity on the XInput path and for pads with no known layout.
    std::optional<Ctl> menuControl(int bit) const {
        if (identity()) {
            for (int c = 0; c < static_cast<int>(Ctl::Count); ++c)
                if (identityBit(static_cast<Ctl>(c)) == bit)
                    return static_cast<Ctl>(c);
            return std::nullopt;
        }
        const int* end = std::end(kDiButtonBits);
        const int* it = std::find(std::begin(kDiButtonBits), end, bit);
        if (it == end)
            return std::nullopt;
        const int button = static_cast<int>(it - std::begin(kDiButtonBits));
        if (button >= dev_.buttons)
            return std::nullopt;
        for (int c = 0; c < static_cast<int>(Ctl::Count); ++c) {
            const Element& e = (*map_)[static_cast<Ctl>(c)];
            if (e.kind == Element::Button && e.index == button)
                return static_cast<Ctl>(c);
        }
        // Unnamed in the database: the trigger buttons, as for the stand-ins above.
        for (int i = 0; i < standInCount_; ++i)
            if (standIn_[i] == button)
                return i == 0 ? Ctl::LeftTrigger : Ctl::RightTrigger;
        return std::nullopt;
    }

    std::optional<Resolved> resolve(Source s, bool digital) const {
        return identity() ? viaIdentity(s, digital) : viaDirectInput(s, digital);
    }

private:
    Resolved make(int channel, bool digitalInput, bool invert = false, int diAxis = -1) const {
        return {{dev_.instance, channel, digitalInput, invert}, diAxis};
    }

    // XInput path, and pads with no known layout: the game's own one-to-one mapping.
    std::optional<Resolved> viaIdentity(Source s, bool digital) const {
        if (const int bit = identityBit(s.ctl))
            return make(bit, true);
        if (digital)
            return std::nullopt;  // the old launcher leaves digital LT and RT unbound
        switch (s.ctl) {
        case Ctl::LeftX: return make(devaxis::LX, false, s.half < 0);
        case Ctl::LeftY: return make(devaxis::LY, false, s.half > 0);
        case Ctl::RightX: return make(devaxis::RX, false, s.half < 0);
        case Ctl::RightY: return make(devaxis::RY, false, s.half > 0);
        case Ctl::LeftTrigger: return make(devaxis::LT, false);
        case Ctl::RightTrigger: return make(devaxis::RT, false);
        default: return std::nullopt;
        }
    }

    std::optional<Resolved> standIn(Ctl c) const {
        const int which = c == Ctl::LeftTrigger ? 0 : 1;
        if (!isTrigger(c) || standInCount_ < 2)
            return std::nullopt;
        return make(kDiButtonBits[standIn_[which]], true);
    }

    std::optional<Resolved> viaDirectInput(Source s, bool digital) const {
        const Element& e = (*map_)[s.ctl];
        switch (e.kind) {
        case Element::Button:
            if (e.index < 10)
                return make(kDiButtonBits[e.index], true);
            return std::nullopt;
        case Element::Hat:
            if (e.index != 0)
                return std::nullopt;
            switch (e.hatMask) {
            case 1: return make(devbit::Up, true);
            case 2: return make(devbit::Right, true);
            case 4: return make(devbit::Down, true);
            case 8: return make(devbit::Left, true);
            default: return std::nullopt;
            }
        case Element::Axis: {
            if (digital || e.index < 0 || e.index >= static_cast<int>(dev_.axes.size()))
                return standIn(s.ctl);
            const DiAxis a = dev_.axes[static_cast<std::size_t>(e.index)];
            int devAxis = -1;
            if (table_ == GameTable::Xbox) {
                switch (a) {
                case DiAxis::X: devAxis = devaxis::LX; break;
                case DiAxis::Y: devAxis = devaxis::LY; break;
                case DiAxis::Rx: devAxis = devaxis::RX; break;
                case DiAxis::Ry: devAxis = devaxis::RY; break;
                case DiAxis::Z: devAxis = s.ctl == Ctl::RightTrigger ? devaxis::RT : devaxis::LT; break;
                default: break;
                }
            } else {
                switch (a) {
                case DiAxis::X: devAxis = devaxis::LX; break;
                case DiAxis::Y: devAxis = devaxis::LY; break;
                case DiAxis::Rz: devAxis = devaxis::RX; break;
                case DiAxis::Z: devAxis = devaxis::RY; break;
                default: break;  // Rx, Ry and the sliders are dropped
                }
            }
            if (devAxis < 0)
                return standIn(s.ctl);
            // Which way the DirectInput axis moves for this control, then for the game.
            int diSign = e.half != 0 ? e.half : (s.half != 0 ? s.half : 1);
            if (e.inverted)
                diSign = -diSign;
            const int devSign = upPositive(devAxis) ? -diSign : diSign;
            return make(devAxis, false, devSign < 0, static_cast<int>(a));
        }
        case Element::None:
            break;
        }
        return std::nullopt;
    }

    const PadDevice& dev_;
    const GamepadMapping* map_;
    GameTable table_ = GameTable::Generic;
    int standIn_[2] = {};
    int standInCount_ = 0;
};

} // namespace

GameTable gameTableFor(const PadDevice& d) {
    if (d.xinputPath)
        return GameTable::XInput;
    if (d.name == "Controller (XBOX 360 For Windows)" || d.name == "XBOX 360 For Windows (Controller)")
        return GameTable::Xbox;
    return GameTable::Generic;
}

Source digitalTarget(int channel) { return kDigitalTargets[channel]; }
Source analogueTarget(int channel) { return kAnalogueTargets[channel]; }

std::string sourceText(const Source& s) {
    std::string t;
    if (s.half)
        t = s.half < 0 ? "-" : "+";
    t += ctlName(s.ctl);
    return t;
}

std::optional<Source> sourceFromText(std::string_view text) {
    Source s;
    if (!text.empty() && (text[0] == '+' || text[0] == '-')) {
        s.half = text[0] == '+' ? 1 : -1;
        text.remove_prefix(1);
    }
    const std::optional<Ctl> c = ctlFromName(text);
    if (!c || (s.half != 0) != isAxis(*c))
        return std::nullopt;
    s.ctl = *c;
    return s;
}

bool CustomBindings::empty() const {
    return std::none_of(digital.begin(), digital.end(), [](const auto& o) { return o.has_value(); }) &&
           std::none_of(analogue.begin(), analogue.end(), [](const auto& o) { return o.has_value(); });
}

std::string modelKey(const PadDevice& d) {
    if (d.vid || d.pid) {
        char buf[16];
        std::snprintf(buf, sizeof buf, "%04x:%04x", d.vid, d.pid);
        return buf;
    }
    return "name:" + d.name;
}

namespace {
std::string section(std::string_view model) { return "pad " + std::string(model); }
}

CustomBindings readCustom(const Ini& ini, std::string_view model) {
    CustomBindings c;
    const std::string sec = section(model);
    auto read = [&](char kind, int n, auto& arr) {
        for (int i = 0; i < n; ++i) {
            char key[16];
            std::snprintf(key, sizeof key, "%c%d", kind, i);
            if (const auto v = ini.get(sec, key)) {
                if (*v == "none")
                    arr[static_cast<std::size_t>(i)] = std::optional<Source>{};
                else if (const auto s = sourceFromText(*v))
                    arr[static_cast<std::size_t>(i)] = s;
            }
        }
    };
    read('d', vbutton::Count, c.digital);
    read('a', action::Count, c.analogue);
    return c;
}

void writeCustom(Ini& ini, std::string_view model, const CustomBindings& c) {
    const std::string sec = section(model);
    ini.removeSection(sec);
    auto write = [&](char kind, const auto& arr) {
        for (std::size_t i = 0; i < arr.size(); ++i) {
            if (!arr[i])
                continue;
            char key[16];
            std::snprintf(key, sizeof key, "%c%d", kind, static_cast<int>(i));
            ini.set(sec, key, *arr[i] ? sourceText(**arr[i]) : std::string("none"));
        }
    };
    write('d', c.digital);
    write('a', c.analogue);
}

const char* raceControlName(RaceControl c) {
    switch (c) {
    case RaceControl::Steer: return "Steering";
    case RaceControl::Accelerate: return "Accelerate";
    case RaceControl::Drift: return "Drift";
    case RaceControl::Fire: return "Fire";
    case RaceControl::Stunts: return "Stunts";
    case RaceControl::RearView: return "Rear view";
    case RaceControl::TeamWeapon: return "Team weapon";
    case RaceControl::Pause: return "Pause";
    }
    return "";
}

BindResult bindPad(const PadDevice& d, const GamepadMapping* mapping, const CustomBindings& custom) {
    const Resolver r(d, mapping);
    BindResult out;
    out.table = r.table();
    out.layoutKnown = d.xinputPath || d.igPath || mapping != nullptr;
    int diAxisOf[action::Count];
    std::fill(std::begin(diAxisOf), std::end(diAxisOf), -1);

    for (int k = 0; k < vbutton::Count; ++k) {
        std::optional<Source> src = kDigitalTargets[k];
        // The old launcher leaves the trigger buttons unbound: the game reads triggers
        // through the analogue channels.
        if (k == vbutton::LT || k == vbutton::RT)
            src.reset();
        if (custom.digital[static_cast<std::size_t>(k)])
            src = *custom.digital[static_cast<std::size_t>(k)];
        if (!src)
            continue;
        if (const auto res = r.resolve(*src, true)) {
            out.pad.digital[static_cast<std::size_t>(k)] = res->binding;
            out.digitalSrc[static_cast<std::size_t>(k)] = src;
        }
    }
    for (int k = 0; k < action::Count; ++k) {
        std::optional<Source> src = kAnalogueTargets[k];
        if (custom.analogue[static_cast<std::size_t>(k)])
            src = *custom.analogue[static_cast<std::size_t>(k)];
        if (!src)
            continue;
        if (const auto res = r.resolve(*src, false)) {
            out.pad.analogue[static_cast<std::size_t>(k)] = res->binding;
            out.analogueSrc[static_cast<std::size_t>(k)] = src;
            diAxisOf[k] = res->diAxis;
        }
    }

    // Menus (MenuButton order).
    static constexpr int kMenuBits[kMenuButtons] = {devbit::A,  devbit::B,  devbit::X,    devbit::Y,
                                                     devbit::LB, devbit::RB, devbit::Back, devbit::Start};
    static constexpr Ctl kMenuHome[kMenuButtons] = {Ctl::A,            Ctl::B,             Ctl::X,    Ctl::Y,
                                                    Ctl::LeftShoulder, Ctl::RightShoulder, Ctl::Back, Ctl::Start};
    for (int i = 0; i < kMenuButtons; ++i) {
        const auto c = r.menuControl(kMenuBits[i]);
        out.menuSrc[static_cast<std::size_t>(i)] = c;
        if (c && *c != kMenuHome[i] && out.layoutKnown)
            out.menuMismatch = true;
    }

    // Checks (docs/PLAN.md §5, point 4).
    const auto& a = out.pad.analogue;
    out.sharedTriggers = diAxisOf[action::Drift] >= 0 && diAxisOf[action::Drift] == diAxisOf[action::Accelerate];
    out.triggerButtons = (a[action::Drift] && a[action::Drift]->digitalInput) ||
                         (a[action::Accelerate] && a[action::Accelerate]->digitalInput);
    const auto& dg = out.pad.digital;
    if (!a[action::Left] || !a[action::Right])
        out.missing.push_back(RaceControl::Steer);
    if (!a[action::Accelerate])
        out.missing.push_back(RaceControl::Accelerate);
    if (!a[action::Drift])
        out.missing.push_back(RaceControl::Drift);
    if (!dg[vbutton::A])
        out.missing.push_back(RaceControl::Fire);
    if (!a[action::RollLeft] || !a[action::RollRight] || !a[action::FlipForward] || !a[action::FlipBack])
        out.missing.push_back(RaceControl::Stunts);
    if (!dg[vbutton::X])
        out.missing.push_back(RaceControl::RearView);
    if (!dg[vbutton::Y])
        out.missing.push_back(RaceControl::TeamWeapon);
    if (!dg[vbutton::Start])
        out.missing.push_back(RaceControl::Pause);
    return out;
}

} // namespace tl
