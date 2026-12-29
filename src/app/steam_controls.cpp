#include "app/steam_controls.h"

#include "platform/log.h"
#include "platform/paths.h"
#include "platform/win.h"

#include <windows.h>

namespace tl {

namespace {
constexpr DWORD kSettleMs = 1500;  // from start to having read the layouts, with room to spare
}

void SteamControls::start(const Paths& paths) {
    if (api_)
        return;
    // Only as the game that Steam started: otherwise Steam Input isn't there, and Steam would show the game as running.
    if (win::envVar(L"SteamAppId").empty())
        return;
    api_ = LoadLibraryExW((paths.gameDir + L"\\steam_api.dll").c_str(), nullptr, LOAD_WITH_ALTERED_SEARCH_PATH);
    const auto module = static_cast<HMODULE>(api_);
    const auto init = module ? reinterpret_cast<bool(__cdecl*)()>(reinterpret_cast<void*>(GetProcAddress(module, "SteamAPI_Init"))) : nullptr;
    std::string why = "steam_api.dll can't be loaded";
    if (init) {
        win::ensureDir(paths.gameDir + L"\\TransformedPatch");
        if (!init())
            why = "Steam isn't running";
        else if (client_.open(api_, paths.gameDir + L"\\TransformedPatch\\SteamInput", why))
            started_ = GetTickCount();
    }
    log::write("Steam Input: %s", on() ? "on" : ("off, " + why).c_str());
}

void SteamControls::stop() {
    if (!api_)
        return;
    const auto module = static_cast<HMODULE>(api_);
    client_ = {};
    if (const auto shutdown = reinterpret_cast<void(__cdecl*)()>(reinterpret_cast<void*>(GetProcAddress(module, "SteamAPI_Shutdown"))))
        shutdown();
    api_ = nullptr;  // the file stays loaded: it leaves things of its own running
}

// Always the set that is an ordinary pad: with any other, the launcher's own pad would go quiet.
void SteamControls::update() { client_.frame(steam::Set::Gamepad); }

bool SteamControls::settled() const { return !on() || GetTickCount() - started_ > kSettleMs; }

bool SteamControls::ours(int slot) const {
    if (!on())
        return false;
    const steam::Controller* c = client_.inSlot(slot);
    return (c && c->ours) || !settled();
}

unsigned SteamControls::actions() const {
    unsigned out = 0;
    for (int slot = 0; slot < 4; ++slot)
        out |= static_cast<unsigned>(ours(slot)) << slot;
    return out;
}

} // namespace tl
