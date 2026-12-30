#pragma once
#include <string>
#include <vector>

namespace tl {

// Windows' own notes of the last two weeks about the game, the launcher and the graphics driver (core/event_note.h), newest
// first, with the local time. Only reads them. Takes a moment: not for the main thread.
std::vector<std::string> windowsNotes(const std::wstring& gameDir);

} // namespace tl
