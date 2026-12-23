#pragma once

#include "core/first_run.h"
#include "core/guid.h"

#include <string>
#include <vector>

namespace tl {

struct Adapter {
    unsigned index = 0;
    Guid id;                         // D3D9 DeviceIdentifier: settings.xml's device/guid
    std::string name;                // driver description
    std::vector<DisplayMode> modes;  // 32-bpp sizes that have a 60 Hz mode, smallest first
};

// The primary monitor's current mode (fast; fine before the first frame).
DisplayMode desktopMode(int* refreshHz = nullptr);

// Every D3D9 adapter, in the order the game sees them. Slow under DXVK (it creates a
// device), so the UI runs this on its worker thread.
std::vector<Adapter> enumerateAdapters();

} // namespace tl
