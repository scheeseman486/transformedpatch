#pragma once
// Controller button glyphs, drawn as shapes (the mockups' Glyph board): face buttons in
// each family's style, shoulder and menu buttons as labelled pills, and the D-pad.
// PlayStation's are pictures (assets/glyphs), the same art the fix puts in the game.

#include "core/pad_identity.h"
#include "ui/painter.h"

#include <map>
#include <string>

struct SDL_Renderer;
struct SDL_Texture;

namespace tl::ui {

enum class Btn {
    South, East, West, North,
    LB, RB, LT, RT,
    Menu, View, LS, RS,
    Dpad, DpadH, DpadV, DpadL, DpadR, DpadU, DpadD,
};

// The PlayStation pictures and Steam's, each scaled to the size it's drawn at so it stays sharp.
class GlyphImages {
public:
    void init(SDL_Renderer* r) { renderer_ = r; }
    void shutdown();
    void beginFrame(float scale);  // forgets the old sizes when the scale changes
    SDL_Texture* get(const char* name, int pxW, int pxH);
    SDL_Texture* fromFile(const std::string& path, int px);  // a square picture from a disk, such as Steam's

private:
    SDL_Renderer* renderer_ = nullptr;
    float scale_ = 0;
    std::map<std::string, std::string> files_;
    std::map<std::pair<std::string, int>, SDL_Texture*> textures_;  // by name and height
};

// Width in du of a glyph drawn `height` du tall.
float glyphWidth(const Painter& p, Btn b, PadFamily f, float height = 40);
// Draws it with its top-left at (x, y); returns its width.
float drawGlyph(const Painter& p, Btn b, PadFamily f, float x, float y, float height = 40);
// One of Steam's own pictures, by its path. Returns its width.
float drawSteamGlyph(const Painter& p, const std::string& path, float x, float y, float height = 40);
// A keyboard key: a pill like the shoulder buttons', labelled with the key's name.
float drawKey(const Painter& p, const std::string& label, float x, float y, float height = 40);

} // namespace tl::ui
