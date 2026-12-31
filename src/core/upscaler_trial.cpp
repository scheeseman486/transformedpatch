#include "core/upscaler_trial.h"

#include "core/ini.h"

#include <cstdlib>

namespace tl {

std::string trialText(const UpscalerTrial& t) {
    return "; FSR or DLSS was starting. The patch deletes this once it works, the launcher once you've been told.\r\n[Trial]\r\nHung=" + std::to_string(t.hung) +
           "\r\nUpscaler=" + std::to_string(t.upscaler) + "\r\nFsrVersion=" + std::to_string(t.fsrVersion) + "\r\nRan=" + t.ran + "\r\nWhen=" + t.when + "\r\n";
}

std::optional<UpscalerTrial> readTrial(std::string_view text) {
    Ini ini;
    ini.parse(text);
    UpscalerTrial t;
    t.upscaler = std::atoi(ini.get("Trial", "Upscaler").value_or("0").c_str());
    if (t.upscaler < 1 || t.upscaler > 3)
        return std::nullopt;
    t.hung = ini.get("Trial", "Hung").value_or("0") == "1";
    t.fsrVersion = ini.get("Trial", "FsrVersion").value_or("3") == "4" ? 4 : 3;
    t.ran = ini.get("Trial", "Ran").value_or("").substr(0, 40);
    t.when = ini.get("Trial", "When").value_or("");
    return t;
}

bool stillChosen(const UpscalerTrial& t, const PatchSettings& p) {
    return p.upscaler == t.upscaler && (p.upscaler != 1 || p.fsrVersion == t.fsrVersion);
}

std::string upscalerName(int upscaler, int fsrVersion) {
    return upscaler == 1 ? fsrVersion == 4 ? "FSR 4" : "FSR 3.1" : upscaler == 2 ? "DLSS" : upscaler == 3 ? "The copying test" : "None";
}

std::string trialSaid(const UpscalerTrial& t) {
    const std::string name = t.ran.empty() ? upscalerName(t.upscaler, t.fsrVersion) : t.ran;
    return t.hung ? name + " stopped working in the last game" : "The last game ended while " + name + " was starting";
}

bool wasFsr4(const UpscalerTrial& t) {
    return t.ran.empty() ? t.upscaler == 1 && t.fsrVersion == 4 : t.ran.starts_with("FSR 4");
}

bool offersFsr4(std::string_view card) {
    const auto digit = [&](std::size_t i) { return i < card.size() && card[i] >= '0' && card[i] <= '9'; };
    for (std::size_t at = card.find("RX"); at != std::string_view::npos; at = card.find("RX", at + 1)) {
        const std::size_t n = at + 2 + (at + 2 < card.size() && card[at + 2] == ' ');
        if (digit(n) && digit(n + 1) && digit(n + 2) && digit(n + 3) && !digit(n + 4))
            return card[n] == '6' || card[n] == '7' || card[n] == '9';
    }
    return false;
}

} // namespace tl
