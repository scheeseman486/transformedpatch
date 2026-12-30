#pragma once
// Windows keeps its own notes of crashes, hangs and graphics drivers that stopped responding. This picks out those that
// have to do with the game, for the log and the report.
#include <string>
#include <string_view>

namespace tl {

struct EventNote {
    std::string time; // as Windows has it, UTC: "2026-12-29T15:17:05.1234567Z"
    std::string text; // "Launcher.exe crashed: c0000005 in d3d9.dll+0x1234", or "" if it's none of ours
};
// `xml`: one event, as Windows writes it out. `gameDir`: other programs have a Launcher.exe too. No folder goes into the text.
EventNote eventNote(std::string_view xml, std::string_view gameDir);

} // namespace tl
