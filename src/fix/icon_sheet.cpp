// pad_icons.bin holds the drawn icons, each fitted to the place of the one it replaces, and where the game's
// sheets have theirs. Nintendo's aren't in it: they are copied from the game's own Wii U icons as it runs.
#include "icon_sheet.h"

#include <math.h>
#include <string.h>

asm(".section .rdata,\"dr\"\n.balign 4\n.globl _padIcons\n_padIcons:\n.incbin \"pad_icons.bin\"\n.text\n");
extern "C" const uint8_t padIcons[];

namespace icons {
namespace {

#pragma pack(push, 1)
struct Icon { uint8_t w, h, overlay, ps5Next; uint32_t pixels; uint8_t role, box[4], zero[3]; }; // box: the visible part of the Xbox icon
struct Sheet { uint16_t w, h; uint32_t sum; uint16_t first, count; };
struct Cell { uint16_t x, y; uint8_t w, h; uint16_t icon; };
#pragma pack(pop)

struct Data {
    int icons, sheets, donors; // the donor sheets, with Wii U icons, follow the others; their cells' icon is a role
    const Icon* icon;
    const Sheet* sheet;
    const Cell* cell;
    const uint8_t* pixels;
};
const Data& data() {
    static const Data d = [] {
        Data r;
        uint16_t n[4];
        memcpy(n, padIcons, 8);
        r.icons = n[0], r.sheets = n[1], r.donors = n[2];
        r.icon = reinterpret_cast<const Icon*>(padIcons + 8);
        r.sheet = reinterpret_cast<const Sheet*>(r.icon + r.icons);
        auto* cells = reinterpret_cast<const uint8_t*>(r.sheet + r.sheets + r.donors);
        memcpy(n, cells, 2);
        r.cell = reinterpret_cast<const Cell*>(cells + 2);
        r.pixels = reinterpret_cast<const uint8_t*>(r.cell + n[0]);
        return r;
    }();
    return d;
}

struct Px { float b, g, r, a; };

void decode(const uint8_t* s, Px* out) {
    const uint16_t c0 = s[8] | s[9] << 8, c1 = s[10] | s[11] << 8;
    float p[4][3];
    auto open = [](uint16_t c, float* q) { q[0] = (c & 31) * 255 / 31.f, q[1] = (c >> 5 & 63) * 255 / 63.f, q[2] = (c >> 11) * 255 / 31.f; };
    open(c0, p[0]), open(c1, p[1]);
    for (int k = 0; k < 3; k++) p[2][k] = (2 * p[0][k] + p[1][k]) / 3, p[3][k] = (p[0][k] + 2 * p[1][k]) / 3;
    for (int i = 0; i < 16; i++) {
        const float* q = p[s[12 + i / 4] >> i % 4 * 2 & 3];
        out[i] = {q[0], q[1], q[2], (s[i / 2] >> i % 2 * 4 & 15) * 17.f};
    }
}

uint16_t pack(const float* c) {
    auto q = [](float v, int top) { const int i = int(v * top / 255 + .5f); return i < 0 ? 0 : i > top ? top : i; };
    return uint16_t(q(c[2], 31) << 11 | q(c[1], 63) << 5 | q(c[0], 31));
}

// Picks the nearest of the four colours for each pixel; returns the error, weighted by how much each shows.
float assign(const Px* in, uint16_t c0, uint16_t c1, uint8_t* out) {
    uint8_t s[16] = {0, 0, 0, 0, 0, 0, 0, 0, uint8_t(c0), uint8_t(c0 >> 8), uint8_t(c1), uint8_t(c1 >> 8), 0xe4};
    Px p[16];
    decode(s, p);
    float sum = 0;
    memset(out, 0, 4);
    for (int i = 0; i < 16; i++) {
        float best = 1e9f;
        int at = 0;
        for (int k = 0; k < 4; k++) {
            const float b = in[i].b - p[k].b, g = in[i].g - p[k].g, r = in[i].r - p[k].r, e = b * b + 2 * g * g + r * r;
            if (e < best) best = e, at = k;
        }
        out[i / 4] |= at << i % 4 * 2;
        sum += best * (in[i].a + 4);
    }
    return sum;
}

void encode(const Px* in, uint8_t* s) {
    for (int i = 0; i < 16; i += 2) s[i / 2] = uint8_t(int(in[i].a / 17 + .5f) | int(in[i + 1].a / 17 + .5f) << 4);
    // The line through the block's colours, by a few steps of power iteration.
    float m[3] = {}, w = 0, v[3] = {1, 1, 1}, c[3][3] = {};
    for (int i = 0; i < 16; i++) { const float a = in[i].a + 4; w += a; m[0] += in[i].b * a, m[1] += in[i].g * a, m[2] += in[i].r * a; }
    for (float& k : m) k /= w;
    for (int i = 0; i < 16; i++) {
        const float d[3] = {in[i].b - m[0], in[i].g - m[1], in[i].r - m[2]};
        for (int a = 0; a < 3; a++) for (int b = 0; b < 3; b++) c[a][b] += d[a] * d[b] * (in[i].a + 4);
    }
    for (int n = 0; n < 6; n++) {
        float t[3], l = 0;
        for (int a = 0; a < 3; a++) t[a] = c[a][0] * v[0] + c[a][1] * v[1] + c[a][2] * v[2], l += t[a] * t[a];
        if (l < 1e-6f) break;
        l = 1 / sqrtf(l);
        for (int a = 0; a < 3; a++) v[a] = t[a] * l;
    }
    float lo = 1e9f, hi = -1e9f;
    for (int i = 0; i < 16; i++) {
        if (in[i].a < 8 && w > 200) continue;
        const float t = (in[i].b - m[0]) * v[0] + (in[i].g - m[1]) * v[1] + (in[i].r - m[2]) * v[2];
        lo = t < lo ? t : lo, hi = t > hi ? t : hi;
    }
    if (lo > hi) lo = hi = 0;
    float best = 1e30f;
    for (int n = 0; n < 4; n++) { // pulling the ends in a little often fits better
        const float in0 = (hi - lo) * n / 24;
        float a[3], b[3];
        for (int k = 0; k < 3; k++) a[k] = m[k] + v[k] * (hi - in0), b[k] = m[k] + v[k] * (lo + in0);
        const uint16_t c0 = pack(a), c1 = pack(b);
        uint8_t idx[4];
        const float e = assign(in, c0, c1, idx);
        if (e >= best) continue;
        best = e;
        s[8] = uint8_t(c0), s[9] = uint8_t(c0 >> 8), s[10] = uint8_t(c1), s[11] = uint8_t(c1 >> 8);
        memcpy(s + 12, idx, 4);
    }
}

std::vector<Px> read(const uint8_t* blocks, int pitch, const Cell& c) {
    std::vector<Px> out(c.w * c.h);
    Px b[16];
    for (int by = c.y / 4; by * 4 < c.y + c.h; by++)
        for (int bx = c.x / 4; bx * 4 < c.x + c.w; bx++) {
            decode(blocks + by * pitch + bx * 16, b);
            for (int i = 0; i < 16; i++) {
                const int x = bx * 4 + i % 4 - c.x, y = by * 4 + i / 4 - c.y;
                if (x >= 0 && y >= 0 && x < c.w && y < c.h) out[y * c.w + x] = b[i];
            }
        }
    return out;
}

void write(uint8_t* blocks, int pitch, const Cell& c, const std::vector<Px>& px) {
    Px b[16];
    for (int by = c.y / 4; by * 4 < c.y + c.h; by++)
        for (int bx = c.x / 4; bx * 4 < c.x + c.w; bx++) {
            uint8_t* s = blocks + by * pitch + bx * 16;
            decode(s, b);
            for (int i = 0; i < 16; i++) {
                const int x = bx * 4 + i % 4 - c.x, y = by * 4 + i / 4 - c.y;
                if (x >= 0 && y >= 0 && x < c.w && y < c.h) b[i] = px[y * c.w + x];
            }
            encode(b, s);
        }
}

struct Picture { int w = 0, h = 0, x0, y0, x1, y1; std::vector<Px> px; };
Picture g_wiiU[kRoles]; // the last three are put together from the others
int g_learned;
Picture g_steam[2][kRoles];
Set g_otherwise[2] = {Set::Game, Set::Game};

void place(Picture& p, int w, int h, std::vector<Px> px) {
    p.w = w, p.h = h, p.x0 = w, p.y0 = h, p.x1 = p.y1 = 0;
    for (int i = 0; i < w * h; i++) {
        if (px[i].a <= 128) continue;
        const int x = i % w, y = i / w;
        if (x < p.x0) p.x0 = x;
        if (y < p.y0) p.y0 = y;
        if (x >= p.x1) p.x1 = x + 1;
        if (y >= p.y1) p.y1 = y + 1;
    }
    p.px = static_cast<std::vector<Px>&&>(px);
}
void keep(int role, int w, int h, std::vector<Px> px) {
    place(g_wiiU[role], w, h, static_cast<std::vector<Px>&&>(px));
    g_learned++;
}

// The stick alone, from a picture with arrows round it. `press` also turns the arrow above it to point down.
void keepStick(int role, const Picture& from, bool press) {
    std::vector<Px> px = from.px;
    for (int y = 0; y < from.h; y++)
        for (int x = 0; x < from.w; x++) {
            const float dx = x + .5f - 16.f, dy = y + .5f - 16.5f, in = 11.1f - sqrtf(dx * dx + dy * dy);
            Px& o = px[y * from.w + x];
            if (press && y < 6) o = from.px[(6 - y) * from.w + x];
            if (press && y < 6 && in < 0) continue;
            o.a *= in < 0 ? 0 : in > 1 ? 1 : in;
        }
    keep(role, from.w, from.h, static_cast<std::vector<Px>&&>(px));
}

// A picture fitted over the Xbox icon, with the shadow that has. Empty without a picture.
std::vector<Px> fit(const Icon& i, int role, const Picture& p, bool steam) {
    if (!p.w || p.x1 <= p.x0) return {};
    const int w = i.w, h = i.h, n = 4;
    const float bw = i.box[2] - i.box[0], bh = i.box[3] - i.box[1], pw = p.x1 - p.x0, ph = p.y1 - p.y0;
    float k = bw / pw;
    if (role >= kLAll || steam) k = fminf(k, bh / ph);
    if (!steam && (role == kPlus || role == kMinus)) k *= .9f; // round, in place of a wider pill: as big as the letters
    if (i.overlay) k *= 1.04f; // hides the green edge
    const float cx = (i.box[0] + i.box[2]) / 2.f, cy = (i.box[1] + i.box[3]) / 2.f, px = (p.x0 + p.x1) / 2.f, py = (p.y0 + p.y1) / 2.f;
    std::vector<Px> out(w * h);
    for (int y = 0; y < h; y++)
        for (int x = 0; x < w; x++) {
            float s[4] = {};
            for (int j = 0; j < n * n; j++) {
                const float u = (x + (j % n + .5f) / n - cx) / k + px - .5f, v = (y + (j / n + .5f) / n - cy) / k + py - .5f;
                const int iu = int(floorf(u)), iv = int(floorf(v));
                for (int q = 0; q < 4; q++) {
                    const int a = iu + (q & 1), b = iv + (q >> 1);
                    if (a < 0 || b < 0 || a >= p.w || b >= p.h) continue;
                    const Px& c = p.px[b * p.w + a];
                    const float t = (q & 1 ? u - iu : 1 - u + iu) * (q >> 1 ? v - iv : 1 - v + iv) * c.a / (n * n);
                    s[0] += c.b * t, s[1] += c.g * t, s[2] += c.r * t, s[3] += t;
                }
            }
            out[y * w + x] = s[3] > .5f ? Px{s[0] / s[3], s[1] / s[3], s[2] / s[3], s[3]} : Px{225, 225, 225, 0};
        }
    if (i.overlay) return out;
    // As the drawn icons have it (pack.py).
    const bool face = role <= kY;
    const float r = bw / (face ? 27 : role <= kR ? 48 : role <= kMinus ? 30 : 28);
    const float dx = (face ? 1.26f : 1.13f) * r, dy = (face ? 1.57f : 1.89f) * r, sd = (face ? 1.19f : .63f) * r, dark = face ? .72f : .66f;
    auto blur = [&](const std::vector<float>& in, bool across, float by) {
        std::vector<float> o(w * h);
        for (int y = 0; y < h; y++)
            for (int x = 0; x < w; x++) {
                float sum = 0, all = 0;
                for (int t = -6; t <= 6; t++) {
                    const float e = (t + by) / sd, g = expf(-e * e / 2);
                    const int a = across ? x + t : x, b = across ? y : y + t;
                    all += g;
                    if (a >= 0 && b >= 0 && a < w && b < h) sum += in[b * w + a] * g;
                }
                o[y * w + x] = sum / all;
            }
        return o;
    };
    std::vector<float> a(w * h);
    for (int j = 0; j < w * h; j++) a[j] = out[j].a / 255;
    const std::vector<float> under = blur(blur(a, true, dx), false, dy);
    for (int j = 0; j < w * h; j++) {
        const float s = under[j] * dark * (1 - a[j]), all = a[j] + s;
        if (all < .004f) continue;
        out[j] = {out[j].b * a[j] / all, out[j].g * a[j] / all, out[j].r * a[j] / all, all * 255};
    }
    return out;
}

// The first sheet in [from, to) that these blocks are, by the checksum of its icons' blocks.
int find(const uint8_t* blocks, int pitch, int w, int h, int from, int to) {
    const Data& d = data();
    for (int i = from; i < to; i++) {
        const Sheet& s = d.sheet[i];
        if (s.w != w || s.h != h) continue;
        uint32_t sum = 0x811c9dc5;
        for (int k = 0; k < s.count; k++) {
            const Cell& c = d.cell[s.first + k];
            for (int by = c.y / 4; by * 4 < c.y + c.h; by++) {
                const uint8_t* row = blocks + by * pitch;
                for (int a = c.x / 4 * 16, e = (c.x + c.w + 3) / 4 * 16; a < e; a += 4) {
                    uint32_t v;
                    memcpy(&v, row + a, 4);
                    sum = (sum ^ v) * 0x01000193;
                }
            }
        }
        if (sum == s.sum) return i;
    }
    return -1;
}

} // namespace

bool isSheetSize(int w, int h) {
    const Data& d = data();
    for (int i = 0; i < d.sheets; i++)
        if (d.sheet[i].w == w && d.sheet[i].h == h) return true;
    return false;
}

int recognise(const uint8_t* blocks, int pitch, int w, int h) { return find(blocks, pitch, w, h, 0, data().sheets); }

int learned() { return g_learned; }

void learn(const uint8_t* blocks, int pitch, int w, int h) {
    const Data& d = data();
    const int i = find(blocks, pitch, w, h, d.sheets, d.sheets + d.donors);
    if (i < 0) return;
    for (int k = 0; k < d.sheet[i].count; k++) {
        const Cell& c = d.cell[d.sheet[i].first + k];
        if (c.icon < kLPlain && !g_wiiU[c.icon].w) keep(c.icon, c.w, c.h, read(blocks, pitch, c));
    }
    if (g_wiiU[kLUp].w && !g_wiiU[kLPress].w) {
        keepStick(kLPlain, g_wiiU[kLRight], false);
        keepStick(kRPlain, g_wiiU[kRAll], false);
        keepStick(kLPress, g_wiiU[kLUp], true);
    }
}

// Steam draws the arrows by a stick in the stick's own black, which hardly shows on the game's dark panels: makes them white, as
// the game has them. They stand apart from the stick, which is the largest piece.
static void whitenArrows(std::vector<Px>& px, int w, int h) {
    std::vector<int> piece(w * h), todo;
    int pieces = 0, stick = 0, most = 0;
    for (int from = 0; from < w * h; from++) {
        if (piece[from] || px[from].a < 60) continue;
        int size = 0;
        piece[from] = ++pieces;
        todo.assign(1, from);
        while (!todo.empty()) {
            const int at = todo.back(), x = at % w, y = at / w;
            todo.pop_back();
            size++;
            const int next[4] = {x ? at - 1 : -1, x < w - 1 ? at + 1 : -1, y ? at - w : -1, y < h - 1 ? at + w : -1};
            for (int n : next)
                if (n >= 0 && !piece[n] && px[n].a >= 60) piece[n] = pieces, todo.push_back(n);
        }
        if (size > most) most = size, stick = pieces;
    }
    for (int i = 0; i < w * h; i++)
        if (piece[i] != stick && px[i].a > 0) {
            bool byStick = false; // its soft edge isn't in any piece
            for (int y = -1; y <= 1 && !piece[i]; y++)
                for (int x = -1; x <= 1; x++) {
                    const int a = i % w + x, b = i / w + y;
                    byStick |= a >= 0 && b >= 0 && a < w && b < h && piece[b * w + a] == stick;
                }
            if (!byStick) px[i].b = px[i].g = px[i].r = 255;
        }
}

void give(Set set, Role role, int w, int h, const uint8_t* bgra) {
    Picture& p = g_steam[int(set) - int(Set::SteamRace)][role];
    p = {};
    if (!bgra) return;
    std::vector<Px> px(w * h);
    for (Px& c : px) c = {float(bgra[0]), float(bgra[1]), float(bgra[2]), float(bgra[3])}, bgra += 4;
    if ((role >= kLUp && role <= kLRight) || role == kLPress) whitenArrows(px, w, h);
    place(p, w, h, static_cast<std::vector<Px>&&>(px));
}
void otherwise(Set set, Set instead) { g_otherwise[int(set) - int(Set::SteamRace)] = instead; }

bool repaint(int sheet, Set set, uint8_t* blocks, int pitch) {
    const Data& d = data();
    const Sheet& s = d.sheet[sheet];
    bool all = true;
    for (int k = 0; k < s.count; k++) {
        const Cell& c = d.cell[s.first + k];
        // Share is Create on the PlayStation 5's pad: the picture after it.
        const Icon* i = d.icon + c.icon;
        if (set == Set::PlayStation5 && i->ps5Next) i++;
        std::vector<Px> art;
        Set from = set;
        if (set >= Set::SteamRace) {
            const int n = int(set) - int(Set::SteamRace);
            art = fit(*i, i->role, g_steam[n][i->role], true);
            from = art.empty() ? g_otherwise[n] : set;
            if (from == Set::Game) continue;
            if (from == Set::PlayStation5 && i->ps5Next) i++;
        }
        if (from >= Set::SteamRace) {
        } else if (from >= Set::Nintendo) {
            // By position its letters are the other way round from the Xbox's, in both pairs.
            const int role = from == Set::Nintendo && i->role <= kY ? i->role ^ 1 : i->role;
            art = fit(*i, role, g_wiiU[role], false);
            if (art.empty()) { all = false; continue; }
        } else {
            const uint8_t* q = d.pixels + i->pixels;
            for (int n = 0; n < c.w * c.h; n++, q += 4) art.push_back({float(q[0]), float(q[1]), float(q[2]), float(q[3])});
        }
        if (i->overlay) {
            std::vector<Px> px = read(blocks, pitch, c);
            for (int j = 0; j < c.w * c.h; j++) {
                Px &n = art[j], &o = px[j];
                const float a = n.a / 255, back = o.a * (1 - a), sum = n.a + back;
                n = sum > 0 ? Px{(n.b * n.a + o.b * back) / sum, (n.g * n.a + o.g * back) / sum, (n.r * n.a + o.r * back) / sum, sum} : o;
            }
        }
        write(blocks, pitch, c, art);
    }
    return all;
}

} // namespace icons
