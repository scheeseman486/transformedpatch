#include "platform/display.h"

#include "platform/log.h"
#include "platform/win.h"

#include <d3d9.h>
#include <dxgi.h>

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

// Loaded by hand, so Launcher.exe doesn't import it at start-up, and from the system folder: a d3d9.dll beside
// the game may be a mod's loader, which would bring the game's plugins here.
static HMODULE systemLibrary(const wchar_t* name) {
    wchar_t path[MAX_PATH + 16];
    const UINT n = GetSystemDirectoryW(path, MAX_PATH);
    if (n == 0 || n >= MAX_PATH)
        return nullptr;
    wcscpy(path + n, name);
    return LoadLibraryW(path);
}

std::vector<std::string> graphicsCards() {
    std::vector<std::string> out;
    log::write("graphics cards: loading DXGI");  // a line for each step: launchers have ended somewhere in here (issues 5, 6)
    HMODULE lib = systemLibrary(L"\\dxgi.dll");
    if (!lib)
        return out;
    using CreateFn = HRESULT(WINAPI*)(REFIID, void**);
    const auto create = reinterpret_cast<CreateFn>(reinterpret_cast<void*>(GetProcAddress(lib, "CreateDXGIFactory1")));
    IDXGIFactory1* factory = nullptr;
    if (create && SUCCEEDED(create(__uuidof(IDXGIFactory1), reinterpret_cast<void**>(&factory)))) {
        IDXGIAdapter1* a = nullptr;
        for (UINT i = 0; SUCCEEDED(factory->EnumAdapters1(i, &a)); ++i) {
            DXGI_ADAPTER_DESC1 d{};
            if (SUCCEEDED(a->GetDesc1(&d)))
                out.push_back(win::u8(d.Description));
            log::write("  %s, %04x:%04x", win::u8(d.Description).c_str(), d.VendorId, d.DeviceId);
            a->Release();
        }
        factory->Release();
    }
    log::write("graphics cards: unloading DXGI");
    FreeLibrary(lib);
    return out;
}

std::vector<Adapter> enumerateAdapters() {
    std::vector<Adapter> out;
    log::write("screens: loading Direct3D 9");
    HMODULE lib = systemLibrary(L"\\d3d9.dll");
    if (!lib)
        return out;
    using CreateFn = IDirect3D9*(WINAPI*)(UINT);
    const auto create = reinterpret_cast<CreateFn>(reinterpret_cast<void*>(GetProcAddress(lib, "Direct3DCreate9")));
    log::write("screens: starting Direct3D 9");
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
            log::write("  %s, %u sizes at 60 Hz", a.name.c_str(), static_cast<unsigned>(a.modes.size()));
            out.push_back(std::move(a));
        }
        d3d->Release();
    }
    log::write("screens: unloading Direct3D 9");
    FreeLibrary(lib);
    return out;
}

bool protonShowsHdr() {
    // Proton gives its programs the host's folders its own Wine files are in: "/home/..." is Z:\\home\\...
    const std::wstring dirs = win::envVar(L"WINEDLLPATH");
    bool known = false;
    for (std::size_t at = 0; at < dirs.size();) {
        const std::size_t end = std::min(dirs.find(L':', at), dirs.size());
        std::wstring dir = L"Z:" + dirs.substr(at, end - at) + L"/i386-windows/";
        std::replace(dir.begin(), dir.end(), L'/', L'\\');
        if (win::fileExists(dir + L"winewayland.drv"))
            return true;
        known = known || win::fileExists(dir + L"ntdll.dll");
        at = end + 1;
    }
    return !known;
}

} // namespace tl
