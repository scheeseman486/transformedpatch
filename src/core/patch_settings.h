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
    bool wheelBlur = true;  // spinning wheels and treads; the game's motion blur is GameSettings::motionBlur
    bool splitScreenDetail = true;
    int splitScreenLayout = 0;  // two players; 0: one above the other, 1: side by side
    bool fixTrackDecals = true;  // marks on the track wait for their lap
    bool dpiAware = true;
    bool hdr = false;  // its brightness levels are set in the game
    int hdrOutput = 0;  // see HdrOutput
    bool buttonIcons = true;  // the game's prompts follow Player 1's pad; off: always Xbox
    int skipIntro = 1;  // logos, licence screen and opening movie: 0 as the game has it, 1 a button skips them, 2 none of it
    bool steamInput = false;    // controllers through Steam Input's actions, where they're on a layout of ours
    int gyro = 0;               // the motion sensors, through steamInput: 0 unused, 1 a flick is a stunt, 2 tilting steers too
    int upscaler = 0;    // anti-aliasing in place of the game's FXAA: 0 none, 1 FSR, 2 DLSS (3: a copy, for tests)
    int fsrVersion = 3;   // 3: FSR 3.1, any card; 4: FSR 4, some Radeons
    int dlssPreset = 11;  // DLSS's model, as its library counts them: see dlssPresetFromName. 11 is K
    int upscaling = 0;    // how much smaller than the screen FSR and DLSS get the scene: see upscalingFromName

    bool nativeSteamInput() const { return enabled && steamInput; }

    friend bool operator==(const PatchSettings&, const PatchSettings&) = default;
};

// [Startup] SkipIntro: Off (0), Allow (1) or Auto (2). Any case. -1 for anything else.
int skipIntroFromName(std::string_view name);
std::string_view skipIntroName(int skip);  // "Off" for anything else

// [HDR] Output: how the picture goes to the screen. Auto, HDR10 or scRGB. Any case. -1 for anything else.
enum HdrOutput { kHdrAuto, kHdr10, kScrgb };
int hdrOutputFromName(std::string_view name);
std::string_view hdrOutputName(int output);  // "Auto" for anything else
// What Auto comes to. On Windows HDR10 was washed out in fullscreen, on an Nvidia card (docs/HDR.md §8).
constexpr int bestHdrOutput(bool wine) { return wine ? kHdr10 : kScrgb; }
constexpr int hdrOutputUsed(int output, bool wine) { return output == kHdr10 || output == kScrgb ? output : bestHdrOutput(wine); }

// [Input] Gyro: Off (0), Stunts (1) or Steering (2). Any case. -1 for anything else.
int gyroFromName(std::string_view name);
std::string_view gyroName(int gyro);  // "Off" for anything else

// [Graphics] DlssPreset: one of DLSS's models by its letter, J, K, L or M (10 to 13, as its library counts
// them), or Auto (0) for Nvidia's own choice. Any case. -1 for anything else.
int dlssPresetFromName(std::string_view name);
std::string_view dlssPresetName(int preset);  // "K", or "Auto"

// [Graphics] Upscaling: Off (0), Quality (1), Balanced (2) or Performance (3). Any case. -1 for anything else.
int upscalingFromName(std::string_view name);
std::string_view upscalingName(int upscaling);  // "Off" for anything else
// The share of the screen's width and height the scene is drawn at, as AMD and Nvidia have it for each of their own.
// 1 unless FSR or DLSS is on. Below 1, renderScale has no effect.
float upscalingShare(const PatchSettings& p);
// A width or height at that share. Even, since the game draws some of the scene at half of it.
int drawnSize(int full, float share);

// The launcher's one Anti-aliasing choice over the game's own option (`fxaa`) and the patch's upscaler: 0 Off, 1 FXAA,
// 2 FSR, 3 DLSS.
enum Antialiasing { kAaOff, kAaFxaa, kAaFsr, kAaDlss };
int antialiasing(bool fxaa, const PatchSettings& p);
// FSR and DLSS leave FXAA on under them: the fix falls back to the game's own if they can't run.
void chooseAntialiasing(int choice, bool& fxaa, PatchSettings& p);

PatchSettings readPatchSettings(std::string_view iniText);

// `iniText` with the values that differ between `was` and `now` replaced or added.
std::string updatePatchSettings(std::string_view iniText, const PatchSettings& was, const PatchSettings& now);

// [Patch] Version: the version that last set the game folder up, "0.7.0". "" up to 0.6, which wrote none.
std::string patchVersion(std::string_view iniText);
// "0.6" is older than "0.7.0"; "" is older than any.
bool olderVersion(std::string_view a, std::string_view b);
// This version's file, `fresh`, with every value of an older one's, also those it doesn't know. Not its version.
std::string renewPatchIni(std::string_view old, std::string_view fresh);

// Sets one key, keeping every other line. Names match without case, as Windows does.
std::string setIniValue(std::string_view text, std::string_view section, std::string_view key, std::string_view value);

} // namespace tl
