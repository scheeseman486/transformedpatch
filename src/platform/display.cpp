#include "platform/display.h"

#include "platform/win.h"

#include <d3d9.h>

#include <algorithm>

namespace tl {

DisplayMode desktopMode(int* refreshHz) {
    DEVMODEW dm{};
    dm.dmSize = sizeof dm;
    if (EnumDisplaySettingsW(nullptr, ENUM_CURRENT_SETTINGS, &dm)) {
        if (refreshHz)
            *refreshHz = static_cast<int>(dm.dmDisplayFrequency);
        return {static_cast<int>(dm.dmPelsWidth), static_cast<int>(dm.dmPelsHeight)};
    }
    if (refreshHz)
        *refreshHz = 0;
    return {GetSystemMetrics(SM_CXSCREEN), GetSystemMetrics(SM_CYSCREEN)};
}

std::vector<Adapter> enumerateAdapters() {
    std::vector<Adapter> out;
    // Loaded by hand, so Launcher.exe doesn't import d3d9.dll at start-up, and from the system
    // folder: the d3d9.dll beside the game is the patch's loader, which brings the game's plugins.
    wchar_t path[MAX_PATH + 16];
    const UINT n = GetSystemDirectoryW(path, MAX_PATH);
    if (n == 0 || n >= MAX_PATH)
        return out;
    wcscpy(path + n, L"\\d3d9.dll");
    HMODULE lib = LoadLibraryW(path);
    if (!lib)
        return out;
    using CreateFn = IDirect3D9*(WINAPI*)(UINT);
    const auto create = reinterpret_cast<CreateFn>(reinterpret_cast<void*>(GetProcAddress(lib, "Direct3DCreate9")));
    IDirect3D9* d3d = create ? create(D3D_SDK_VERSION) : nullptr;
    if (d3d) {
        const UINT count = d3d->GetAdapterCount();
        for (UINT i = 0; i < count; ++i) {
            Adapter a;
            a.index = i;
            D3DADAPTER_IDENTIFIER9 id{};
            if (SUCCEEDED(d3d->GetAdapterIdentifier(i, 0, &id))) {
                a.id = win::fromGUID(id.DeviceIdentifier);
                a.name = id.Description;
            }
            const UINT modes = d3d->GetAdapterModeCount(i, D3DFMT_X8R8G8B8);
            for (UINT m = 0; m < modes; ++m) {
                D3DDISPLAYMODE dm{};
                if (FAILED(d3d->EnumAdapterModes(i, D3DFMT_X8R8G8B8, m, &dm)) || dm.RefreshRate != 60)
                    continue;
                const DisplayMode mode{static_cast<int>(dm.Width), static_cast<int>(dm.Height)};
                if (std::find(a.modes.begin(), a.modes.end(), mode) == a.modes.end())
                    a.modes.push_back(mode);
            }
            std::sort(a.modes.begin(), a.modes.end(), [](DisplayMode x, DisplayMode y) {
                return x.width != y.width ? x.width < y.width : x.height < y.height;
            });
            out.push_back(std::move(a));
        }
        d3d->Release();
    }
    FreeLibrary(lib);
    return out;
}

} // namespace tl
