#pragma once
// Where the player's own files are: settings, logs and the added racers. That's Documents\SART\TransformedPatch, which the
// launcher finds and names to the game in an environment variable: the patch reads its files while the game's DLLs are being
// loaded, when Windows mustn't be asked for Documents. Without the variable they are in the game's folder, as up to 0.7.2:
// a folder in Documents that can't be used, or a game that the launcher didn't start.
// The patch's programs stay in the game's folder. Folders here end with a backslash, given and returned.

#include <windows.h>
#include <stdio.h>
#include <string>

namespace user_folder {

inline constexpr wchar_t kVariable[] = L"TransformedUserFolder";
inline constexpr wchar_t kIni[] = L"TransformedFix.ini";
inline constexpr wchar_t kTrial[] = L"upscaler-start.txt";

struct Places {
    std::wstring ini;     // the patch's settings
    std::wstring oldIni;  // as they were before the last update
    std::wstring racers;  // which added racers are on (table_changes.h)
    std::wstring data;    // folder that mirrors the game's Data (data_folder.h)
    std::wstring logs;    // folder
    std::wstring trial;   // there while FSR or DLSS starts, and after a start that failed (core/upscaler_trial.h)
};

inline Places inDocuments(const std::wstring& user) {
    return {user + kIni, user + L"TransformedFix.old.ini", user + L"racers.ini", user + L"Data\\", user + L"logs\\", user + kTrial};
}
inline Places inGameFolder(const std::wstring& game) {
    const std::wstring patch = game + L"TransformedPatch\\";
    return {game + kIni, patch + L"TransformedFix.old.ini", patch + L"racers.ini", patch + L"Data\\", game, patch + kTrial};
}

// For the game's own process: the folder the launcher named, or "".
inline std::wstring named() {
    wchar_t path[MAX_PATH * 2];
    const DWORD n = GetEnvironmentVariableW(kVariable, path, MAX_PATH * 2);
    return n && n < MAX_PATH * 2 ? std::wstring(path) : L"";
}
inline Places find(const std::wstring& game) {
    const std::wstring user = named();
    return user.empty() ? inGameFolder(game) : inDocuments(user);
}

// Starts a log, `name` without ".log", and keeps the previous run's as NAME.prev.log.
inline FILE* openLog(const std::wstring& folder, const wchar_t* name) {
    const std::wstring path = folder + name;
    MoveFileExW((path + L".log").c_str(), (path + L".prev.log").c_str(), MOVEFILE_REPLACE_EXISTING);
    return _wfopen((path + L".log").c_str(), L"w");
}

} // namespace user_folder
