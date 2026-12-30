#include "platform/event_log.h"

#include "core/event_note.h"
#include "platform/win.h"

#include <winevt.h>

#include <algorithm>
#include <cstdio>

namespace tl {

namespace {

std::string localTime(const std::string& utc) {
    unsigned y = 0, mo = 0, d = 0, h = 0, mi = 0, s = 0;
    if (std::sscanf(utc.c_str(), "%u-%u-%uT%u:%u:%u", &y, &mo, &d, &h, &mi, &s) != 6)
        return utc;
    SYSTEMTIME t{};
    t.wYear = static_cast<WORD>(y), t.wMonth = static_cast<WORD>(mo), t.wDay = static_cast<WORD>(d);
    t.wHour = static_cast<WORD>(h), t.wMinute = static_cast<WORD>(mi), t.wSecond = static_cast<WORD>(s);
    SYSTEMTIME local{};
    if (!SystemTimeToTzSpecificLocalTime(nullptr, &t, &local))
        return utc;
    char buf[32];
    std::snprintf(buf, sizeof buf, "%04u-%02u-%02u %02u:%02u:%02u", local.wYear, local.wMonth, local.wDay, local.wHour, local.wMinute, local.wSecond);
    return buf;
}

} // namespace

std::vector<std::string> windowsNotes(const std::wstring& gameDir) {
    std::vector<std::string> out;
    const HMODULE lib = LoadLibraryExW(L"wevtapi.dll", nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32);
    if (!lib)
        return out;
    const auto get = [&](auto& f, const char* name) {
        f = reinterpret_cast<std::remove_reference_t<decltype(f)>>(reinterpret_cast<void*>(GetProcAddress(lib, name)));
        return f != nullptr;
    };
    decltype(&EvtQuery) query;
    decltype(&EvtNext) next;
    decltype(&EvtRender) render;
    decltype(&EvtClose) close;
    if (!get(query, "EvtQuery") || !get(next, "EvtNext") || !get(render, "EvtRender") || !get(close, "EvtClose"))
        return out;

    constexpr wchar_t kApps[] = L"*[System[Provider[@Name='Application Error' or @Name='Application Hang' or @Name='Windows Error Reporting']"
                                L" and TimeCreated[timediff(@SystemTime) <= 1209600000]]]";
    constexpr wchar_t kDriver[] = L"*[System[Provider[@Name='Display'] and TimeCreated[timediff(@SystemTime) <= 1209600000]]]";
    const std::string game = win::u8(gameDir);
    std::vector<EventNote> found;
    for (const auto& [channel, what] : {std::pair<const wchar_t*, const wchar_t*>{L"Application", kApps}, {L"System", kDriver}}) {
        const EVT_HANDLE all = query(nullptr, channel, what, EvtQueryChannelPath | EvtQueryReverseDirection);
        if (!all) {
            out.push_back(win::u8(channel) + ": can't be read, error " + std::to_string(GetLastError()));
            continue;
        }
        EVT_HANDLE e = nullptr;
        DWORD n = 0;
        for (int i = 0; i < 400 && next(all, 1, &e, 1000, 0, &n) && n; ++i) {
            std::vector<wchar_t> xml(16384);
            DWORD used = 0, properties = 0;
            if (render(nullptr, e, EvtRenderEventXml, static_cast<DWORD>(xml.size() * sizeof(wchar_t)), xml.data(), &used, &properties)) {
                xml.back() = 0;
                EventNote note = eventNote(win::u8(xml.data()), game);
                if (!note.text.empty())
                    found.push_back(std::move(note));
            }
            close(e);
        }
        close(all);
    }
    std::sort(found.begin(), found.end(), [](const EventNote& a, const EventNote& b) { return a.time > b.time; });
    for (std::size_t i = 0; i < found.size() && i < 16; ++i)
        out.push_back(localTime(found[i].time) + " " + found[i].text);
    return out;
}

} // namespace tl
