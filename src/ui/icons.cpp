#include "ui/icons.h"

#include <cctype>
#include <cmath>
#include <cstdlib>
#include <numbers>

namespace tl::ui {

namespace {

struct Source {
    const char* d;
    bool filled;
};

// From the mockups (docs/PLAN.md §6). Circles and rounded rectangles are written as arcs.
const Source kSources[] = {
    {"M15 5l-7 7 7 7", false},
    {"M9 6l6 6-6 6", false},
    {"M12 3.5l9.5 16.5h-19z M12 10v4.5 M12 17.5v.01", false},
    {"M5 12.5l4.5 4.5L19 7.5", false},
    {"M12 3v9 M6.3 7.5a8 8 0 1 0 11.4 0", false},
    {"M4 6h9M17 6h3M4 12h3M11 12h9M4 18h11M19 18h1"
     "M13 6a2 2 0 1 0 4 0a2 2 0 1 0-4 0z M7 12a2 2 0 1 0 4 0a2 2 0 1 0-4 0z M15 18a2 2 0 1 0 4 0a2 2 0 1 0-4 0z",
     false},
    {"M5 4h14a2 2 0 0 1 2 2v8a2 2 0 0 1-2 2H5a2 2 0 0 1-2-2V6a2 2 0 0 1 2-2z M8 20h8M12 16v4", false},
    {"M7.5 6h9a4.5 4.5 0 0 1 4.4 3.6l1 5.2a2.4 2.4 0 0 1-4.2 2L15.5 15h-7l-2.2 1.8a2.4 2.4 0 0 1-4.2-2l1-5.2"
     "A4.5 4.5 0 0 1 7.5 6z M7 10v3M5.5 11.5h3",
     false},
    {"M7 4.5v15l12-7.5z", true},
    {"M7 11h10a2 2 0 0 1 2 2v5a2 2 0 0 1-2 2H7a2 2 0 0 1-2-2v-5a2 2 0 0 1 2-2z M8 11V8a4 4 0 0 1 8 0v3", false},
    {"M12 3l7 3v5c0 4.5-3 8-7 10-4-2-7-5.5-7-10V6z M8.5 12l2.5 2.5 4.5-5", false},
    {"M5 4h14a2 2 0 0 1 2 2v12a2 2 0 0 1-2 2H5a2 2 0 0 1-2-2V6a2 2 0 0 1 2-2z M3 16.5l5-5 4 4 3-3 6 6"
     "M13.9 8.5a1.6 1.6 0 1 0 3.2 0a1.6 1.6 0 1 0-3.2 0z",
     false},
    {"M12 3l9 5-9 5-9-5z M3 13l9 5 9-5", false},
    {"M4 7h16M4 12h16M4 17h16", false},
    {"M7 4.5v15l12-7.5z", false},
};
static_assert(sizeof kSources / sizeof kSources[0] == static_cast<int>(Icon::Count));

class Parser {
public:
    explicit Parser(const char* d) : p_(d) {}

    std::vector<Polyline> run() {
        char cmd = 0;
        while (skipSpace(), *p_) {
            if (std::isalpha(static_cast<unsigned char>(*p_)))
                cmd = *p_++;
            const bool rel = std::islower(static_cast<unsigned char>(cmd));
            switch (std::tolower(static_cast<unsigned char>(cmd))) {
            case 'm': {
                Vec v = point(rel);
                start(v);
                cmd = rel ? 'l' : 'L';  // further pairs are line-tos
                break;
            }
            case 'l': lineTo(point(rel)); break;
            case 'h': lineTo({number() + (rel ? cur_.x : 0), cur_.y}); break;
            case 'v': lineTo({cur_.x, number() + (rel ? cur_.y : 0)}); break;
            case 'c': {
                const Vec from = out_.empty() ? cur_ : out_.back().points.back();
                const Vec a = point(rel), b = point(rel), to = point(rel);
                for (int i = 1; i <= 12; ++i) {
                    const float t = static_cast<float>(i) / 12, u = 1 - t;
                    const float k0 = u * u * u, k1 = 3 * u * u * t, k2 = 3 * u * t * t, k3 = t * t * t;
                    lineTo({k0 * from.x + k1 * a.x + k2 * b.x + k3 * to.x, k0 * from.y + k1 * a.y + k2 * b.y + k3 * to.y});
                }
                break;
            }
            case 'a': {
                const float rx = number(), ry = number(), rot = number();
                const bool large = number() != 0, sweep = number() != 0;
                arcTo(rx, ry, rot, large, sweep, point(rel));
                break;
            }
            case 'z':
                if (!out_.empty()) {
                    out_.back().closed = true;
                    cur_ = startPt_;
                }
                cmd = 0;
                break;
            default:
                return out_;  // unsupported: stop rather than misdraw
            }
        }
        return out_;
    }

private:
    void skipSpace() {
        while (*p_ && (std::isspace(static_cast<unsigned char>(*p_)) || *p_ == ','))
            ++p_;
    }
    float number() {
        skipSpace();
        char* end = nullptr;
        const float v = std::strtof(p_, &end);
        p_ = end;
        return v;
    }
    Vec point(bool rel) {
        const float x = number(), y = number();
        return rel ? Vec{cur_.x + x, cur_.y + y} : Vec{x, y};
    }
    void start(Vec v) {
        out_.push_back({{v}, false});
        cur_ = startPt_ = v;
    }
    void lineTo(Vec v) {
        if (out_.empty())
            start(cur_);
        out_.back().points.push_back(v);
        cur_ = v;
    }
    // SVG endpoint arc to centre form (SVG 1.1 appendix F.6), flattened.
    void arcTo(float rx, float ry, float rotDeg, bool large, bool sweep, Vec end) {
        const float pi = std::numbers::pi_v<float>;
        rx = std::fabs(rx);
        ry = std::fabs(ry);
        if (rx == 0 || ry == 0) {
            lineTo(end);
            return;
        }
        const float phi = rotDeg * pi / 180, cp = std::cos(phi), sp = std::sin(phi);
        const float dx = (cur_.x - end.x) / 2, dy = (cur_.y - end.y) / 2;
        const float x1 = cp * dx + sp * dy, y1 = -sp * dx + cp * dy;
        const float lambda = (x1 * x1) / (rx * rx) + (y1 * y1) / (ry * ry);
        if (lambda > 1) {
            rx *= std::sqrt(lambda);
            ry *= std::sqrt(lambda);
        }
        const float num = rx * rx * ry * ry - rx * rx * y1 * y1 - ry * ry * x1 * x1;
        const float den = rx * rx * y1 * y1 + ry * ry * x1 * x1;
        float k = std::sqrt(std::fmax(0.0f, num / den));
        if (large == sweep)
            k = -k;
        const float cxp = k * rx * y1 / ry, cyp = -k * ry * x1 / rx;
        const float cx = cp * cxp - sp * cyp + (cur_.x + end.x) / 2;
        const float cy = sp * cxp + cp * cyp + (cur_.y + end.y) / 2;
        auto angle = [](float ux, float uy, float vx, float vy) {
            return std::atan2(ux * vy - uy * vx, ux * vx + uy * vy);
        };
        const float t1 = angle(1, 0, (x1 - cxp) / rx, (y1 - cyp) / ry);
        float dt = angle((x1 - cxp) / rx, (y1 - cyp) / ry, (-x1 - cxp) / rx, (-y1 - cyp) / ry);
        if (!sweep && dt > 0)
            dt -= 2 * pi;
        else if (sweep && dt < 0)
            dt += 2 * pi;
        const int steps = std::max(4, static_cast<int>(std::ceil(std::fabs(dt) / (pi / 16))));
        for (int i = 1; i <= steps; ++i) {
            const float t = t1 + dt * static_cast<float>(i) / static_cast<float>(steps);
            const float ex = rx * std::cos(t), ey = ry * std::sin(t);
            lineTo(i == steps ? end : Vec{cp * ex - sp * ey + cx, sp * ex + cp * ey + cy});
        }
    }

    const char* p_;
    Vec cur_, startPt_;
    std::vector<Polyline> out_;
};

} // namespace

std::vector<Polyline> parseSvgPath(const char* d) {
    return Parser(d).run();
}

const std::vector<Polyline>& iconPaths(Icon icon) {
    static std::vector<Polyline> cache[static_cast<int>(Icon::Count)];
    std::vector<Polyline>& c = cache[static_cast<int>(icon)];
    if (c.empty())
        c = parseSvgPath(kSources[static_cast<int>(icon)].d);
    return c;
}

bool iconFilled(Icon icon) {
    return kSources[static_cast<int>(icon)].filled;
}

} // namespace tl::ui
