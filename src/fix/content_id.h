#pragma once
// What this copy of the game plays with, as one number: players race online only with others whose number is the same.
// Used by the fix for its lobbies and by the launcher to show the same code.

#include "fix/user_folder.h"

#include <string>

namespace content_id {

struct Result {
    unsigned id = 0;
    std::string parts; // what went into it, for the log
    bool ok = false;   // false: something couldn't be read
};

// `gameDir` ends with a backslash; `places` has the patch's own files. Reads files, so it takes a moment: not for the game's own thread.
//
// Counted: the game's data tables (Data\GameData.*, which hold the racers and their handling) with the added racers that
// are on (table_changes.h), loose files that replace or add to them, every added track with all its files, and the
// plugins. Loose files are the game's Data and the patch's own (data_folder.h).
// Not counted: racers' models and textures. They only change looks, and an import differs a little between discs.
Result compute(const std::wstring& gameDir, const user_folder::Places& places);

// The code players compare, and the fix's lobby tag: "tp1-4f35bb32". The game has room for 15 characters.
std::string code(const Result& r);

} // namespace content_id
