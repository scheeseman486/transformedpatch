#pragma once

#include "core/guid.h"

#include <memory>
#include <optional>
#include <string>
#include <string_view>

namespace tinyxml2 {
class XMLDocument;
}

namespace tl {

// settings/language values.
enum Language : int { English = 0, French = 1, Italian = 2, German = 3, Spanish = 4 };

// setup/graphiclevel. Low, Normal and High set every detail; Custom means one was changed by hand.
enum class Preset : int { Low = 0, Normal = 1, High = 2, Custom = 3 };

// Everything the game reads from Documents\SART\settings.xml (docs/PLAN.md §1).
struct GameSettings {
    int language = English;
    Guid adapter;  // D3D9 adapter DeviceIdentifier
    int width = 1920;
    int height = 1080;
    int bpp = 32;
    int refresh = 60;  // the engine is capped at 60 Hz
    bool fullscreen = true;
    Preset preset = Preset::High;
    int waterLevel = 2;  // 0 Low, 1 Medium, 2 High
    int textureLevel = 2;
    int modelLevel = 2;
    int shadowLevel = 2;
    bool ambientOcclusion = true;
    bool antialias = true;
    bool motionBlur = true;
    bool screenSplash = true;
    bool vsync = true;

    friend bool operator==(const GameSettings&, const GameSettings&) = default;
};

// Picking Low, Normal or High sets all four levels to match, and the four quality
// toggles off for Low, on otherwise, as the old launcher did. V-Sync is left alone.
void applyPreset(GameSettings& s, Preset p);

// settings.xml held as a document, so elements the launcher doesn't know survive a save.
class SettingsDocument {
public:
    SettingsDocument();  // empty: the first write() lays it out as the game does
    ~SettingsDocument();
    SettingsDocument(const SettingsDocument&) = delete;
    SettingsDocument& operator=(const SettingsDocument&) = delete;
    SettingsDocument(SettingsDocument&&) noexcept;
    SettingsDocument& operator=(SettingsDocument&&) noexcept;

    // False, leaving the document unchanged, unless `text` is XML with a <config> root.
    bool parse(std::string_view text);

    // Missing or unreadable values come back as GameSettings defaults.
    GameSettings read() const;
    // settings/language if it's there; the first-run profile keeps an existing value.
    std::optional<int> language() const;

    void write(const GameSettings& s);
    std::string text() const;

private:
    std::unique_ptr<tinyxml2::XMLDocument> doc_;
};

} // namespace tl
