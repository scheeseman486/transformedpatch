#pragma once

#include "platform/paths.h"

#include <string>
#include <utility>
#include <vector>

namespace tl {

// Starts the game with its folder as the working directory and returns at once: the
// launcher never waits for it (docs/PLAN.md §3). `env` is added to the inherited
// environment. A non-empty `listedDll` (a path relative to the game folder) is added to the
// game's import list in its memory before it runs, so Windows' loader loads it with the
// game's own DLLs; the exe on disk is never changed. On failure, `error` says why.
bool startGame(const Paths& paths, const std::vector<std::wstring>& args,
               const std::vector<std::pair<std::wstring, std::wstring>>& env, const std::wstring& listedDll,
               std::string& error);

// After the launcher's window is gone: waits up to `ms` for the game started above and
// logs whether it's still running. A game that quits that soon gets its exit code in the
// log, which tells a crash from a quit. Returns at once if no game was started.
void watchGame(unsigned ms);

// Opens a folder in the file manager: the host's under Wine (through winebrowser),
// Explorer on Windows.
void openFolder(const std::wstring& folder);
// Opens a web page in the browser, likewise.
void openPage(const std::wstring& url);

} // namespace tl
