#pragma once

#include <string>

namespace tl::log {

// Starts Documents\SART\launcher.log, keeping the previous run's as launcher.prev.log.
void open(const std::wstring& path);
// One line, stamped with milliseconds since the process started.
void write(const char* fmt, ...) __attribute__((format(printf, 1, 2)));
// Milliseconds since the process was created (so it includes Windows' or Wine's start-up).
double sinceStartMs();

} // namespace tl::log
