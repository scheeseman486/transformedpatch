#pragma once
// What the log and the report say about the system a launch happens on. All of it is read, nothing changed.

#include "core/compatibility.h"
#include "platform/paths.h"
#include "platform/win.h"

#include <string>

namespace tl {

std::string osVersion();  // "Windows 10.0 build 26300", and Wine's version

struct SteamState {
    bool started = false;    // Steam started the launcher, as this game
    std::string appId;     // SteamAppId as the launcher got it, or ""
};
const SteamState& steamState();
// The Steam client, with someone signed in, at this moment.
enum class SteamRunning { Unknown, No, Yes };
SteamRunning steamRunning();
std::string steamText();  // both, for the log and the report

// The program that started `process` (a real or pseudo handle), "explorer.exe", or "" if it's gone.
std::string parentOf(HANDLE process);
bool elevated();  // running as administrator
// Compatibility settings Windows has for a program (its Properties, Compatibility), "~ RUNASADMIN HIGHDPIAWARE", or "".
std::string compatibilityOf(const std::wstring& exe);
CompatibilityModes compatibilityModes(const Paths& paths);

// The first lines of the log: the system, how the launcher was started, and where it is.
void logSystem(const Paths& paths);
// Programs' files in this process that are neither Windows' nor in the game's folder, such as an overlay's. No folders.
void logOthers(const Paths& paths);
// Before a patched launch: the patch's files with their sizes, and DLLs beside the game that would load into it.
void logGameFolder(const Paths& paths);

} // namespace tl
