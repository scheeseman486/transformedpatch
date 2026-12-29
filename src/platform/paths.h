#pragma once

#include <string>

namespace tl {

inline constexpr const wchar_t* kGameExeName = L"ASN_App_PcDx9_Final.exe";
// The patch's loader, relative to the game folder. The launcher adds it to the game's import list at launch.
inline constexpr const wchar_t* kPatchLoader = L"TransformedPatch\\TransformedPatch.dll";
inline constexpr const wchar_t* kPatchPlugin = L"TransformedPatch\\TransformedFix.asi";

struct Paths {
    std::wstring exeDir;   // where Launcher.exe is
    std::wstring gameDir;  // where the game exe is: normally the same folder
    std::wstring sartDir;  // Documents\SART, where the game keeps its configs

    std::wstring gameExe() const { return gameDir + L"\\" + kGameExeName; }
    // The runtime patch (Transformed Fix), if it's installed.
    std::wstring patchIni() const { return gameDir + L"\\TransformedFix.ini"; }
    std::wstring patchLog() const { return gameDir + L"\\TransformedFix.log"; }
    std::wstring patchPlugin() const { return gameDir + L"\\" + kPatchPlugin; }
    std::wstring patchLoader() const { return gameDir + L"\\" + kPatchLoader; }
    // FSR's and DLSS's files and the patch's helper that runs them (docs/TEMPORAL.md).
    std::wstring upscalersDir() const { return gameDir + L"\\upscalers"; }
    std::wstring settingsXml() const { return sartDir + L"\\settings.xml"; }
    std::wstring controllersXml() const { return sartDir + L"\\controllers.xml"; }
    std::wstring launcherIni() const { return sartDir + L"\\launcher.ini"; }
    std::wstring logFile() const { return sartDir + L"\\launcher.log"; }
    std::wstring artPack() const { return exeDir + L"\\LauncherArt.pak"; }
};

// `gameDirOverride` comes from --game-dir (development). TL_SART_DIR in the environment
// replaces Documents\SART, so tests never touch a real profile.
Paths findPaths(const std::wstring& gameDirOverride);

} // namespace tl
