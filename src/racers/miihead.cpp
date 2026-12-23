// The Mii driver's head (avatarimport miihead.py). The console builds it from Mii data the
// package lacks, so it is made from parts of the user's own characters/Mii package: the skull of
// the electrocution skeleton and the cap of the All-Star move, in the suit's fabric, both rigid on
// the neck joint. Arithmetic follows numpy's order step by step (sequential sums, no fused
// multiply-add), so the result matches the reference tools.

#include "racers/convert.h"

#include <algorithm>
#include <cmath>

namespace tl::racers::miihead {

namespace {

constexpr u32 kNeck = 4;
constexpr double kSkull = 1.7, kCap = .52, kDrop = -.03, kCapY = .28, kCapZ = .01;
constexpr double kPi = 3.141592653589793;
const double kPatch[3] = {291.5 / 512, 87.5 / 512, 27. / 512};  // u, v, radius: a seam-free piece of the suit
constexpr std::string_view kHatMat = "asm_mii_hat.material", kHatTex = "asm_mii_ip_specific_diff",
                           kSkullTex = "skeleton_diff", kSuitMat = "wiiucharactertint.dae:wiiucharactertint.material",
                           kSkullName = "mii_import/skull.material";

u32 crc32(std::string_view s) {
    u32 c = 0xffffffff;
    for (char ch : s) {
        c ^= static_cast<u8>(ch);
        for (int k = 0; k < 8; ++k)
            c = (c >> 1) ^ (0xedb88320u & (0u - (c & 1)));
    }
    return ~c;
}
u32 matId(std::string_view n) { return crc32(n) | 0x80000000u; }

const Block* find(const std::vector<Block>& L, u32 type, std::string_view frag, bool wholeChunk = false) {
    for (const Block& x : L) {
        if (x.h[0] != type)
            continue;
        const Data d = wholeChunk ? x.d : x.data();
        if (d.contains(frag))
            return &x;
    }
    return nullptr;
}

std::vector<double> sub3(const std::vector<double>& p, std::size_t i, std::size_t j) {
    return {p[3 * i] - p[3 * j], p[3 * i + 1] - p[3 * j + 1], p[3 * i + 2] - p[3 * j + 2]};
}

// Rigid mesh k of a model: positions, normals, uvs, triangles.
bool mesh(Ctx& c, const Model& M, std::size_t k, HeadPart& out) {
    if (k >= M.ms.size())
        return c.fail("head mesh");
    const Mesh& m = M.ms[k];
    bool bad = false;
    const Data g(M.g, &bad);
    std::map<u32, std::pair<std::vector<double>, u32>> r;  // usage -> values, count per vertex
    auto dit = M.dc.find(m.decl);
    if (dit == M.dc.end())
        return c.fail("head layout");
    for (const Elem& e : dit->second) {
        u32 z;
        switch (e.t) {
        case 5: z = 4; break;
        case 4: z = 2; break;
        case 2: case 0: z = 1; break;
        default: return c.fail("head element type");
        }
        if (e.s > 2)
            return c.fail("head stream");
        auto vit = M.vbs.find(m.vb[e.s]);
        if (vit == M.vbs.end())
            return c.fail("head stream");
        const VB& v = vit->second;
        const u64 start = v.v[6] + static_cast<u64>(m.base) * v.v[4];
        if (!g.check(start, static_cast<std::size_t>(v.v[4]) * m.nv) || e.off + e.n * z > v.v[4])
            return c.fail("head stream cut short");
        if (e.t != 4 && e.t != 5)
            continue;
        std::vector<double> vals;
        vals.reserve(static_cast<std::size_t>(m.nv) * e.n);
        for (u32 i = 0; i < m.nv; ++i) {
            const std::size_t row = start + static_cast<std::size_t>(i) * v.v[4] + e.off;
            for (u32 j = 0; j < e.n; ++j)
                vals.push_back(e.t == 5 ? static_cast<double>(g.bef32(row + 4 * j)) : halfToDouble(g.be16(row + 2 * j)));
        }
        r[e.u] = {std::move(vals), e.n};
    }
    auto take = [&](u32 u, u32 want, std::vector<double>& dst) {
        auto it = r.find(u);
        if (it == r.end() || it->second.second < want)
            return false;
        dst.clear();
        for (u32 i = 0; i < m.nv; ++i)
            for (u32 j = 0; j < want; ++j)
                dst.push_back(it->second.first[static_cast<std::size_t>(i) * it->second.second + j]);
        return true;
    };
    if (!take(0, 3, out.p) || !take(1, 3, out.n) || !take(3, 2, out.uv))
        return c.fail("head mesh without position, normal or uv");
    auto iit = M.vbs.find(m.ib);
    if (iit == M.vbs.end() || m.ni % 3)
        return c.fail("head triangles");
    const u64 io = iit->second.v[6] + 2ull * m.istart;
    if (!g.check(io, 2ull * m.ni))
        return c.fail("head triangles cut short");
    out.t.resize(m.ni);
    for (u32 i = 0; i < m.ni; ++i)
        out.t[i] = g.be16(io + 2 * i);
    return true;
}

double norm3(double a, double b, double c) { return std::sqrt((a * a + b * b) + c * c); }

// The cap's uvs: the angle from the top becomes the distance from the middle of the patch,
// so there is no join line.
std::vector<double> cloth(const std::vector<double>& p) {
    const std::size_t nv = p.size() / 3;
    double lo[3], hi[3];
    for (int j = 0; j < 3; ++j) {
        lo[j] = hi[j] = p[j];
        for (std::size_t i = 1; i < nv; ++i) {
            lo[j] = std::min(lo[j], p[3 * i + j]);
            hi[j] = std::max(hi[j], p[3 * i + j]);
        }
    }
    std::vector<double> uv(2 * nv);
    for (std::size_t i = 0; i < nv; ++i) {
        double d[3];
        for (int j = 0; j < 3; ++j)
            d[j] = p[3 * i + j] - (lo[j] + hi[j]) / 2;
        d[1] += (hi[1] - lo[1]) * .35;
        const double l = norm3(d[0], d[1], d[2]);
        for (double& x : d)
            x /= l;
        const double r = std::pow(std::acos(std::clamp(d[1], -1.0, 1.0)) / kPi, .8);
        const double h = std::max(std::hypot(d[0], d[2]), 1e-6);
        uv[2 * i] = kPatch[0] + kPatch[2] * r * d[0] / h;
        uv[2 * i + 1] = kPatch[1] + kPatch[2] * r * d[2] / h;
    }
    return uv;
}

void cross(const double* a, const double* b, double* o) {
    o[0] = a[1] * b[2] - a[2] * b[1];
    o[1] = a[2] * b[0] - a[0] * b[2];
    o[2] = a[0] * b[1] - a[1] * b[0];
}

// Tangents along +u; the fourth value is -1 where cross(normal, tangent) follows +v, as in the
// suit's own mesh.
std::vector<double> tangents(const std::vector<double>& p, const std::vector<double>& n, const std::vector<double>& uv,
                             const std::vector<u16>& t) {
    const std::size_t nv = p.size() / 3, nt = t.size() / 3;
    std::vector<double> U(3 * nv, 0.0), V(3 * nv, 0.0), Uv(3 * nt), Vv(3 * nt);
    for (std::size_t j = 0; j < nt; ++j) {
        const std::size_t t0 = t[3 * j], t1 = t[3 * j + 1], t2 = t[3 * j + 2];
        const auto e = sub3(p, t1, t0), f = sub3(p, t2, t0);
        const double a0 = uv[2 * t1] - uv[2 * t0], a1 = uv[2 * t1 + 1] - uv[2 * t0 + 1];
        const double b0 = uv[2 * t2] - uv[2 * t0], b1 = uv[2 * t2 + 1] - uv[2 * t0 + 1];
        double q = a0 * b1 - a1 * b0;
        if (std::fabs(q) < 1e-12)
            q = 1e-12;
        for (int k = 0; k < 3; ++k) {
            Uv[3 * j + k] = (e[k] * b1 - f[k] * a1) / q;
            Vv[3 * j + k] = (f[k] * a0 - e[k] * b0) / q;
        }
    }
    for (int i = 0; i < 3; ++i)
        for (std::size_t j = 0; j < nt; ++j) {
            const std::size_t v = t[3 * j + i];
            for (int k = 0; k < 3; ++k) {
                U[3 * v + k] += Uv[3 * j + k];
                V[3 * v + k] += Vv[3 * j + k];
            }
        }
    std::vector<double> out(4 * nv);
    static const double kZ[3] = {0, 0, 1.};
    for (std::size_t i = 0; i < nv; ++i) {
        double* u = &U[3 * i];
        const double* nn = &n[3 * i];
        const double s = (u[0] * nn[0] + u[1] * nn[1]) + u[2] * nn[2];
        for (int k = 0; k < 3; ++k)
            u[k] = u[k] - nn[k] * s;
        const double l = norm3(u[0], u[1], u[2]);
        double w[3];
        if (l > 1e-6) {
            const double dv = std::max(l, 1e-9);
            for (int k = 0; k < 3; ++k)
                w[k] = u[k] / dv;
        } else {
            cross(nn, kZ, w);
        }
        double cr[3];
        cross(nn, w, cr);
        const double* vv = &V[3 * i];
        const double dot = (cr[0] * vv[0] + cr[1] * vv[1]) + cr[2] * vv[2];
        out[4 * i] = w[0];
        out[4 * i + 1] = w[1];
        out[4 * i + 2] = w[2];
        out[4 * i + 3] = dot > 0 ? -1. : 1.;
    }
    return out;
}

void appHalfBE(Bytes& b, double v) {
    const u16 h = halfFromDouble(v);
    b.push_back(static_cast<u8>(h >> 8));
    b.push_back(static_cast<u8>(h));
}

} // namespace

bool materials(Ctx& c, const std::vector<Block>& HL, std::vector<Bytes>& out) {
    out.clear();
    const Block* x = find(HL, kMat, kHatMat);
    const Block* hat = find(HL, kTex, kHatTex);
    const Block* skull = find(HL, kTex, kSkullTex);
    if (!x || !hat || !skull)
        return c.fail("Mii parts missing");
    const Data d = x->data();
    const u32 e = d.be32(4);
    if (e < 4 || e > d.n)
        return c.fail("cap material");
    auto be = [](u32 v) {
        return Bytes{static_cast<u8>(v >> 24), static_cast<u8>(v >> 16), static_cast<u8>(v >> 8), static_cast<u8>(v)};
    };
    const Bytes old = be(hat->data().be32(0)), neu = be(skull->data().be32(0));
    const Bytes head(d.p, d.p + e);
    int count = 0;
    for (std::size_t i = 0; i + 4 <= head.size();) {
        if (std::equal(old.begin(), old.end(), head.begin() + static_cast<std::ptrdiff_t>(i))) {
            ++count;
            i += 4;
        } else {
            ++i;
        }
    }
    if (count != 1)
        return c.fail("cap texture reference");
    Bytes r = be(matId(kSkullName));
    Bytes body(head.begin() + 4, head.end());
    for (std::size_t i = 0; i + 4 <= body.size();) {
        if (std::equal(old.begin(), old.end(), body.begin() + static_cast<std::ptrdiff_t>(i))) {
            std::copy(neu.begin(), neu.end(), body.begin() + static_cast<std::ptrdiff_t>(i));
            i += 4;
        } else {
            ++i;
        }
    }
    appBytes(r, body);
    appBytes(r, kSkullName);
    r.push_back(0);
    out.push_back(std::move(r));
    return true;
}

bool textures(Ctx& c, const std::vector<Block>& HL, std::vector<const Block*>& out) {
    out.clear();
    const Block* x = find(HL, kTex, kSkullTex);
    if (!x)
        return c.fail("Mii skull texture missing");
    out.push_back(x);
    return true;
}

bool ids(Ctx& c, const std::vector<Block>& HL, std::vector<u32>& out) {
    const Block* suit = find(HL, kMat, kSuitMat);
    if (!suit)
        return c.fail("Mii suit material missing");
    out = {matId(kSkullName), suit->data().be32(0)};
    return true;
}

bool parts(Ctx& c, const std::vector<Block>& HL, Data gpu, std::vector<HeadPart>& out) {
    out.clear();
    auto G = [&](const Block& x) { return gpu.sub(x.g, x.h[5]); };
    // The skull: the one mesh of the electrocution skeleton on the neck joint.
    const Block* x = find(HL, kMod, "se_entity_mii_skeleton.model", true);
    if (!x)
        return c.fail("Mii skeleton missing");
    Model M;
    if (!readModel360(c, x->d, G(*x), M))
        return false;
    std::vector<u32> k;
    for (const Draw& q : M.D)
        if (q.J == kNeck)
            k.push_back(q.mesh);
    if (k.size() != 1)
        return c.fail("skull not found");
    HeadPart skull;
    if (!mesh(c, M, k[0], skull))
        return false;
    for (std::size_t i = 0; i < skull.p.size(); i += 3) {
        skull.p[i] = skull.p[i] * kSkull + 0;
        skull.p[i + 1] = skull.p[i + 1] * kSkull + kDrop;
        skull.p[i + 2] = skull.p[i + 2] * kSkull + 0;
    }
    out.push_back(std::move(skull));

    // The cap, turned so its peak points forward.
    const Block* y = nullptr;
    for (const Block& b : HL)
        if (b.h[0] == kMod && b.d.contains("se_locator_mii_hat_03") && !b.data().contains("_lod1")) {
            y = &b;
            break;
        }
    if (!y)
        return c.fail("Mii cap missing");
    Model C;
    HeadPart cap;
    if (!readModel360(c, y->d, G(*y), C) || !mesh(c, C, 0, cap))
        return false;
    const std::size_t nv = cap.p.size() / 3;
    if (nv < 4)
        return c.fail("cap mesh");
    double mean[3] = {0, 0, 0};
    for (int j = 0; j < 3; ++j) {
        double s = 0;
        for (std::size_t i = 0; i < nv; ++i)
            s += cap.p[3 * i + j];
        mean[j] = s / static_cast<double>(nv);
    }
    std::vector<double> cc(cap.p.size()), neg(nv);
    for (std::size_t i = 0; i < nv; ++i) {
        for (int j = 0; j < 3; ++j)
            cc[3 * i + j] = cap.p[3 * i + j] - mean[j];
        neg[i] = -std::hypot(cc[3 * i], cc[3 * i + 2]);
    }
    std::vector<std::size_t> order(nv);
    for (std::size_t i = 0; i < nv; ++i)
        order[i] = i;
    std::stable_sort(order.begin(), order.end(), [&](std::size_t a, std::size_t b) { return neg[a] < neg[b]; });
    double f[3];
    for (int j = 0; j < 3; ++j) {
        double s = 0;
        for (int i = 0; i < 4; ++i)
            s += cc[3 * order[i] + j];
        f[j] = s / 4.0;
    }
    const double yaw = -std::atan2(f[0], f[2]);
    const double R[3][3] = {{std::cos(yaw), 0, std::sin(yaw)}, {0, 1, 0}, {-std::sin(yaw), 0, std::cos(yaw)}};
    auto rot = [&](const std::vector<double>& a) {
        std::vector<double> o(a.size());
        for (std::size_t i = 0; i < a.size() / 3; ++i)
            for (int j = 0; j < 3; ++j)
                o[3 * i + j] = (a[3 * i] * R[j][0] + a[3 * i + 1] * R[j][1]) + a[3 * i + 2] * R[j][2];
        return o;
    };
    const std::vector<double> cr = rot(cc);
    HeadPart part;
    part.uv = cloth(cr);
    part.p.resize(cr.size());
    const double off[3] = {0, kCapY + kDrop, kCapZ};
    for (std::size_t i = 0; i < nv; ++i)
        for (int j = 0; j < 3; ++j)
            part.p[3 * i + j] = cr[3 * i + j] * kCap + off[j];
    part.n = rot(cap.n);
    part.t = std::move(cap.t);
    out.push_back(std::move(part));
    return c.ok();
}

bool attach(Ctx& c, const std::vector<HeadPart>& P, u32 nmat, Model& M, std::vector<u16>& ibuf) {
    if (M.vbs.empty() || M.dc.empty() || M.ms.empty())
        return c.fail("model without streams");
    const u64 top64 = static_cast<u64>(M.vbs.rbegin()->first) + M.dc.rbegin()->first + 0x100000;
    if (top64 + 0x100 * 16 > 0xffffffffull)
        return c.fail("model too large");
    const u32 top = static_cast<u32>(top64), dk = top;
    M.dc[dk] = {{0, 0, 0, 5, 3, 0, 0}, {1, 0, 0, 4, 4, 1, 0}, {2, 0, 0, 4, 2, 3, 0}};
    // as the suit: tangent and vertex colour too
    M.dc[dk + 1] = {{0, 0, 0, 5, 3, 0, 0}, {1, 0, 0, 4, 4, 1, 0}, {1, 0, 8, 4, 4, 4, 0}, {2, 0, 0, 2, 4, 2, 0},
                    {2, 0, 4, 4, 2, 3, 0}};
    Bytes& g = M.g;
    for (std::size_t i = 0; i < P.size(); ++i) {
        const HeadPart& part = P[i];
        const bool suit = i == 1;
        const u32 vis = suit ? 18 : 17;
        const u32 nv = static_cast<u32>(part.p.size() / 3);
        if (!nv || part.n.size() != 3ull * nv || part.uv.size() != 2ull * nv || part.t.size() % 3)
            return c.fail("head part");
        for (u16 v : part.t)
            if (v >= nv)
                return c.fail("head part");
        std::vector<double> n(part.n.size());
        for (u32 v = 0; v < nv; ++v) {
            const double l = norm3(part.n[3 * v], part.n[3 * v + 1], part.n[3 * v + 2]);
            for (int k = 0; k < 3; ++k)
                n[3 * v + k] = part.n[3 * v + k] / l;
        }
        Bytes pos, N, C;
        std::vector<double> tg;
        if (suit)
            tg = tangents(part.p, n, part.uv, part.t);
        for (u32 v = 0; v < nv; ++v) {
            for (int k = 0; k < 3; ++k) {
                const u32 b = floatBits(static_cast<float>(part.p[3 * v + k]));
                for (int s = 24; s >= 0; s -= 8)
                    pos.push_back(static_cast<u8>(b >> s));
            }
            for (int k = 0; k < 3; ++k)
                appHalfBE(N, n[3 * v + k]);
            appHalfBE(N, 1.0);
            if (suit) {
                for (int k = 0; k < 4; ++k)
                    appHalfBE(N, tg[4 * v + k]);
                for (int k = 0; k < 4; ++k)
                    C.push_back(255);
            }
            appHalfBE(C, part.uv[2 * v]);
            appHalfBE(C, part.uv[2 * v + 1]);
        }
        Mesh m;
        const Bytes* streams[3] = {&pos, &N, &C};
        for (int j = 0; j < 3; ++j) {
            alignTo(g, 4);
            const u32 key = top + 0x100 * static_cast<u32>(i * 4 + j + 1);
            M.vbs[key] = VB{{0, 0, 1, nv, static_cast<u32>(streams[j]->size() / nv), 0, static_cast<u32>(g.size())}};
            m.vb[j] = key;
            appBytes(g, *streams[j]);
        }
        double lo[3], hi[3];
        for (int k = 0; k < 3; ++k) {
            lo[k] = hi[k] = part.p[k];
            for (u32 v = 1; v < nv; ++v) {
                lo[k] = std::min(lo[k], part.p[3 * v + k]);
                hi[k] = std::max(hi[k], part.p[3 * v + k]);
            }
        }
        const u32 k = static_cast<u32>(M.ms.size());
        m.base = 0;
        m.istart = static_cast<u32>(ibuf.size());
        m.decl = dk + (suit ? 1 : 0);
        m.ib = M.ms[0].ib;
        for (int q = 0; q < 3; ++q) {
            m.box[q] = (lo[q] + hi[q]) / 2;
            m.box[3 + q] = (hi[q] - lo[q]) / 2;
        }
        m.box[6] = 0.;
        m.ni = static_cast<u32>(part.t.size());
        m.nv = nv;
        M.ms.push_back(std::move(m));
        ibuf.insert(ibuf.end(), part.t.begin(), part.t.end());
        std::vector<u32> lods;
        for (const Draw& q : M.D)
            if (std::find(lods.begin(), lods.end(), q.lod) == lods.end())
                lods.push_back(q.lod);
        std::sort(lods.begin(), lods.end());
        for (u32 l : lods) {
            std::size_t at = 0;
            bool any = false;
            for (std::size_t z = 0; z < M.D.size(); ++z)
                if (M.D[z].vis == vis && M.D[z].lod == l) {
                    at = z + 1;
                    any = true;
                }
            if (!any)
                return c.fail("no draw to follow");
            Draw d;
            d.mesh = k;
            d.A = kNeck;
            d.J = kNeck;
            d.mat = nmat + static_cast<u32>(i);
            d.vis = vis;
            d.lod = l;
            M.D.insert(M.D.begin() + static_cast<std::ptrdiff_t>(at), d);
        }
    }
    return c.ok();
}

} // namespace tl::racers::miihead
