#pragma once

#include <string>

namespace tl::log {

// Starts launcher.log, keeping the previous run's as launcher.prev.log. False if it can't be written there.
bool open(const std::wstring& path);
// One line, stamped with milliseconds since the process started.
void write(const char* fmt, ...) __attribute__((format(printf, 1, 2)));
// The same from a crash, when another line may be half written and never end: doesn't wait for it for long.
void writeNow(const char* fmt, ...) __attribute__((format(printf, 1, 2)));
// Milliseconds since the process was created (so it includes Windows' or Wine's start-up).
double sinceStartMs();

} // namespace tl::log
