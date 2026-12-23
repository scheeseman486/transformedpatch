#include "ui/fonts.h"

#include "assets/embedded.h"
#include "platform/log.h"

#include <imgui.h>
#include <imgui_freetype.h>

#include <string>

namespace tl::ui {

namespace {

const char* const kFiles[] = {
    "fonts/Inter-Medium.ttf",
    "fonts/Inter-SemiBold.ttf",
    "fonts/Inter-Bold.ttf",
    "fonts/BarlowSemiCondensed-SemiBold.ttf",
    "fonts/BarlowSemiCondensed-BoldItalic.ttf",
};
static_assert(sizeof kFiles / sizeof kFiles[0] == static_cast<int>(Font::Count));

ImFont* gFonts[static_cast<int>(Font::Count)] = {};
std::string gData[static_cast<int>(Font::Count)];  // the atlas reads glyphs from these

} // namespace

bool loadFonts() {
    ImGuiIO& io = ImGui::GetIO();
    io.Fonts->FontLoaderFlags = ImGuiFreeTypeLoaderFlags_LightHinting;
    bool ok = true;
    for (int i = 0; i < static_cast<int>(Font::Count); ++i) {
        gData[i] = unpackAsset(kFiles[i]);
        if (gData[i].empty()) {
            log::write("font %s missing", kFiles[i]);
            ok = false;
            continue;
        }
        ImFontConfig cfg;
        cfg.FontDataOwnedByAtlas = false;
        cfg.PixelSnapH = true;
        gFonts[i] = io.Fonts->AddFontFromMemoryTTF(gData[i].data(), static_cast<int>(gData[i].size()), 20.0f, &cfg);
        ok = ok && gFonts[i];
    }
    // Anything still missing falls back to the first font that loaded.
    for (ImFont*& f : gFonts)
        if (!f)
            for (ImFont* g : gFonts)
                if (g) {
                    f = g;
                    break;
                }
    return ok;
}

ImFont* imFont(Font f) {
    return gFonts[static_cast<int>(f)];
}

} // namespace tl::ui
