#pragma once
// Drawing in design units on an ImDrawList. Rectangle edges are snapped to whole pixels
// and text is rasterised at whole pixel sizes, so everything stays sharp at any scale.

#include "ui/fonts.h"
#include "ui/geometry.h"
#include "ui/icons.h"
#include "ui/theme.h"

#include <string_view>

struct ImDrawList;
struct SDL_Texture;

namespace tl::ui {

class GlyphImages;

class Painter {
public:
    Painter(ImDrawList* dl, float scale, GlyphImages* glyphs = nullptr) : dl_(dl), s_(scale), glyphs_(glyphs) {}

    float scale() const { return s_; }
    ImDrawList* drawList() const { return dl_; }
    GlyphImages* glyphs() const { return glyphs_; }
    float px(float du) const;  // a length in pixels, unsnapped
    float snap(float du) const;  // a coordinate in pixels, on the pixel grid

    void fill(Rect r, Color c, float radius = 0) const;
    // A border inside `r`, as CSS draws one with box-sizing: border-box.
    void border(Rect r, Color c, float radius, float width) const;
    void box(Rect r, Color fill, Color edge, float radius, float width) const;
    // The focus ring: outside `r` at `offset`, following its corners.
    void ring(Rect r, float radius, float offset = 3, float width = 4, Color c = col::Focus) const;
    void circle(Vec centre, float radius, Color c) const;
    void circleRing(Vec centre, float radius, Color c, float width) const;
    void line(Vec a, Vec b, Color c, float width, bool roundCaps = true) const;
    void polygon(const Vec* points, int count, Color c) const;  // convex, filled

    // Text: `x`, `top` is the top of a line box `lineH` tall (0: the font's own line height).
    float textWidth(Font f, float size, std::string_view text, float spacingEm = 0) const;
    float lineHeight(Font f, float size) const;
    void text(Font f, float size, float x, float top, Color c, std::string_view text, float spacingEm = 0,
              float lineH = 0) const;
    // Vertically centred in `r`, aligned left (align 0), centre (0.5) or right (1).
    void textIn(Rect r, Font f, float size, Color c, std::string_view text, float align = 0,
                float spacingEm = 0) const;
    // Wrapped to `width`; returns the height used.
    float textWrapped(Font f, float size, float x, float top, float width, Color c, std::string_view text,
                      float lineH) const;
    float wrappedHeight(Font f, float size, float width, std::string_view text, float lineH) const;

    // An icon from its 24-unit grid, drawn `size` du square at (x, y).
    void icon(Icon icon, float x, float y, float size, Color c, float strokeDu24 = 2) const;
    void image(SDL_Texture* tex, Rect r, float alpha = 1) const;
    // One already at its size in pixels, with its top-left at (x, y) du.
    void imageAt(SDL_Texture* tex, float x, float y, int pxW, int pxH) const;

    void pushClip(Rect r) const;
    void popClip() const;

private:
    ImDrawList* dl_;
    float s_;
    GlyphImages* glyphs_;
};

} // namespace tl::ui
