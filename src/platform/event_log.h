#pragma once
#include <string>
#include <vector>

namespace tl {

// Windows' own notes of the last two weeks about the game, the launcher and the graphics driver (core/event_note.h), newest
// first, with the local time. Only reads them. Takes a moment: not for the main thread.
// To be deleted before 0.8, with core/event_note.*: CMakeLists.txt has the list, and stops the build then.
std::vector<std::string> windowsNotes(const std::wstring& gameDir);

} // namespace tl
