#pragma once
// TransformedFix.ini, beside the game exe: the runtime patch's settings. The patch owns the
// file and people edit it by hand, so only changed values are touched; comments stay.

#include <string>
#include <string_view>

namespace tl {

struct PatchSettings {
    // As the patch reads them when a key is missing.
    bool enabled = true;
    bool online = false;     // among players of the patch only; off: no online play
    int frameRate = 60;      // 0: no limit
    float renderScale = 1;   // 1 to 4
    int anisotropic = 16;    // 0: as the game sets it
    int shadowMapSize = 2048;
    int shadowDistance = 600;  // 0: as each track sets it (about 200)
    float detailDistance = 0;  // 0: always the most detailed models; 1: the game's own distances
    bool smoothShadows = true;
    bool smoothOcclusion = true;
    bool splitScreenDetail = true;
    int splitScreenLayout = 0;  // two players; 0: one above the other, 1: side by side
    bool fixTrackDecals = true;  // marks on the track wait for their lap
    bool dpiAware = true;
    bool hdr = false;  // its brightness levels are set in the game
    bool buttonIcons = true;  // the game's prompts follow Player 1's pad; off: always Xbox

    friend bool operator==(const PatchSettings&, const PatchSettings&) = default;
};

PatchSettings readPatchSettings(std::string_view iniText);

// `iniText` with the values that differ between `was` and `now` replaced or added.
std::string updatePatchSettings(std::string_view iniText, const PatchSettings& was, const PatchSettings& now);

// Sets one key, keeping every other line. Names match without case, as Windows does.
std::string setIniValue(std::string_view text, std::string_view section, std::string_view key, std::string_view value);

} // namespace tl
