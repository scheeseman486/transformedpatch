#pragma once
// The launcher window (docs/PLAN.md §3, app/ and ui/): SDL window and renderer, the
// event loop, input modes, and carrying out what the screens ask for.

#include "app/profile.h"
#include "core/options.h"

namespace tl::ui {

// Runs until the user quits or the game starts. Returns the process exit code.
int runUi(Profile& profile, const Options& opts);

} // namespace tl::ui
