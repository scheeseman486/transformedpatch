#pragma once
// Hatsune Miku as an extra racer (docs/PLAN.md §6, Racers): two mods from GameBanana, made to
// replace Danica Patrick, turned into a racer of her own. She takes the entry of Charmy Bee,
// a racer the PC game lists but has no files for; src/gridext/miku.h does the rest in memory.
//
// The mods are downloaded to the player's PC and converted there. Their licence (CC BY-NC-ND
// 4.0) allows no changed copies to be passed on, so nothing of them is in the launcher.

#include "platform/download.h"
#include "racers/bytes.h"

#include <functional>
#include <string>
#include <vector>

namespace tl::racers {

// https://gamebanana.com/mods/533965 and https://gamebanana.com/sounds/82550
extern const DownloadSpec kMikuModel, kMikuVoice;

struct MikuFile {
    std::wstring path;  // in the patch's Data folder, lower case
    std::wstring from;  // the staged file
};

// Unpacks and converts both downloads into `staging`, and lists what goes where. `step` gets
// 0..1 and returns false to stop. "" on success or when stopped, else a short message.
std::string convertMiku(const std::wstring& gameDir, const std::wstring& model, const std::wstring& voice,
                        const std::wstring& staging, std::vector<MikuFile>& files,
                        const std::function<bool(float)>& step);

// Files that tell she's installed, in the patch's Data folder.
std::vector<std::wstring> mikuInstalledFiles();

// The parts, for the tests.
Bytes mikuPackage(const u8* cpu, std::size_t n);      // a .cpu.spc under her name
bool mikuVoiceBank(const Bytes& danica, Bytes& out);  // her voice bank from Danica Patrick's

} // namespace tl::racers
