#pragma once

#include "fix/user_folder.h"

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

    // The player's own files (fix/user_folder.h). They are in userDir() once the older versions' have been moved there
    // (app/user_files.h). Asked of the disk every time, since that happens while the window is open.
    std::wstring userDir() const { return sartDir + L"\\TransformedPatch\\"; }
    bool inDocuments() const;
    user_folder::Places places() const;
    std::wstring launcherIni() const { return (inDocuments() ? userDir() : sartDir + L"\\") + L"launcher.ini"; }
    std::wstring patchIni() const { return places().ini; }
    std::wstring patchLog() const { return places().logs + L"TransformedFix.log"; }
    // The launcher's own logs go there from the start.
    std::wstring logsDir() const { return userDir() + L"logs\\"; }

    std::wstring gameExe() const { return gameDir + L"\\" + kGameExeName; }
    // The runtime patch (Transformed Fix), if it's installed.
    std::wstring patchPlugin() const { return gameDir + L"\\" + kPatchPlugin; }
    std::wstring patchLoader() const { return gameDir + L"\\" + kPatchLoader; }
    // FSR's and DLSS's files and the patch's helper that runs them (docs/TEMPORAL.md).
    std::wstring upscalersDir() const { return gameDir + L"\\upscalers"; }
    std::wstring settingsXml() const { return sartDir + L"\\settings.xml"; }
    std::wstring controllersXml() const { return sartDir + L"\\controllers.xml"; }
    std::wstring artPack() const { return exeDir + L"\\LauncherArt.pak"; }
};

// In userDir() while files are being moved there: until it's gone, the old places count.
inline constexpr const wchar_t* kUnfinishedMove = L"unfinished-move.txt";

// `gameDirOverride` comes from --game-dir (development). TL_SART_DIR in the environment
// replaces Documents\SART, so tests never touch a real profile.
Paths findPaths(const std::wstring& gameDirOverride);

} // namespace tl
