#pragma once
// The patch's own data folder: TransformedPatch\Data mirrors the game's Data. A file there opens in place of the game's
// own, or adds to them, and the racers that are on are switched on in memory (table_changes.h). So nothing the patch adds
// changes the game's files (docs/PLAN.md §9).

#include <windows.h>
#include <string>

namespace data_folder {

inline constexpr wchar_t kFolder[] = L"TransformedPatch\\Data\\"; // relative to the game's folder

using Log = void (*)(const char*, ...);
using HookImport = void* (*)(const char* name, void* to);

// Lists the folder and, if there's anything to add or change, puts itself between the game and its file functions. `gameDir` ends with a
// backslash. `trace` logs every file the game asks for.
void install(const wchar_t* gameDir, HookImport hook, bool trace, Log log);
// Gives the game its own file functions back, before it has read anything.
void remove(HookImport hook);

// For our own plugins: where a file of the game's Data is, relative to the game's folder. `name` is relative to Data.
inline std::wstring find(const std::wstring& name) {
    const std::wstring ours = kFolder + name;
    const DWORD a = GetFileAttributesW(ours.c_str());
    return a != INVALID_FILE_ATTRIBUTES && !(a & FILE_ATTRIBUTE_DIRECTORY) ? ours : L"Data\\" + name;
}

} // namespace data_folder
