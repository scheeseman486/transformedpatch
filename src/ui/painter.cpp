#include "ui/painter.h"

#include <imgui.h>

#include <algorithm>
#include <cmath>
#include <cstring>
#include <vector>

namespace tl::ui {

namespace {

ImVec2 iv(float x, float y) { return ImVec2(x, y); }

int utf8Len(unsigned char c) {
    return c < 0x80 ? 1 : (c >> 5) == 6 ? 2 : (c >> 4) == 14 ? 3 : (c >> 3) == 30 ? 4 : 1;
}

} // namespace

float Painter::px(float du) const { return du * s_; }
float Painter::snap(float du) const { return std::round(du * s_); }

void Painter::fill(Rect r, Color c, float radius) const {
    const float x0 = snap(r.x), y0 = snap(r.y), x1 = snap(r.r()), y1 = snap(r.b());
    dl_->AddRectFilled(iv(x0, y0), iv(x1, y1), c.abgr(), radius > 0 ? px(radius) : 0.0f);
}

void Painter::border(Rect r, Color c, float radius, float width) const {
    const float w = std::fmax(1.0f, std::round(px(width)));
    const float x0 = snap(r.x) + w / 2, y0 = snap(r.y) + w / 2, x1 = snap(r.r()) - w / 2, y1 = snap(r.b()) - w / 2;
    dl_->AddRect(iv(x0, y0), iv(x1, y1), c.abgr(), radius > 0 ? std::fmax(0.0f, px(radius) - w / 2) : 0.0f, w);
}

void Painter::box(Rect r, Color fillC, Color edge, float radius, float width) const {
    fill(r, fillC, radius);
    border(r, edge, radius, width);
}

void Painter::ring(Rect r, float radius, float offset, float width, Color c) const {
    const float w = std::fmax(2.0f, std::round(px(width)));
    const float o = std::round(px(offset)) + w / 2;
    dl_->AddRect(iv(snap(r.x) - o, snap(r.y) - o), iv(snap(r.r()) + o, snap(r.b()) + o), c.abgr(),
                 px(radius) + o, w);
}

void Painter::circle(Vec c, float radius, Color col) const {
    dl_->AddCircleFilled(iv(px(c.x), px(c.y)), px(radius), col.abgr(), 0);
}

void Painter::circleRing(Vec c, float radius, Color col, float width) const {
    dl_->AddCircle(iv(px(c.x), px(c.y)), px(radius), col.abgr(), 0, std::fmax(1.0f, px(width)));
}

void Painter::line(Vec a, Vec b, Color c, float width, bool roundCaps) const {
    const float w = std::fmax(1.0f, px(width));
    dl_->AddLine(iv(px(a.x), px(a.y)), iv(px(b.x), px(b.y)), c.abgr(), w);
    if (roundCaps && w > 1.5f) {
        dl_->AddCircleFilled(iv(px(a.x), px(a.y)), w / 2, c.abgr(), 0);
        dl_->AddCircleFilled(iv(px(b.x), px(b.y)), w / 2, c.abgr(), 0);
    }
}

void Painter::polygon(const Vec* points, int count, Color c) const {
    std::vector<ImVec2> pts(static_cast<std::size_t>(count));
    for (int i = 0; i < count; ++i)
        pts[static_cast<std::size_t>(i)] = iv(px(points[i].x), px(points[i].y));
    dl_->AddConvexPolyFilled(pts.data(), count, c.abgr());
}

float Painter::lineHeight(Font f, float size) const {
    ImFontBaked* b = imFont(f)->GetFontBaked(std::round(px(size)));
    return (b->Ascent - b->Descent) / s_;
}

float Painter::textWidth(Font f, float size, std::string_view t, float spacingEm) const {
    const float sizePx = std::round(px(size));
    ImFont* font = imFont(f);
    float w = font->CalcTextSizeA(sizePx, FLT_MAX, 0, t.data(), t.data() + t.size()).x;
    if (spacingEm != 0 && !t.empty()) {
        int chars = 0;
        for (std::size_t i = 0; i < t.size(); i += static_cast<std::size_t>(utf8Len(static_cast<unsigned char>(t[i]))))
            ++chars;
        w += std::round(sizePx * spacingEm) * static_cast<float>(chars - 1);
    }
    return w / s_;
}

void Painter::text(Font f, float size, float x, float top, Color c, std::string_view t, float spacingEm,
                   float lineH) const {
    const float sizePx = std::round(px(size));
    ImFont* font = imFont(f);
    ImFontBaked* b = font->GetFontBaked(sizePx);
    const float boxPx = b->Ascent - b->Descent;
    float y = std::round(px(top) + (lineH > 0 ? (px(lineH) - boxPx) / 2 : 0));
    float xp = std::round(px(x));
    if (spacingEm == 0) {
        dl_->AddText(font, sizePx, iv(xp, y), c.abgr(), t.data(), t.data() + t.size());
        return;
    }
    const float gap = std::round(sizePx * spacingEm);
    for (std::size_t i = 0; i < t.size();) {
        const std::size_t n = static_cast<std::size_t>(utf8Len(static_cast<unsigned char>(t[i])));
        const char* s = t.data() + i;
        dl_->AddText(font, sizePx, iv(xp, y), c.abgr(), s, s + n);
        xp += font->CalcTextSizeA(sizePx, FLT_MAX, 0, s, s + n).x + gap;
        i += n;
    }
}

void Painter::textIn(Rect r, Font f, float size, Color c, std::string_view t, float align, float spacingEm) const {
    const float w = align != 0 ? textWidth(f, size, t, spacingEm) : 0;
    text(f, size, r.x + (r.w - w) * align, r.y, c, t, spacingEm, r.h);
}

namespace {

// Calls `line` for each wrapped line of `t`; a newline always breaks.
template <class F>
void forEachLine(ImFont* font, float sizePx, float widthPx, std::string_view t, F line) {
    const char* s = t.data();
    const char* end = t.data() + t.size();
    while (s < end) {
        const char* nl = static_cast<const char*>(std::memchr(s, '\n', static_cast<std::size_t>(end - s)));
        const char* paraEnd = nl ? nl : end;
        if (s == paraEnd)
            line(std::string_view{});
        while (s < paraEnd) {
            const char* lineEnd = font->CalcWordWrapPosition(sizePx, s, paraEnd, widthPx);
            // It breaks after any quote mark. One that opens goes with its word, on the next line.
            if (lineEnd < paraEnd && lineEnd - s > 2 && lineEnd[-1] == '"' && lineEnd[-2] == ' ')
                --lineEnd;
            if (lineEnd <= s)
                lineEnd = s + 1;
            line(std::string_view(s, static_cast<std::size_t>(lineEnd - s)));
            s = lineEnd;
            while (s < paraEnd && *s == ' ')
                ++s;
        }
        s = nl ? nl + 1 : end;
    }
}

} // namespace

float Painter::textWrapped(Font f, float size, float x, float top, float width, Color c, std::string_view t,
                           float lineH) const {
    float y = top;
    forEachLine(imFont(f), std::round(px(size)), px(width), t, [&](std::string_view l) {
        if (!l.empty())
            text(f, size, x, y, c, l, 0, lineH);
        y += lineH;
    });
    return y - top;
}

float Painter::wrappedHeight(Font f, float size, float width, std::string_view t, float lineH) const {
    int lines = 0;
    forEachLine(imFont(f), std::round(px(size)), px(width), t, [&](std::string_view) { ++lines; });
    return static_cast<float>(lines) * lineH;
}

void Painter::icon(Icon ic, float x, float y, float size, Color c, float strokeDu24) const {
    const float k = px(size) / 24.0f;
    const float ox = px(x), oy = px(y);
    const float w = std::fmax(1.0f, strokeDu24 * k);
    for (const Polyline& pl : iconPaths(ic)) {
        std::vector<ImVec2> pts;
        pts.reserve(pl.points.size());
        for (Vec v : pl.points)
            pts.push_back(iv(ox + v.x * k, oy + v.y * k));
        if (iconFilled(ic)) {
            dl_->AddConvexPolyFilled(pts.data(), static_cast<int>(pts.size()), c.abgr());
            continue;
        }
        if (pts.size() == 2 && std::fabs(pts[0].x - pts[1].x) < 0.05f * k && std::fabs(pts[0].y - pts[1].y) < 0.05f * k) {
            dl_->AddCircleFilled(pts[0], w / 2, c.abgr(), 0);  // a dot: "v.01" with a round cap
            continue;
        }
        dl_->AddPolyline(pts.data(), static_cast<int>(pts.size()), c.abgr(), w, pl.closed ? ImDrawFlags_Closed : 0);
        if (!pl.closed && w > 1.5f) {  // round caps and a softer look at the joins
            dl_->AddCircleFilled(pts.front(), w / 2, c.abgr(), 0);
            dl_->AddCircleFilled(pts.back(), w / 2, c.abgr(), 0);
        }
        if (w > 1.5f)
            for (std::size_t i = 1; i + 1 < pts.size(); ++i)
                dl_->AddCircleFilled(pts[i], w / 2, c.abgr(), 8);
    }
}

void Painter::image(SDL_Texture* tex, Rect r, float alpha) const {
    if (!tex)
        return;
    // Drawn in tiles of at most 512 px: SDL's software renderer (screenshots) mis-maps
    // larger textured triangles. GPUs don't care either way.
    const float x0 = snap(r.x), y0 = snap(r.y), x1 = snap(r.r()), y1 = snap(r.b());
    const int nx = std::max(1, static_cast<int>(std::ceil((x1 - x0) / 512))), ny = std::max(1, static_cast<int>(std::ceil((y1 - y0) / 512)));
    const ImTextureRef ref(static_cast<ImTextureID>(reinterpret_cast<std::uintptr_t>(tex)));
    const ImU32 col = Color(0xFFFFFF).alpha(alpha).abgr();
    for (int j = 0; j < ny; ++j)
        for (int i = 0; i < nx; ++i) {
            const float u0 = static_cast<float>(i) / static_cast<float>(nx), u1 = static_cast<float>(i + 1) / static_cast<float>(nx);
            const float v0 = static_cast<float>(j) / static_cast<float>(ny), v1 = static_cast<float>(j + 1) / static_cast<float>(ny);
            dl_->AddImage(ref, iv(std::round(x0 + (x1 - x0) * u0), std::round(y0 + (y1 - y0) * v0)),
                          iv(std::round(x0 + (x1 - x0) * u1), std::round(y0 + (y1 - y0) * v1)), iv(u0, v0), iv(u1, v1), col);
        }
}

void Painter::imageAt(SDL_Texture* tex, float x, float y, int pxW, int pxH) const {
    if (!tex)
        return;
    const float x0 = snap(x), y0 = snap(y);
    dl_->AddImage(ImTextureRef(static_cast<ImTextureID>(reinterpret_cast<std::uintptr_t>(tex))), iv(x0, y0),
                  iv(x0 + static_cast<float>(pxW), y0 + static_cast<float>(pxH)));
}

void Painter::pushClip(Rect r) const {
    dl_->PushClipRect(iv(snap(r.x), snap(r.y)), iv(snap(r.r()), snap(r.b())), true);
}

void Painter::popClip() const {
    dl_->PopClipRect();
}

} // namespace tl::ui
