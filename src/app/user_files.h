#pragma once
// The player's own files are in Documents\SART\TransformedPatch (fix/user_folder.h). Up to 0.7.2 they were in the game's
// folder and in Documents\SART. This moves them, once:
//
// - Everything is copied and compared first, with a note in the new folder that says it isn't finished (kUnfinishedMove).
//   Until that note is gone the old places count, so a move that's cut off or fails changes nothing, and the next start
//   does it again.
// - Then the note goes, and from there on only the new folder counts. The old files are deleted. What's still found in the
//   old places after that is from an older version put back in between: racers' files that are missing are taken over,
//   the rest is deleted.

#include "platform/paths.h"

namespace tl {

// For a worker thread, after racers::moveOldRacers. Also makes the folder for a new install. True if the files are in
// Documents now; false if that folder can't be used, and then they stay where they were. Says so in the log.
bool moveUserFiles(const Paths& paths);

} // namespace tl
