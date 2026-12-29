#include "fix/data_folder.h"
#include "fix/table_changes.h"

#include <algorithm>
#include <vector>

namespace data_folder {
namespace {

std::wstring g_root;               // our folder, in full
std::string g_game;                // the game's folder as the game would write it, lower case
std::vector<std::string> g_files;  // what's in ours, relative to it, lower case, sorted
std::vector<std::string> g_dirs;   // likewise its folders: "", "characters\", ...
std::vector<table_changes::Change> g_changes;
bool g_trace, g_on;
Log g_log;

decltype(&CreateFileA) o_CreateFile;
decltype(&GetFileAttributesA) o_GetFileAttributes;
decltype(&FindFirstFileExA) o_FindFirst;
decltype(&FindNextFileA) o_FindNext;
decltype(&FindClose) o_FindClose;
decltype(&ReadFile) o_ReadFile;
decltype(&CloseHandle) o_CloseHandle;

SRWLOCK g_lock = SRWLOCK_INIT;
struct Listing {
    std::vector<WIN32_FIND_DATAA> all;
    std::size_t next;
};
std::vector<Listing*> g_listings;  // under g_lock; the game gets the pointer as its search handle
HANDLE volatile g_tables[4];       // GameData.M00, while the game has it open: the changes go in as it's read

char low(char c) { return c >= 'A' && c <= 'Z' ? static_cast<char>(c + 32) : c == '/' ? '\\' : c; }

// Names of the game's are plain; one that isn't can't be asked for.
bool narrow(const wchar_t* w, char* out, int size) {
    BOOL lost = FALSE;
    return WideCharToMultiByte(CP_ACP, 0, w, -1, out, size, nullptr, &lost) && !lost;
}
std::wstring widen(const std::string& s) {
    wchar_t w[MAX_PATH * 2];
    return MultiByteToWideChar(CP_ACP, 0, s.c_str(), -1, w, MAX_PATH * 2) ? w : L"";
}

void scan(const std::wstring& dir, const std::string& name, int depth) {
    WIN32_FIND_DATAW f;
    HANDLE h = FindFirstFileW((dir + L"*").c_str(), &f);
    if (h == INVALID_HANDLE_VALUE) return;
    g_dirs.push_back(name);
    do {
        char n[MAX_PATH * 2];
        if (f.cFileName[0] == L'.' || !narrow(f.cFileName, n, sizeof n)) continue;  // also the folders themselves
        for (char* c = n; *c; c++) *c = low(*c);
        if (!(f.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY)) g_files.push_back(name + n);
        else if (depth < 16) scan(dir + f.cFileName + L"\\", name + n + "\\", depth + 1);
    } while (FindNextFileW(h, &f));
    FindClose(h);
}

bool has(const std::vector<std::string>& sorted, const std::string& name) { return std::binary_search(sorted.begin(), sorted.end(), name); }

// The part of a path after the game's Data\, tidied: the game writes "./data/x" as well as ".\Data\x". False if it's elsewhere.
bool inData(const char* path, std::string& out) {
    out.clear();
    if (!path) return false;
    for (const char* c = path; *c; c++) {
        const char ch = low(*c);
        if (ch == '\\' && !out.empty() && out.back() == '\\') continue;
        out += ch;
        if (out.ends_with(".\\") && (out.size() == 2 || out[out.size() - 3] == '\\')) out.resize(out.size() - 2);
    }
    if (!g_game.empty() && out.starts_with(g_game)) out.erase(0, g_game.size());
    if (!out.starts_with("data\\")) return false;
    out.erase(0, 5);
    return true;
}

HANDLE WINAPI hkCreateFile(LPCSTR path, DWORD access, DWORD share, LPSECURITY_ATTRIBUTES sa, DWORD how, DWORD flags, HANDLE like) {
    std::string name;
    const bool reads = how == OPEN_EXISTING && !(access & (GENERIC_WRITE | GENERIC_ALL)) && inData(path, name);
    if (reads && has(g_files, name)) {
        HANDLE h = CreateFileW((g_root + widen(name)).c_str(), access, share, sa, how, flags, like);
        if (g_trace) g_log("file of ours: %s%s", path, h == INVALID_HANDLE_VALUE ? " (couldn't be opened)" : "");
        if (h != INVALID_HANDLE_VALUE) return h;
    }
    HANDLE h = o_CreateFile(path, access, share, sa, how, flags, like);
    const DWORD error = GetLastError();
    if (h != INVALID_HANDLE_VALUE && !g_changes.empty() && reads && name == "gamedata.m00") {
        bool kept = false;
        for (HANDLE volatile& t : g_tables)
            if (!kept) kept = !InterlockedCompareExchangePointer(const_cast<void**>(&t), h, nullptr);
        if (!kept) g_log("racers: the game opened its tables too many times"); // they'd be as shipped there
    }
    if (g_trace) g_log("file: %s%s", path ? path : "(none)", h == INVALID_HANDLE_VALUE ? ", not opened" : "");
    SetLastError(error);
    return h;
}

BOOL WINAPI hkReadFile(HANDLE h, LPVOID to, DWORD n, LPDWORD got, LPOVERLAPPED o) {
    bool table = false;
    if (h)
        for (HANDLE volatile& t : g_tables) table |= t == h;
    if (!table) return o_ReadFile(h, to, n, got, o);
    LARGE_INTEGER at{}, none{};
    if (o) at.LowPart = o->Offset, at.HighPart = static_cast<LONG>(o->OffsetHigh);
    else SetFilePointerEx(h, none, &at, FILE_CURRENT);
    DWORD count = 0;
    const BOOL ok = o_ReadFile(h, to, n, &count, o);
    const DWORD error = GetLastError();
    if (got) *got = count;
    if (ok) table_changes::apply(g_changes, static_cast<std::uint64_t>(at.QuadPart), to, count);
    SetLastError(error);
    return ok;
}

BOOL WINAPI hkCloseHandle(HANDLE h) {
    if (h)
        for (HANDLE volatile& t : g_tables) InterlockedCompareExchangePointer(const_cast<void**>(&t), nullptr, h);
    return o_CloseHandle(h);
}

DWORD WINAPI hkGetFileAttributes(LPCSTR path) {
    std::string name;
    if (inData(path, name) && has(g_files, name)) return GetFileAttributesW((g_root + widen(name)).c_str());
    return o_GetFileAttributes(path);
}

// The game lists its whole Data folder at start, and only finds loose files that were in those lists: ours join them.
HANDLE WINAPI hkFindFirst(LPCSTR path, FINDEX_INFO_LEVELS level, LPVOID data, FINDEX_SEARCH_OPS op, LPVOID filter, DWORD flags) {
    std::string name;
    const bool data_ = inData(path, name);
    const std::size_t slash = name.rfind('\\');
    const std::string dir = name.substr(0, slash == std::string::npos ? 0 : slash + 1);
    HANDLE h = o_FindFirst(path, level, data, op, filter, flags);
    const DWORD error = GetLastError();
    if (g_trace) g_log("files listed: %s", path ? path : "(none)");
    WIN32_FIND_DATAW w;
    HANDLE mine = data_ && data && level == FindExInfoStandard && has(g_dirs, dir)
                      ? FindFirstFileExW((g_root + widen(name)).c_str(), FindExInfoStandard, &w, op, filter, flags) : INVALID_HANDLE_VALUE;
    if (mine == INVALID_HANDLE_VALUE) {
        SetLastError(error);
        return h;
    }
    auto* l = new Listing{};
    if (h != INVALID_HANDLE_VALUE) {
        WIN32_FIND_DATAA a = *static_cast<WIN32_FIND_DATAA*>(data);
        do l->all.push_back(a);
        while (o_FindNext(h, &a));
        o_FindClose(h);
    }
    do {
        WIN32_FIND_DATAA a{};
        if (!narrow(w.cFileName, a.cFileName, sizeof a.cFileName)) continue;
        a.dwFileAttributes = w.dwFileAttributes;
        a.ftCreationTime = w.ftCreationTime;
        a.ftLastAccessTime = w.ftLastAccessTime;
        a.ftLastWriteTime = w.ftLastWriteTime;
        a.nFileSizeHigh = w.nFileSizeHigh;
        a.nFileSizeLow = w.nFileSizeLow;
        const auto same = std::find_if(l->all.begin(), l->all.end(), [&](const WIN32_FIND_DATAA& x) { return !_stricmp(x.cFileName, a.cFileName); });
        if (same == l->all.end()) l->all.push_back(a);
        else if (!(a.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY)) *same = a;
    } while (FindNextFileW(mine, &w));
    FindClose(mine);
    if (l->all.empty()) {
        delete l;
        SetLastError(ERROR_FILE_NOT_FOUND);
        return INVALID_HANDLE_VALUE;
    }
    *static_cast<WIN32_FIND_DATAA*>(data) = l->all[0];
    l->next = 1;
    AcquireSRWLockExclusive(&g_lock);
    g_listings.push_back(l);
    ReleaseSRWLockExclusive(&g_lock);
    return l;
}

BOOL WINAPI hkFindNext(HANDLE h, LPWIN32_FIND_DATAA data) {
    AcquireSRWLockExclusive(&g_lock);
    const auto it = std::find(g_listings.begin(), g_listings.end(), h);
    if (it == g_listings.end()) {
        ReleaseSRWLockExclusive(&g_lock);
        return o_FindNext(h, data);
    }
    Listing& l = **it;
    const bool more = l.next < l.all.size();
    if (more) *data = l.all[l.next++];
    ReleaseSRWLockExclusive(&g_lock);
    if (!more) SetLastError(ERROR_NO_MORE_FILES);
    return more;
}

BOOL WINAPI hkFindClose(HANDLE h) {
    AcquireSRWLockExclusive(&g_lock);
    const auto it = std::find(g_listings.begin(), g_listings.end(), h);
    Listing* l = it == g_listings.end() ? nullptr : *it;
    if (l) g_listings.erase(it);
    ReleaseSRWLockExclusive(&g_lock);
    if (!l) return o_FindClose(h);
    delete l;
    return TRUE;
}

template <class T> void take(HookImport hook, const char* name, T& was, T to) {
    was = reinterpret_cast<T>(hook(name, reinterpret_cast<void*>(to)));
}

} // namespace

void install(const wchar_t* gameDir, const user_folder::Places& places, HookImport hook, bool trace, Log log) {
    g_trace = trace;
    g_log = log;
    g_root = places.data;
    scan(g_root, "", 0);
    std::sort(g_files.begin(), g_files.end());
    std::sort(g_dirs.begin(), g_dirs.end());
    g_changes = table_changes::read(gameDir, places.racers);
    log("added files: %u, changes to the racer table: %u", static_cast<unsigned>(g_files.size()), static_cast<unsigned>(g_changes.size()));
    if (g_files.empty() && g_changes.empty() && !trace) return;
    char dir[MAX_PATH * 2];
    if (narrow(gameDir, dir, sizeof dir))
        for (const char* c = dir; *c; c++) g_game += low(*c);
    take(hook, "CreateFileA", o_CreateFile, &hkCreateFile);
    take(hook, "GetFileAttributesA", o_GetFileAttributes, &hkGetFileAttributes);
    take(hook, "FindFirstFileExA", o_FindFirst, &hkFindFirst);
    take(hook, "FindNextFileA", o_FindNext, &hkFindNext);
    take(hook, "FindClose", o_FindClose, &hkFindClose);
    take(hook, "ReadFile", o_ReadFile, &hkReadFile);
    take(hook, "CloseHandle", o_CloseHandle, &hkCloseHandle);
    g_on = true;
}

void remove(HookImport hook) {
    if (!g_on) return;
    g_on = false;
    hook("CreateFileA", reinterpret_cast<void*>(o_CreateFile));
    hook("GetFileAttributesA", reinterpret_cast<void*>(o_GetFileAttributes));
    hook("FindFirstFileExA", reinterpret_cast<void*>(o_FindFirst));
    hook("ReadFile", reinterpret_cast<void*>(o_ReadFile));
    // FindNextFileA, FindClose and CloseHandle stay: the game may still hold something of ours.
}

} // namespace data_folder
