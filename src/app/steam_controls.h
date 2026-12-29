#pragma once
// Steam Input as the launcher sees it (docs/INPUT.md): which controllers are on the game's own controls in Steam, and what is
// on each of those. Steam counts the launcher as the game, so this is what the fix will find.

#include "platform/steam_input.h"

#include <string>

namespace tl {

struct Paths;

class SteamControls {
public:
    SteamControls() = default;
    SteamControls(const SteamControls&) = delete;
    SteamControls& operator=(const SteamControls&) = delete;
    ~SteamControls() { stop(); }

    // Loads the game's steam_api.dll and asks it for Steam Input. Can take a moment; from any thread, before anything else here.
    void start(const Paths& paths);
    // Before the game starts, which does the same for itself.
    void stop();
    bool on() const { return client_.isOpen(); }

    // Asks Steam for news. Often: Steam answers over time, most of all right after start().
    void update();
    // Whether the pad in an XInput slot is on the game's own controls. While Steam hasn't got that far, it's expected to be.
    bool ours(int slot) const;
    unsigned actions() const;  // the same for all four, a bit each
    bool settled() const;  // it has had its time for that
    const steam::Controller* pad(int slot) const { return client_.inSlot(slot); }
    const steam::Client& client() const { return client_; }

private:
    void* api_ = nullptr;
    unsigned long started_ = 0;
    steam::Client client_;
};

} // namespace tl
