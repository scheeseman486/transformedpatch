#include "core/patch_settings.h"

#include <algorithm>
#include <charconv>
#include <cmath>
#include <cstdio>
#include <optional>

namespace tl {

namespace {

std::string_view trim(std::string_view s) {
    const auto first = s.find_first_not_of(" \t\r\n");
    if (first == std::string_view::npos)
        return {};
    return s.substr(first, s.find_last_not_of(" \t\r\n") - first + 1);
}

bool same(std::string_view a, std::string_view b) {
    const auto low = [](char c) { return c >= 'A' && c <= 'Z' ? static_cast<char>(c + 32) : c; };
    return std::equal(a.begin(), a.end(), b.begin(), b.end(), [&](char x, char y) { return low(x) == low(y); });
}

// Where a key's value is, and where a new key of that section would go.
struct Spot {
    bool section = false;
    std::size_t insert = 0;
    std::optional<std::pair<std::size_t, std::size_t>> value;  // start, length
};

Spot locate(std::string_view text, std::string_view section, std::string_view key) {
    Spot spot;
    bool inside = false;
    for (std::size_t pos = 0; pos < text.size();) {
        const std::size_t end = std::min(text.find('\n', pos), text.size());
        const std::size_t next = std::min(end + 1, text.size());
        const std::string_view line = trim(text.substr(pos, end - pos));
        if (line.size() >= 2 && line.front() == '[' && line.back() == ']') {
            if (spot.section)
                break;  // like Windows, only the first section of that name counts
            inside = same(trim(line.substr(1, line.size() - 2)), section);
            if (inside) {
                spot.section = true;
                spot.insert = next;
            }
        } else if (inside && !line.empty()) {
            spot.insert = next;
            const auto eq = line.find('=');
            if (line.front() != ';' && eq != std::string_view::npos && same(trim(line.substr(0, eq)), key)) {
                const std::string_view v = trim(line.substr(eq + 1));
                const std::size_t at = v.empty() ? static_cast<std::size_t>(line.data() - text.data()) + eq + 1
                                                 : static_cast<std::size_t>(v.data() - text.data());
                spot.value = {at, v.size()};
                return spot;
            }
        }
        pos = next;
    }
    return spot;
}

std::optional<std::string_view> value(std::string_view text, std::string_view section, std::string_view key) {
    const Spot spot = locate(text, section, key);
    if (!spot.value)
        return std::nullopt;
    return text.substr(spot.value->first, spot.value->second);
}

std::optional<float> number(std::string_view text, std::string_view section, std::string_view key) {
    const auto found = value(text, section, key);
    if (!found)
        return std::nullopt;
    const std::string_view v = *found;
    float f = 0;
    if (std::from_chars(v.data(), v.data() + v.size(), f).ec != std::errc())
        return std::nullopt;
    return f;
}

std::string shortNumber(float v) {
    char buf[32];
    std::snprintf(buf, sizeof buf, "%g", static_cast<double>(v));
    return buf;
}

constexpr std::string_view kSkipIntro[] = {"Off", "Allow", "Auto"};
constexpr std::string_view kHdrOutput[] = {"Auto", "HDR10", "scRGB"};
constexpr std::string_view kGyro[] = {"Off", "Stunts", "Steering"};

} // namespace

int gyroFromName(std::string_view name) {
    for (int i = 0; i < 3; ++i)
        if (same(trim(name), kGyro[i]))
            return i;
    return -1;
}

int skipIntroFromName(std::string_view name) {
    for (int i = 0; i < 3; ++i)
        if (same(trim(name), kSkipIntro[i]))
            return i;
    return -1;
}

std::string_view gyroName(int gyro) { return kGyro[gyro >= 0 && gyro < 3 ? gyro : 0]; }
std::string_view skipIntroName(int skip) { return kSkipIntro[skip >= 0 && skip < 3 ? skip : 0]; }

int hdrOutputFromName(std::string_view name) {
    for (int i = 0; i < 3; ++i)
        if (same(trim(name), kHdrOutput[i]))
            return i;
    return -1;
}

std::string_view hdrOutputName(int output) { return kHdrOutput[output >= 0 && output < 3 ? output : 0]; }

int dlssPresetFromName(std::string_view name) {
    name = trim(name);
    if (same(name, "Auto"))
        return 0;
    if (name.size() == 1) {
        const char c = static_cast<char>(name[0] & ~0x20);  // upper case
        if (c >= 'J' && c <= 'M')
            return 10 + (c - 'J');
    }
    return -1;
}

std::string_view dlssPresetName(int preset) {
    static const char* const kLetters[] = {"J", "K", "L", "M"};
    return preset >= 10 && preset <= 13 ? kLetters[preset - 10] : "Auto";
}

constexpr std::string_view kUpscaling[] = {"Off", "Quality", "Balanced", "Performance"};

int upscalingFromName(std::string_view name) {
    for (int i = 0; i < 4; ++i)
        if (same(trim(name), kUpscaling[i]))
            return i;
    return -1;
}

std::string_view upscalingName(int upscaling) { return kUpscaling[upscaling >= 0 && upscaling < 4 ? upscaling : 0]; }

float upscalingShare(const PatchSettings& p) {
    if (!p.upscaler || p.upscaling < 1 || p.upscaling > 3)
        return 1;
    static constexpr float kFsr[] = {1 / 1.5f, 1 / 1.7f, 0.5f}, kDlss[] = {2 / 3.f, 0.58f, 0.5f};
    return (p.upscaler == 2 ? kDlss : kFsr)[p.upscaling - 1];
}

int drawnSize(int full, float share) {
    return share < 1 ? std::max(2 * static_cast<int>(std::lround(static_cast<float>(full) * share / 2)), 2) : full;
}

int antialiasing(bool fxaa, const PatchSettings& p) {
    if (p.upscaler == 1) return kAaFsr;
    if (p.upscaler == 2) return kAaDlss;
    return fxaa ? kAaFxaa : kAaOff;
}

void chooseAntialiasing(int choice, bool& fxaa, PatchSettings& p) {
    if (choice == kAaFsr || choice == kAaDlss) {
        p.upscaler = choice == kAaFsr ? 1 : 2;
        fxaa = true;
        return;
    }
    fxaa = choice == kAaFxaa;
    p.upscaler = 0;
}

std::string patchVersion(std::string_view text) { return std::string(value(text, "Patch", "Version").value_or("")); }

bool olderVersion(std::string_view a, std::string_view b) {
    const auto part = [](std::string_view& s) {
        int n = 0;
        const auto r = std::from_chars(s.data(), s.data() + s.size(), n);
        s.remove_prefix(static_cast<std::size_t>(r.ptr - s.data()));
        if (!s.empty())
            s.remove_prefix(1);  // the dot
        return n;
    };
    for (int i = 0; i < 4; ++i)
        if (const int x = part(a), y = part(b); x != y)
            return x < y;
    return false;
}

std::string renewPatchIni(std::string_view old, std::string_view fresh) {
    std::string out(fresh), section;
    for (std::size_t pos = 0; pos < old.size();) {
        const std::size_t end = std::min(old.find('\n', pos), old.size());
        const std::string_view line = trim(old.substr(pos, end - pos));
        pos = end + 1;
        if (line.size() >= 2 && line.front() == '[' && line.back() == ']') {
            section = trim(line.substr(1, line.size() - 2));
            continue;
        }
        const auto eq = line.find('=');
        if (section.empty() || line.empty() || line.front() == ';' || eq == std::string_view::npos)
            continue;
        const std::string_view key = trim(line.substr(0, eq));
        // As Windows reads it: the first one of a name counts.
        if (const auto v = value(old, section, key); v && !(same(section, "Patch") && same(key, "Version")))
            out = setIniValue(out, section, key, *v);
    }
    return out;
}

std::string setIniValue(std::string_view text, std::string_view section, std::string_view key, std::string_view value) {
    std::string out(text);
    const Spot spot = locate(text, section, key);
    if (spot.value) {
        out.replace(spot.value->first, spot.value->second, value);
        return out;
    }
    const std::string nl = text.find("\r\n") != std::string_view::npos || text.empty() ? "\r\n" : "\n";
    std::string add;
    const std::size_t at = spot.section ? spot.insert : out.size();
    if (at > 0 && out[at - 1] != '\n')
        add += nl;
    if (!spot.section)
        add += (out.empty() ? "" : nl) + "[" + std::string(section) + "]" + nl;
    add += std::string(key) + "=" + std::string(value) + nl;
    out.insert(at, add);
    return out;
}

PatchSettings readPatchSettings(std::string_view text) {
    PatchSettings s;
    const auto flag = [&](std::string_view section, std::string_view key, bool& v) {
        if (const auto n = number(text, section, key))
            v = static_cast<int>(std::clamp(*n, -1e6f, 1e6f)) != 0;
    };
    const auto whole = [&](std::string_view section, std::string_view key, int& v, int lo, int hi) {
        if (const auto n = number(text, section, key))
            v = static_cast<int>(std::clamp(*n, static_cast<float>(lo), static_cast<float>(hi)));
    };
    flag("Patch", "Enabled", s.enabled);
    if (const auto n = number(text, "Online", "Enabled"))
        s.online = *n == 1;  // as the patch reads it: anything else is off
    whole("Display", "FrameRate", s.frameRate, 0, 1000);
    if (s.frameRate)
        s.frameRate = std::max(s.frameRate, 30);
    flag("Display", "DpiAware", s.dpiAware);
    flag("Display", "ButtonIcons", s.buttonIcons);
    if (const auto v = value(text, "Startup", "SkipIntro"); v && skipIntroFromName(*v) >= 0)
        s.skipIntro = skipIntroFromName(*v);  // anything else: Allow, as the patch does
    flag("Input", "SteamInput", s.steamInput);
    if (const auto v = value(text, "Input", "Gyro"))
        s.gyro = std::max(gyroFromName(*v), 0);
    if (const auto n = number(text, "HDR", "Enabled"))
        s.hdr = *n == 1;  // likewise
    if (const auto v = value(text, "HDR", "Output"))
        s.hdrOutput = std::max(hdrOutputFromName(*v), 0);
    s.renderScale = std::clamp(number(text, "Graphics", "RenderScale").value_or(s.renderScale), 1.0f, 4.0f);
    whole("Graphics", "AnisotropicFiltering", s.anisotropic, 0, 16);
    whole("Graphics", "ShadowMapSize", s.shadowMapSize, 1024, 4096);
    whole("Graphics", "ShadowDistance", s.shadowDistance, 0, 2000);
    s.detailDistance = std::max(0.0f, number(text, "Graphics", "DetailDistance").value_or(s.detailDistance));
    flag("Graphics", "SmoothShadows", s.smoothShadows);
    flag("Graphics", "SmoothOcclusion", s.smoothOcclusion);
    flag("Graphics", "WheelBlur", s.wheelBlur);
    flag("Graphics", "SplitScreenHighDetail", s.splitScreenDetail);
    whole("Graphics", "SplitScreenLayout", s.splitScreenLayout, 0, 1);
    flag("Graphics", "FixTrackDecals", s.fixTrackDecals);
    whole("Graphics", "Upscaler", s.upscaler, 0, 3);
    whole("Graphics", "FsrVersion", s.fsrVersion, 3, 4);
    if (const auto v = value(text, "Graphics", "DlssPreset"); v && dlssPresetFromName(*v) >= 0)
        s.dlssPreset = dlssPresetFromName(*v);  // anything else: K, as the patch does
    if (const auto v = value(text, "Graphics", "Upscaling"))
        s.upscaling = std::max(upscalingFromName(*v), 0);
    return s;
}

std::string updatePatchSettings(std::string_view text, const PatchSettings& was, const PatchSettings& now) {
    std::string out(text);
    const auto put = [&](std::string_view section, std::string_view key, float a, float b) {
        if (a != b)
            out = setIniValue(out, section, key, shortNumber(b));
    };
    const auto n = [](auto v) { return static_cast<float>(v); };
    put("Patch", "Enabled", n(was.enabled), n(now.enabled));
    put("Online", "Enabled", n(was.online), n(now.online));
    put("Display", "FrameRate", n(was.frameRate), n(now.frameRate));
    put("Display", "DpiAware", n(was.dpiAware), n(now.dpiAware));
    put("Display", "ButtonIcons", n(was.buttonIcons), n(now.buttonIcons));
    if (was.skipIntro != now.skipIntro)
        out = setIniValue(out, "Startup", "SkipIntro", skipIntroName(now.skipIntro));
    put("Input", "SteamInput", n(was.steamInput), n(now.steamInput));
    if (was.gyro != now.gyro)
        out = setIniValue(out, "Input", "Gyro", gyroName(now.gyro));
    put("HDR", "Enabled", n(was.hdr), n(now.hdr));
    if (was.hdrOutput != now.hdrOutput)
        out = setIniValue(out, "HDR", "Output", hdrOutputName(now.hdrOutput));
    put("Graphics", "RenderScale", was.renderScale, now.renderScale);
    put("Graphics", "AnisotropicFiltering", n(was.anisotropic), n(now.anisotropic));
    put("Graphics", "ShadowMapSize", n(was.shadowMapSize), n(now.shadowMapSize));
    put("Graphics", "ShadowDistance", n(was.shadowDistance), n(now.shadowDistance));
    put("Graphics", "DetailDistance", was.detailDistance, now.detailDistance);
    put("Graphics", "SmoothShadows", n(was.smoothShadows), n(now.smoothShadows));
    put("Graphics", "SmoothOcclusion", n(was.smoothOcclusion), n(now.smoothOcclusion));
    put("Graphics", "WheelBlur", n(was.wheelBlur), n(now.wheelBlur));
    put("Graphics", "SplitScreenHighDetail", n(was.splitScreenDetail), n(now.splitScreenDetail));
    put("Graphics", "SplitScreenLayout", n(was.splitScreenLayout), n(now.splitScreenLayout));
    put("Graphics", "FixTrackDecals", n(was.fixTrackDecals), n(now.fixTrackDecals));
    put("Graphics", "Upscaler", n(was.upscaler), n(now.upscaler));
    put("Graphics", "FsrVersion", n(was.fsrVersion), n(now.fsrVersion));
    if (was.dlssPreset != now.dlssPreset)
        out = setIniValue(out, "Graphics", "DlssPreset", dlssPresetName(now.dlssPreset));
    if (was.upscaling != now.upscaling)
        out = setIniValue(out, "Graphics", "Upscaling", upscalingName(now.upscaling));
    return out;
}

} // namespace tl
