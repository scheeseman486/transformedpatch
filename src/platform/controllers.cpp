#include "platform/controllers.h"

#include "assets/embedded.h"
#include "platform/log.h"
#include "platform/steam_pads.h"
#include "platform/win.h"
#include "platform/xinput_slots.h"

// The GUIDs come from here rather than libdxguid, whose copies clash with SDL's under LTO.
#include <initguid.h>
#define DIRECTINPUT_VERSION 0x0800
#include <dinput.h>
#include <oleauto.h>
#include <wbemidl.h>

#include <algorithm>
#include <cwchar>
#include <set>

namespace tl {

namespace {

struct EnumCtx {
    IDirectInput8W* di;
    std::vector<PadDevice>* out;
};

// The DIJOYSTATE2 field an axis lands in, from its type: Wine's EnumObjects reports the
// device's own offsets in dwOfs, not the data format's (found with the probe).
BOOL CALLBACK onAxis(LPCDIDEVICEOBJECTINSTANCEW obj, LPVOID ref) {
    auto* axes = static_cast<std::vector<DiAxis>*>(ref);
    const GUID& t = obj->guidType;
    if (IsEqualGUID(t, GUID_XAxis))
        axes->push_back(DiAxis::X);
    else if (IsEqualGUID(t, GUID_YAxis))
        axes->push_back(DiAxis::Y);
    else if (IsEqualGUID(t, GUID_ZAxis))
        axes->push_back(DiAxis::Z);
    else if (IsEqualGUID(t, GUID_RxAxis))
        axes->push_back(DiAxis::Rx);
    else if (IsEqualGUID(t, GUID_RyAxis))
        axes->push_back(DiAxis::Ry);
    else if (IsEqualGUID(t, GUID_RzAxis))
        axes->push_back(DiAxis::Rz);
    else if (IsEqualGUID(t, GUID_Slider))
        axes->push_back(std::count(axes->begin(), axes->end(), DiAxis::Slider0) ? DiAxis::Slider1 : DiAxis::Slider0);
    return DIENUM_CONTINUE;
}

void readDevice(IDirectInputDevice8W* dev, PadDevice& p) {
    DIPROPDWORD vp{};
    vp.diph.dwSize = sizeof vp;
    vp.diph.dwHeaderSize = sizeof(DIPROPHEADER);
    vp.diph.dwHow = DIPH_DEVICE;
    if (SUCCEEDED(dev->GetProperty(DIPROP_VIDPID, &vp.diph))) {
        p.vid = LOWORD(vp.dwData);
        p.pid = HIWORD(vp.dwData);
    }
    DIPROPGUIDANDPATH gp{};
    gp.diph.dwSize = sizeof gp;
    gp.diph.dwHeaderSize = sizeof(DIPROPHEADER);
    gp.diph.dwHow = DIPH_DEVICE;
    if (SUCCEEDED(dev->GetProperty(DIPROP_GUIDANDPATH, &gp.diph))) {
        const std::string path = win::u8(gp.wszPath);
        p.igSlot = igSlotFromPath(path);
        p.igPath = p.igSlot >= 0;
        p.pathModel = pathModel(path);
    }
    DIDEVCAPS caps{};
    caps.dwSize = sizeof caps;
    if (SUCCEEDED(dev->GetCapabilities(&caps)))
        p.buttons = static_cast<int>(caps.dwButtons);
    // Axis numbers as SDL's mappings count them: the axes present, by DIJOYSTATE2 offset.
    dev->EnumObjects(onAxis, &p.axes, DIDFT_AXIS);
    std::sort(p.axes.begin(), p.axes.end());
    p.axes.erase(std::unique(p.axes.begin(), p.axes.end()), p.axes.end());
}

BOOL CALLBACK onDevice(LPCDIDEVICEINSTANCEW inst, LPVOID ref) {
    auto* ctx = static_cast<EnumCtx*>(ref);
    PadDevice p;
    p.instance = win::fromGUID(inst->guidInstance);
    p.name = win::u8(inst->tszProductName);
    // The product GUID's Data1 is PID << 16 | VID: a fallback when DIPROP_VIDPID fails.
    p.vid = LOWORD(inst->guidProduct.Data1);
    p.pid = HIWORD(inst->guidProduct.Data1);
    IDirectInputDevice8W* dev = nullptr;
    if (SUCCEEDED(ctx->di->CreateDevice(inst->guidInstance, &dev, nullptr)) && dev) {
        readDevice(dev, p);
        dev->Release();
    }
    ctx->out->push_back(std::move(p));
    return DIENUM_CONTINUE;
}

// The game's XInput test (Microsoft's IsXInputDevice sample): WMI Win32_PNPEntity,
// DeviceIDs containing "IG_", their VID/PID. Returns false if WMI couldn't be asked.
bool xinputVidPids(std::set<DWORD>& out) {
    IWbemLocator* loc = nullptr;
    IWbemServices* svc = nullptr;
    IEnumWbemClassObject* en = nullptr;
    BSTR ns = SysAllocString(L"\\\\.\\root\\cimv2");
    BSTR cls = SysAllocString(L"Win32_PNPEntity");
    BSTR prop = SysAllocString(L"DeviceID");
    bool ok = false;
    if (SUCCEEDED(CoCreateInstance(CLSID_WbemLocator, nullptr, CLSCTX_INPROC_SERVER, IID_IWbemLocator,
                                   reinterpret_cast<void**>(&loc))) &&
        SUCCEEDED(loc->ConnectServer(ns, nullptr, nullptr, nullptr, 0, nullptr, nullptr, &svc))) {
        CoSetProxyBlanket(svc, RPC_C_AUTHN_WINNT, RPC_C_AUTHZ_NONE, nullptr, RPC_C_AUTHN_LEVEL_CALL,
                          RPC_C_IMP_LEVEL_IMPERSONATE, nullptr, EOAC_NONE);
        if (SUCCEEDED(svc->CreateInstanceEnum(cls, 0, nullptr, &en))) {
            ok = true;
            for (;;) {
                IWbemClassObject* objs[20] = {};
                ULONG got = 0;
                const HRESULT h = en->Next(10000, 20, objs, &got);
                for (ULONG i = 0; i < got; ++i) {
                    VARIANT v;
                    VariantInit(&v);
                    if (SUCCEEDED(objs[i]->Get(prop, 0, &v, nullptr, nullptr)) && v.vt == VT_BSTR && v.bstrVal &&
                        std::wcsstr(v.bstrVal, L"IG_")) {
                        unsigned long vid = 0, pid = 0;
                        const wchar_t* sv = std::wcsstr(v.bstrVal, L"VID_");
                        const wchar_t* sp = std::wcsstr(v.bstrVal, L"PID_");
                        if (sv && sp && std::swscanf(sv, L"VID_%4lX", &vid) == 1 && std::swscanf(sp, L"PID_%4lX", &pid) == 1)
                            out.insert(MAKELONG(vid, pid));
                    }
                    VariantClear(&v);
                    objs[i]->Release();
                }
                if (got == 0 || h != WBEM_S_NO_ERROR)
                    break;
            }
        }
    }
    if (en)
        en->Release();
    if (svc)
        svc->Release();
    if (loc)
        loc->Release();
    SysFreeString(ns);
    SysFreeString(cls);
    SysFreeString(prop);
    return ok;
}

// "; the game reads slot 2 for it; the same controller again"
std::string slotNote(const PadDevice& p) {
    if (!p.xinputPath)
        return {};
    std::string t = "; the game reads slot " + std::to_string(p.number) + " for it";
    if (p.duplicate)
        t += "; the same controller again, left out";
    else if (p.slot >= 0)
        t += p.slot == p.number ? ", where it is" : ", but it's in slot " + std::to_string(p.slot);
    else if (p.asleep)
        t += "; not connected";
    return t;
}

} // namespace

ControllerScan scanControllers() {
    ControllerScan scan;
    const double t0 = log::sinceStartMs();
    const HRESULT com = CoInitializeEx(nullptr, COINIT_MULTITHREADED);

    HMODULE lib = LoadLibraryW(L"dinput8.dll");
    using CreateFn = HRESULT(WINAPI*)(HINSTANCE, DWORD, REFIID, LPVOID*, LPUNKNOWN);
    const auto create =
        lib ? reinterpret_cast<CreateFn>(reinterpret_cast<void*>(GetProcAddress(lib, "DirectInput8Create"))) : nullptr;
    IDirectInput8W* di = nullptr;
    if (create && SUCCEEDED(create(GetModuleHandleW(nullptr), DIRECTINPUT_VERSION, IID_IDirectInput8W,
                                   reinterpret_cast<void**>(&di), nullptr)) && di) {
        EnumCtx ctx{di, &scan.pads};
        scan.directInputOk = SUCCEEDED(di->EnumDevices(DI8DEVCLASS_GAMECTRL, onDevice, &ctx, DIEDFL_ATTACHEDONLY));
        di->Release();
    }
    if (lib)
        FreeLibrary(lib);

    const double t1 = log::sinceStartMs();
    // The test only finds devices with "IG_" in their IDs, so it can only pass pads with
    // an IG_ path. Skip it otherwise: WMI takes a second to start under Wine.
    std::set<DWORD> xinput;
    const bool askWmi = std::any_of(scan.pads.begin(), scan.pads.end(), [](const PadDevice& p) { return p.igPath; });
    scan.wmiAsked = askWmi;
    if (askWmi)
        scan.wmiOk = xinputVidPids(xinput);
    const double t2 = log::sinceStartMs();
    for (PadDevice& p : scan.pads)
        p.xinputPath = xinput.count(MAKELONG(p.vid, p.pid)) != 0;
    scan.steamSlots = readSteamPads();
    std::string note;
    scan.slots = readXInputSlots(nullptr, &note);
    assignSlots(scan.pads, scan.slots);

    if (SUCCEEDED(com))
        CoUninitialize();
    log::write("controllers: %u found; DirectInput %s in %.0f ms, WMI %s in %.0f ms; %u Steam slots",
               static_cast<unsigned>(scan.pads.size()), scan.directInputOk ? "ok" : "failed", t1 - t0,
               !askWmi ? "not needed" : scan.wmiOk ? "ok" : "failed", t2 - t1, static_cast<unsigned>(scan.steamSlots.size()));
    log::write("XInput slots: %s%s%s%s", slotsText(scan.slots).c_str(), note.empty() ? "" : "; ", note.c_str(),
               steamOverlayHere() ? "; Steam's overlay is in the launcher" : "");
    static const char* const kAxisNames[] = {"X", "Y", "Z", "Rx", "Ry", "Rz", "S0", "S1"};
    for (const PadDevice& p : scan.pads) {
        std::string axes;
        for (DiAxis a : p.axes)
            axes += std::string(axes.empty() ? "" : " ") + kAxisNames[static_cast<int>(a)];
        log::write("  %s %04x:%04x, %d buttons, axes %s, %s path%s; %s%s", p.name.c_str(), p.vid, p.pid, p.buttons,
                   axes.c_str(), p.xinputPath ? "XInput" : "DirectInput", p.igPath ? ", IG_" : "",
                   p.pathModel.empty() ? "no device path" : p.pathModel.c_str(), slotNote(p).c_str());
    }
    return scan;
}

const std::string& controllerDatabase(const std::wstring& exeDir) {
    static const std::string db = [&] {
        std::string text;
        if (win::readFile(exeDir + L"\\gamecontrollerdb.txt", text)) {
            log::write("using gamecontrollerdb.txt beside the exe");
            text += '\n';
        }
        return text + unpackAsset("gamecontrollerdb.txt");
    }();
    return db;
}

} // namespace tl
