#include "core/game_settings.h"

#include "core/xml_text.h"

#include <tinyxml2.h>

namespace tl {

using tinyxml2::XMLDocument;
using tinyxml2::XMLElement;

void applyPreset(GameSettings& s, Preset p) {
    s.preset = p;
    if (p == Preset::Custom)
        return;
    const int level = static_cast<int>(p);
    s.waterLevel = s.textureLevel = s.modelLevel = s.shadowLevel = level;
    const bool on = p != Preset::Low;
    s.ambientOcclusion = s.antialias = s.motionBlur = s.screenSplash = on;
}

SettingsDocument::SettingsDocument() : doc_(std::make_unique<XMLDocument>()) {}
SettingsDocument::~SettingsDocument() = default;
SettingsDocument::SettingsDocument(SettingsDocument&&) noexcept = default;
SettingsDocument& SettingsDocument::operator=(SettingsDocument&&) noexcept = default;

bool SettingsDocument::parse(std::string_view text) {
    auto doc = std::make_unique<XMLDocument>();
    if (doc->Parse(text.data(), text.size()) != tinyxml2::XML_SUCCESS)
        return false;
    const XMLElement* root = doc->RootElement();
    if (!root || std::string_view(root->Name()) != "config")
        return false;
    doc_ = std::move(doc);
    return true;
}

namespace {

const XMLElement* section(const XMLElement* root, const char* name) {
    return root ? root->FirstChildElement(name) : nullptr;
}

void readInt(const XMLElement* root, const char* sec, const char* name, int& out) {
    if (const auto v = xml::childInt(section(root, sec), name))
        out = *v;
}

void readBool(const XMLElement* root, const char* sec, const char* name, bool& out) {
    if (const auto v = xml::childInt(section(root, sec), name))
        out = *v != 0;
}

} // namespace

GameSettings SettingsDocument::read() const {
    const XMLElement* root = doc_->RootElement();
    GameSettings s;
    readInt(root, "settings", "language", s.language);
    if (const XMLElement* g = section(section(root, "device"), "guid"); g && g->GetText())
        if (const auto id = Guid::parse(g->GetText()))
            s.adapter = *id;
    readInt(root, "screenmode", "width", s.width);
    readInt(root, "screenmode", "height", s.height);
    readInt(root, "screenmode", "bpp", s.bpp);
    readInt(root, "screenmode", "refresh", s.refresh);
    readBool(root, "screenmode", "fullscreen", s.fullscreen);
    int preset = static_cast<int>(s.preset);
    readInt(root, "setup", "graphiclevel", preset);
    if (preset >= 0 && preset <= 3)
        s.preset = static_cast<Preset>(preset);
    readInt(root, "setup", "waterlevel", s.waterLevel);
    readInt(root, "setup", "texturelevel", s.textureLevel);
    readInt(root, "setup", "modellevel", s.modelLevel);
    readInt(root, "setup", "shadowlevel", s.shadowLevel);
    readBool(root, "options", "ambientocclusion", s.ambientOcclusion);
    readBool(root, "options", "antialias", s.antialias);
    readBool(root, "options", "motionblur", s.motionBlur);
    readBool(root, "options", "screensplash", s.screenSplash);
    readBool(root, "options", "vsync", s.vsync);
    return s;
}

std::optional<int> SettingsDocument::language() const {
    return xml::childInt(section(doc_->RootElement(), "settings"), "language");
}

void SettingsDocument::write(const GameSettings& s) {
    XMLElement* root = doc_->RootElement();
    if (!root)
        root = doc_->InsertEndChild(doc_->NewElement("config"))->ToElement();

    // Calls run in the game's own element order, so a new document matches its layout.
    XMLElement* version = xml::ensureChild(root, "version");
    if (!version->GetText())
        version->SetText("1.0");
    const auto set = [&](const char* sec, const char* name, int v) {
        xml::ensureChild(xml::ensureChild(root, sec), name)->SetText(v);
    };
    set("settings", "language", s.language);
    xml::ensureChild(xml::ensureChild(root, "device"), "guid")->SetText(s.adapter.toString().c_str());
    set("screenmode", "width", s.width);
    set("screenmode", "height", s.height);
    set("screenmode", "bpp", s.bpp);
    set("screenmode", "refresh", s.refresh);
    set("screenmode", "fullscreen", s.fullscreen ? 1 : 0);
    set("setup", "graphiclevel", static_cast<int>(s.preset));
    set("setup", "waterlevel", s.waterLevel);
    set("setup", "texturelevel", s.textureLevel);
    set("setup", "modellevel", s.modelLevel);
    set("setup", "shadowlevel", s.shadowLevel);
    set("options", "ambientocclusion", s.ambientOcclusion ? 1 : 0);
    set("options", "antialias", s.antialias ? 1 : 0);
    set("options", "motionblur", s.motionBlur ? 1 : 0);
    set("options", "screensplash", s.screenSplash ? 1 : 0);
    set("options", "vsync", s.vsync ? 1 : 0);
}

std::string SettingsDocument::text() const {
    return xml::print(*doc_);
}

} // namespace tl
