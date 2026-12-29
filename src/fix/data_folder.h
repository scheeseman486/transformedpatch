#pragma once
// The patch's own data folder (user_folder.h) mirrors the game's Data. A file there opens in place of the game's
// own, or adds to them, and the racers that are on are switched on in memory (table_changes.h). So nothing the patch adds
// changes the game's files (docs/PLAN.md §9).

#include "user_folder.h"

#include <windows.h>
#include <string>

namespace data_folder {

using Log = void (*)(const char*, ...);
using HookImport = void* (*)(const char* name, void* to);

// Lists the folder and, if there's anything to add or change, puts itself between the game and its file functions. `gameDir` ends with a
// backslash. `trace` logs every file the game asks for.
void install(const wchar_t* gameDir, const user_folder::Places& places, HookImport hook, bool trace, Log log);
// Gives the game its own file functions back, before it has read anything.
void remove(HookImport hook);

// For our own plugins in the game: where a file of the game's Data is. `name` is relative to Data.
inline std::wstring find(const std::wstring& name) {
    const std::wstring ours = user_folder::find(L"").data + name;
    const DWORD a = GetFileAttributesW(ours.c_str());
    return a != INVALID_FILE_ATTRIBUTES && !(a & FILE_ATTRIBUTE_DIRECTORY) ? ours : L"Data\\" + name;
}

} // namespace data_folder
