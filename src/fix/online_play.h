#pragma once
// Online play among players of Transformed Patch only, away from VAC. See online_play.cpp.

namespace online {

using Log = void (*)(const char*, ...);

// Works out in the background what this copy plays with (content_id.h), then lifts the block (block_online.h) once
// everything is in place, from update(). On any doubt online stays blocked. `gameDir` ends with a backslash.
void allow(Log log, const wchar_t* gameDir);

// Once a frame. True while the player is hosting, joining, in a lobby or racing online.
bool update(Log log);

}  // namespace online
