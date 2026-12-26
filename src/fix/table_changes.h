#pragma once
// Which added racers are on, as bytes changed in the game's racer table (inside Data\GameData.M00). The launcher works
// them out and writes them to TransformedPatch\racers.ini; the fix changes them in memory as the game reads the file,
// which stays as shipped. Used by both, and by the online match code (content_id.h).

#include <cstdint>
#include <string>
#include <vector>

namespace table_changes {

inline constexpr wchar_t kFile[] = L"TransformedPatch\\racers.ini";  // relative to the game's folder
inline constexpr wchar_t kArchive[] = L"Data\\GameData.M00";

struct Change {
    std::uint32_t at;
    std::uint8_t was, now;
    friend bool operator==(const Change&, const Change&) = default;
};

// The changes to make now; none if any of the bytes in the archive isn't the one expected (another version of the
// game's files), so it's all of them or nothing. `gameDir` ends with a backslash.
std::vector<Change> read(const std::wstring& gameDir);

// Makes those that fall in `n` bytes read from `from` on.
void apply(const std::vector<Change>& all, std::uint64_t from, void* bytes, std::size_t n);

}  // namespace table_changes
