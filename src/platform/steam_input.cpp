#include "platform/steam_input.h"

#include "platform/win.h"

#include <algorithm>
#include <cmath>

namespace tl::steam {

namespace {

// ISteamInput, version 6: its functions by their place in the table.
enum Slot {
    kInit = 0, kSetManifest = 2, kRunFrame = 3, kGetControllers = 6, kGetSet = 9, kActivateSet = 10, kGetButton = 16,
    kButtonData = 17, kButtonOrigins = 18, kGetAnalog = 20, kAnalogData = 21, kAnalogOrigins = 22, kGlyphPng = 23,
    kOriginName = 26, kMotion = 29, kShowBindings = 36, kInputType = 37, kGamepadIndex = 39, kRevisionOf = 44,
};
constexpr const char* kVersion = "SteamInput006";
constexpr int kGenericInterface = 12; // in ISteamClient012

#pragma pack(push, 1)
struct ButtonData { bool down, active; };
struct AnalogData { int mode; float x, y; bool active; };
#pragma pack(pop)
struct MotionData { float rotation[4], pull[3], turn[3]; };

// Only what changed, so that nothing is written to the game's folder in vain.
bool keepFile(const std::wstring& path, const std::string& text) {
    HANDLE f = CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, 0, nullptr);
    if (f != INVALID_HANDLE_VALUE) {
        std::string was(text.size() + 1, '\0');
        DWORD n = 0;
        const bool same = ReadFile(f, was.data(), static_cast<DWORD>(was.size()), &n, nullptr) && n == text.size() &&
                          was.compare(0, n, text) == 0;
        CloseHandle(f);
        if (same)
            return true;
    }
    f = CreateFileW(path.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, 0, nullptr);
    if (f == INVALID_HANDLE_VALUE)
        return false;
    DWORD n = 0;
    const bool ok = WriteFile(f, text.data(), static_cast<DWORD>(text.size()), &n, nullptr) && n == text.size();
    CloseHandle(f);
    return ok;
}

std::string utf8(const std::wstring& w) {
    std::string s(static_cast<std::size_t>(WideCharToMultiByte(CP_UTF8, 0, w.data(), static_cast<int>(w.size()), nullptr, 0, nullptr, nullptr)), '\0');
    WideCharToMultiByte(CP_UTF8, 0, w.data(), static_cast<int>(w.size()), s.data(), static_cast<int>(s.size()), nullptr, nullptr);
    return s;
}

} // namespace

template <class R, class... A> R Client::call(int slot, A... a) const {
    return reinterpret_cast<R(__thiscall*)(void*, A...)>(table_[slot])(self_, a...);
}

bool Client::open(void* steamApi, const std::wstring& folder, std::string& why) {
    const auto api = static_cast<HMODULE>(steamApi);
    const auto get = [&](const char* name) { return reinterpret_cast<void*>(GetProcAddress(api, name)); };
    const auto client = reinterpret_cast<void*(__cdecl*)()>(get("SteamClient"));
    const auto user = reinterpret_cast<int(__cdecl*)()>(get("SteamAPI_GetHSteamUser"));
    const auto pipe = reinterpret_cast<int(__cdecl*)()>(get("SteamAPI_GetHSteamPipe"));
    void* const steam = client && user && pipe ? client() : nullptr;
    notYet_ = !steam || !user() || !pipe();
    if (notYet_) {
        why = "Steam isn't running";
        return false;
    }
    const auto generic = reinterpret_cast<void*(__thiscall*)(void*, int, int, const char*)>((*static_cast<void***>(steam))[kGenericInterface]);
    self_ = generic(steam, user(), pipe(), kVersion);
    if (!self_) {
        why = "this Steam doesn't have it";
        return false;
    }
    table_ = *static_cast<void***>(self_);
    auto fail = [&](const char* reason) {
        why = reason;
        self_ = nullptr;
        return false;
    };
    CreateDirectoryW(folder.c_str(), nullptr);
    for (const File& f : files())
        if (!keepFile(folder + L"\\" + std::wstring(f.name.begin(), f.name.end()), f.text))
            return fail("its layouts couldn't be written");
    if (!call<bool>(kInit, true))
        return fail("it didn't start");
    if (!call<bool>(kSetManifest, utf8(folder + L"\\" + std::wstring(kManifest, kManifest + std::char_traits<char>::length(kManifest))).c_str()))
        return fail("Steam didn't take its layouts");
    return true;
}

// Steam reads the files a little later. Until then it has no handles, or those of an older version's files. So now and again.
void Client::resolve() {
    const DWORD now = GetTickCount();
    if (asked_ && now - asked_ < 500)
        return;
    asked_ = now ? now : 1;
    for (int s = 0; s < static_cast<int>(Set::Count); ++s)
        sets_[s] = call<std::uint64_t>(kGetSet, setName(static_cast<Set>(s)));
    int i = 0;
    static_assert(sizeof actions_ / sizeof *actions_ == kActions);
    for (const Action& a : actions())
        if (i < kActions)
            actions_[i++] = call<std::uint64_t>(a.kind == Kind::Button ? kGetButton : kGetAnalog, a.name);
}

void Client::frame(Set set) {
    if (!self_)
        return;
    call<void>(kRunFrame, true);
    resolve();
    std::uint64_t handles[kMax] = {};
    const int n = call<int>(kGetControllers, handles);
    Controller was[kMax];
    std::copy_n(found_, count_, was);
    const Controller* const end = was + count_;
    count_ = n < 0 ? 0 : n > kMax ? kMax : n;
    const DWORD now = GetTickCount();
    for (int i = 0; i < count_; ++i) {
        const std::uint64_t h = handles[i];
        const Controller* const old = std::find_if(static_cast<const Controller*>(was), end, [&](const Controller& c) { return c.handle == h; });
        Controller c = old != end ? *old : Controller{};
        c.handle = h;
        c.type = call<int>(kInputType, h);
        c.slot = call<int>(kGamepadIndex, h);
        int major = 0, minor = 0;
        const bool on = call<bool>(kRevisionOf, h, &major, &minor) && major == kRevision && sets_[static_cast<int>(set)];
        c.away = c.gap.bridge(on, now);
        c.ours = on || c.away;
        if (on) {
            call<void>(kActivateSet, h, sets_[static_cast<int>(set)]);
            c.pad = read(h, set);
        } else if (!c.away || c.set != set)
            c.pad = {};  // what was held for other actions means something else now
        c.set = set;
        found_[i] = c;
    }
}

const Controller* Client::inSlot(int slot) const {
    for (int i = 0; i < count_; ++i)
        if (found_[i].slot == slot && slot >= 0)
            return &found_[i];
    return nullptr;
}

Pad Client::read(std::uint64_t controller, Set set) const {
    Pad out;
    int i = 0;
    for (const Action& a : actions()) {
        const std::uint64_t h = actions_[i++];
        if (a.set != set || !h)
            continue;
        Value v;
        if (a.kind == Kind::Button) {
            ButtonData d{};
            call<ButtonData*>(kButtonData, &d, controller, h);
            v.down = d.active && d.down;
        } else {
            AnalogData d{};
            call<AnalogData*>(kAnalogData, &d, controller, h);
            if (d.active)
                v.x = d.x, v.y = d.y;
        }
        put(out, a, v);
    }
    return out;
}

bool Client::down(const Controller& c, const Action& a) const {
    ButtonData d{};
    if (const std::uint64_t h = actions_[&a - actions().data()])
        call<ButtonData*>(kButtonData, &d, c.handle, h);
    return d.active && d.down;
}

bool Client::motion(const Controller& c, Motion& m) const {
    MotionData d{};
    call<MotionData*>(kMotion, &d, c.handle);
    // 2 g and 2000 degrees per second are the ends of their ranges.
    float all = 0;
    for (int i = 0; i < 3; ++i) {
        m.pull[i] = d.pull[i] * (2 / 32768.f);
        m.turn[i] = d.turn[i] * (2000 / 32768.f);
        all += std::fabs(d.pull[i]);
    }
    return all > 0; // gravity is always there
}

int Client::origin(const Controller& c, const Action& a) const {
    const std::uint64_t h = actions_[&a - actions().data()];
    int origins[8] = {};
    if (!h)
        return 0;
    const int n = call<int>(a.kind == Kind::Button ? kButtonOrigins : kAnalogOrigins, c.handle, sets_[static_cast<int>(a.set)], h, origins);
    return n > 0 ? origins[0] : 0;
}

std::string Client::glyph(int origin, Style style) const {
    constexpr int kMedium = 1; // 128 pixels
    const char* path = origin > 0 ? call<const char*>(kGlyphPng, origin, kMedium, static_cast<std::uint32_t>(style)) : nullptr;
    return path ? path : "";
}

std::string Client::originName(int origin) const {
    const char* name = origin > 0 ? call<const char*>(kOriginName, origin) : nullptr;
    return name ? name : "";
}

bool Client::showBindings(const Controller& c) const { return call<bool>(kShowBindings, c.handle); }

} // namespace tl::steam
