#pragma once
// Which model a DirectInput device is, and what its path says. For the launcher's own devices and the game's, so both see a pad
// the same way. After dinput.h, whose GUIDs each of the two brings in for itself.

#include "core/binder.h"
#include "core/pad_identity.h"
#include "core/pad_slots.h"

#include <string>

namespace tl {

template <class Device>  // IDirectInputDevice8A or W: these answers are the same
void readIdentity(Device* dev, PadDevice& p) {
    DIPROPDWORD model{};
    model.diph.dwSize = sizeof model;
    model.diph.dwHeaderSize = sizeof(DIPROPHEADER);
    model.diph.dwHow = DIPH_DEVICE;
    if (SUCCEEDED(dev->GetProperty(DIPROP_VIDPID, &model.diph))) {
        p.vid = LOWORD(model.dwData);
        p.pid = HIWORD(model.dwData);
    }
    DIPROPGUIDANDPATH at{};
    at.diph.dwSize = sizeof at;
    at.diph.dwHeaderSize = sizeof(DIPROPHEADER);
    at.diph.dwHow = DIPH_DEVICE;
    if (SUCCEEDED(dev->GetProperty(DIPROP_GUIDANDPATH, &at.diph))) {
        char path[MAX_PATH * 3] = "";
        WideCharToMultiByte(CP_UTF8, 0, at.wszPath, -1, path, sizeof path - 1, nullptr, nullptr);
        p.igSlot = igSlotFromPath(path);
        p.igPath = p.igSlot >= 0;
        p.pathModel = pathModel(path);
    }
}

} // namespace tl
