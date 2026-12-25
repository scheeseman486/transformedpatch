#pragma once

#include <span>
#include <string>
#include <vector>

namespace tl {

enum class Command {
    Ui,        // no command: the launcher window
    Default,   // Steam's install script: write the recommended profile if there's none
    Launch,    // --launch: write the configs and start the game, no window. --launch-unpatched: without the patch
    Licenses,  // --licenses
    Version,   // --version
    Report,    // --report: print the diagnostics report
};

struct Options {
    Command command = Command::Ui;
    bool unpatched = false;              // Launch: exactly as shipped
    std::wstring gameDir;                // --game-dir <dir> (development)
    std::wstring screenshot;             // --screenshot <file.bmp>: draw one frame to a file, exit
    std::wstring page;                   // --page <name>: open on this page (with --screenshot)
    int width = 0, height = 0;           // --size <w>x<h>: window size (with --screenshot)
    std::vector<std::wstring> gameArgs;  // everything else, passed through to the game
};

// `args` excludes the program name. `Default` is case-insensitive, as the old launcher's was.
Options parseOptions(std::span<const std::wstring> args);

} // namespace tl
