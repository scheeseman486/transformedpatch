#pragma once
// Steam Input through the game's own steam_api.dll (docs/INPUT.md). That file is from 2013 and doesn't know Steam Input, but
// it can ask the Steam client for any interface by its name. Built into both the launcher and the fix.

#include "core/steam_layout.h"

#include <cstdint>
#include <string>

namespace tl::steam {

struct Controller {
    std::uint64_t handle = 0;
    int type = 0;       // Steam's ESteamInputType
    int slot = -1;      // of the ordinary pad Steam makes for it, or -1
    bool ours = false;  // on a layout made of our actions, whoever made it. Otherwise it's an ordinary pad to the game
    bool away = false;  // ours, but in a gap: Steam has nothing to say about it, and `pad` is from before
    Set set = Set::Gamepad;
    Pad pad;            // what its actions of that set come to
    Gap gap;
};

// Gravity's pull and the turning speed as the sensors have them: x to the right, y away from the player, z up through the face.
struct Motion {
    float pull[3]; // in g; lying flat it's 0, 0, 1
    float turn[3]; // degrees per second
};

class Client {
public:
    // Once steam_api.dll has been initialised. Writes the layouts to `folder` if they aren't there yet, and gives them to
    // Steam. False with the reason: there's no Steam Input then.
    bool open(void* steamApi, const std::wstring& folder, std::string& why);
    bool isOpen() const { return self_ != nullptr; }
    // Why open() failed: only that Steam's interfaces weren't up. It can be asked again.
    bool notYet() const { return notYet_; }

    // Once a frame: reads every controller, and has those on our layouts use this set. Short gaps are bridged (Gap).
    void frame(Set set);
    int count() const { return count_; }
    const Controller& at(int i) const { return found_[i]; }
    const Controller* inSlot(int slot) const;

    bool down(const Controller& c, const Action& a) const;
    // False without motion sensors.
    bool motion(const Controller& c, Motion& m) const;

    // What the player has on an action: Steam's picture of it (a PNG's path, UTF-8) and its name, "" with nothing on it. They
    // can rebind at any time, so ask again rather than keep the answer.
    enum class Style { Knockout = 0, Light = 1, Dark = 2 };
    int origin(const Controller& c, const Action& a) const; // 0: nothing
    std::string glyph(int origin, Style style) const;
    std::string originName(int origin) const;

    // Steam's own screen for changing the layout. False if it can't open (no overlay).
    bool showBindings(const Controller& c) const;

private:
    template <class R, class... A> R call(int slot, A... a) const;
    void resolve();
    Pad read(std::uint64_t controller, Set set) const;
    static constexpr int kMax = 16, kActions = 64;
    bool notYet_ = false;
    void* self_ = nullptr;
    void** table_ = nullptr;
    unsigned long asked_ = 0;
    std::uint64_t sets_[static_cast<int>(Set::Count)] = {};
    std::uint64_t actions_[kActions] = {};
    Controller found_[kMax];
    int count_ = 0;
};

} // namespace tl::steam
