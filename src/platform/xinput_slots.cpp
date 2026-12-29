#include "platform/xinput_slots.h"

#include <windows.h>

namespace tl {

namespace {

// XInputGetCapabilitiesEx, which has no name, only number 108 in xinput1_4.dll. SDL uses it the same way.
struct CapabilitiesEx {
    BYTE capabilities[20];
    WORD vid, pid, version, unknown;
    DWORD unknown2;
};
using GetCapabilitiesEx = DWORD(WINAPI*)(DWORD, DWORD, DWORD, CapabilitiesEx*);

// Never unloaded: Steam's overlay hooks them.
HMODULE gamesXInput() {
    static const HMODULE dll = [] {
        HMODULE m = LoadLibraryW(L"xinput1_3.dll");
        return m ? m : LoadLibraryW(L"xinput1_4.dll");
    }();
    return dll;
}
GetCapabilitiesEx capabilitiesEx() {
    static const auto f = [] {
        HMODULE m = LoadLibraryW(L"xinput1_4.dll");
        return m ? reinterpret_cast<GetCapabilitiesEx>(reinterpret_cast<void*>(GetProcAddress(m, MAKEINTRESOURCEA(108)))) : nullptr;
    }();
    return f;
}

} // namespace

XInputSlots readXInputSlots(XInputGetStateFn getState, std::string* note) {
    XInputSlots r;
    if (!getState)
        if (HMODULE m = gamesXInput())
            getState = reinterpret_cast<XInputGetStateFn>(reinterpret_cast<void*>(GetProcAddress(m, "XInputGetState")));
    if (!getState) {
        if (note) *note = "XInput can't be loaded";
        return r;
    }
    r.known = true;
    for (DWORD i = 0; i < 4; ++i) {
        alignas(8) BYTE state[32]{};
        r.slot[i].connected = getState(i, state) == ERROR_SUCCESS;
    }
    const GetCapabilitiesEx models = capabilitiesEx();
    if (!models) {
        if (note) *note = "XInput can't say which models they are";
        return r;
    }
    // The models come from the newer XInput. If the two don't agree on who is where, it says nothing about the game's.
    XInputSlots newer;
    newer.known = true;
    bool same = true;
    for (DWORD i = 0; i < 4; ++i) {
        CapabilitiesEx c{};
        if (models(1, i, 0, &c) == ERROR_SUCCESS)
            newer.slot[i] = {true, c.vid, c.pid};
        same &= newer.slot[i].connected == r.slot[i].connected;
    }
    if (same)
        return newer;
    if (note) *note = "models unknown, as xinput1_4 has them otherwise: " + slotsText(newer);
    return r;
}

bool steamOverlayHere() { return GetModuleHandleW(L"gameoverlayrenderer.dll") != nullptr; }

} // namespace tl
