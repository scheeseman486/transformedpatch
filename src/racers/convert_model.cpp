// Models: the Xbox 360 model block read into a neutral form (avatarimport x3model.py), then
// written as a PC model block (conv_model.py).

#include "racers/convert.h"

#include <algorithm>
#include <cmath>
#include <set>

namespace tl::racers {

namespace {

u32 elemSize(u8 t, bool& ok) {
    switch (t) {
    case 5: return 4;
    case 4: return 2;
    case 2: case 0: return 1;
    default: ok = false; return 1;
    }
}

void beHalf(Bytes& b, double v) {
    const u16 h = halfFromDouble(v);
    b.push_back(static_cast<u8>(h >> 8));
    b.push_back(static_cast<u8>(h));
}
void beFloat(Bytes& b, float f) {
    const u32 v = floatBits(f);
    for (int s = 24; s >= 0; s -= 8)
        b.push_back(static_cast<u8>(v >> s));
}

} // namespace

bool readModel360(Ctx& c, Data d, Data src, Model& M) {
    const u32 b = d.be32(12);
    M.h.assign(30, 0);
    for (u32 i = 0; i < 30; ++i)
        M.h[i] = d.be32(b + 4 * i);
    const auto& h = M.h;
    M.g = src.bytes();
    Bytes& g = M.g;
    std::vector<u32> dcOrder;  // insertion order of the layouts
    if (h[9] > 4096)
        return c.fail("mesh count");
    for (u32 k = 0; k < h[9]; ++k) {
        u32 v[16];
        for (u32 i = 0; i < 16; ++i)
            v[i] = d.be32(h[10] + 0x40 * k + 4 * i);
        if (v[1] != 3 || v[4] != 1)
            return c.fail("primitive");
        Mesh m;
        m.mat = v[0];
        m.base = v[2];
        m.istart = v[3];
        m.decl = v[6];
        m.vb[0] = v[7];
        m.vb[1] = v[8];
        m.vb[2] = v[9];
        m.ib = v[10];
        for (u32 i = 0; i < 7; ++i)
            m.box[i] = d.bef32(v[5] + 4 * i);
        m.ni = d.be32(v[5] + 28);
        m.x = d.be32(v[5] + 32);
        m.nv = d.be32(v[5] + 36);
        m.y = d.be32(v[5] + 40);
        for (u32 o : {m.vb[0], m.vb[1], m.vb[2], m.ib})
            if (o && !M.vbs.count(o)) {
                VB x{{0, 0, 1, d.be32(o + 12), d.be32(o + 16), 0, d.be32(o + 56)}};
                M.vbs[o] = x;
            }
        if (!M.dc.count(m.decl)) {
            const u32 n = d.be32(m.decl + 12), p = d.be32(m.decl + 16);
            if (n > 64)
                return c.fail("vertex layout");
            std::vector<Elem> e;
            for (u32 i = 0; i < n; ++i) {
                const u32 q = p + 8 * i;
                e.push_back({d.u8at(q), d.u8at(q + 1), d.be16(q + 2), d.u8at(q + 4), d.u8at(q + 5), d.u8at(q + 6),
                             d.u8at(q + 7)});
            }
            M.dc[m.decl] = e;
            dcOrder.push_back(m.decl);
        }
        if (v[11]) {
            const u32 n = m.nv;
            if (!src.check(v[12], static_cast<std::size_t>(n) * 8) || !src.check(v[13], static_cast<std::size_t>(n) * 4))
                return c.fail("bone weights");
            m.hasBones = true;
            m.weights.resize(static_cast<std::size_t>(n) * 4);
            m.bones.resize(static_cast<std::size_t>(n) * 4);
            for (u32 i = 0; i < n; ++i) {
                double w[4];
                for (u32 j = 0; j < 4; ++j)
                    w[j] = halfToDouble(src.be16(v[12] + 8 * i + 2 * j));
                const double s = std::max(((w[0] + w[1]) + w[2]) + w[3], 1e-9);
                for (u32 j = 0; j < 4; ++j) {
                    m.weights[4 * i + j] = static_cast<float>(w[j] / s);
                    m.bones[4 * i + j] = w[j] > 0 ? src.u8at(v[13] + 4 * i + j) : -1;
                }
            }
        }
        M.ms.push_back(std::move(m));
    }

    // 10:10:10 normals -> four halves, as on PC.
    std::set<u32> packed;
    std::vector<u32> wide;  // in insertion order
    for (u32 o : dcOrder) {
        std::vector<Elem>& e = M.dc[o];
        std::vector<const Elem*> P;
        for (const Elem& x : e)
            if (x.t == 6)
                P.push_back(&x);
        if (P.empty())
            continue;
        if (P.size() > 1 || P[0]->off || P[0]->n != 1)
            return c.fail("packed normal layout");
        const u8 t = P[0]->s;
        packed.insert(o);
        std::vector<Elem> ne;
        for (const Elem& x : e) {
            if (x.t == 6)
                ne.push_back({x.s, x.f, 0, 4, 4, x.u, x.z});
            else
                ne.push_back({x.s, x.f, static_cast<u16>(x.s == t ? x.off + 4 : x.off), x.t, x.n, x.u, x.z});
        }
        e = ne;
        for (const Mesh& m : M.ms)
            if (m.decl == o && std::find(wide.begin(), wide.end(), m.vb[t]) == wide.end())
                wide.push_back(m.vb[t]);
    }
    for (const Mesh& m : M.ms)
        if (!packed.count(m.decl))
            for (u32 x : m.vb)
                if (std::find(wide.begin(), wide.end(), x) != wide.end())
                    return c.fail("stream read both ways");
    for (u32 o : wide) {
        auto it = M.vbs.find(o);
        if (it == M.vbs.end())
            return c.fail("vertex stream");
        VB& v = it->second;
        const u32 n = v.v[3], st = v.v[4];
        bool bad = false;
        const Bytes old(g);
        const Data r(old, &bad);
        if (st < 4 || !r.check(v.v[6], static_cast<std::size_t>(n) * st))
            return c.fail("vertex stream cut short");
        alignTo(g, 16);
        const u32 at = static_cast<u32>(g.size());
        for (u32 i = 0; i < n; ++i) {
            const std::size_t row = v.v[6] + static_cast<std::size_t>(i) * st;
            const u32 x = r.be32(row);
            for (int k : {0, 10, 20}) {
                const int s = std::max(static_cast<int>(((x >> k) & 1023) ^ 512) - 512, -511);
                beHalf(g, s / 511.);
            }
            beHalf(g, 1.0);
            appBytes(g, old.data() + row + 4, st - 4);
        }
        v.v[4] = st + 4;
        v.v[6] = at;
    }

    // Vertex colours: ARGB -> RGBA.
    std::set<u32> colourStreams;
    for (const Mesh& m : M.ms)
        for (const Elem& x : M.dc[m.decl])
            if (x.t == 2 && x.s < 3)
                colourStreams.insert(m.vb[x.s]);
    for (u32 o : colourStreams) {
        std::set<std::pair<u32, u32>> q;
        for (const Mesh& m : M.ms)
            for (const Elem& x : M.dc[m.decl])
                if (x.t == 2 && x.s < 3 && m.vb[x.s] == o)
                    q.insert({x.off, M.vbs[o].v[4]});
        if (q.size() != 1)
            return c.fail("colour layout");
        const auto [off, st] = *q.begin();
        const VB& v = M.vbs[o];
        const u64 n = v.v[3], a0 = v.v[6];
        if (a0 + n * st > g.size() || off + 4 > st)
            return c.fail("colour stream");
        for (u64 i = 0; i < n; ++i) {
            u8* p = g.data() + a0 + i * st + off;
            const u8 t0 = p[0];
            p[0] = p[1];
            p[1] = p[2];
            p[2] = p[3];
            p[3] = t0;
        }
    }

    // Animated meshes: position, normal, tangent as four floats, as on PC.
    std::set<u32> skA, rigA;
    for (const Mesh& m : M.ms)
        for (int s = 0; s < 2; ++s)
            (m.hasBones ? skA : rigA).insert(m.vb[s]);
    for (u32 x : skA)
        if (rigA.count(x))
            return c.fail("stream shared by animated and rigid meshes");
    std::map<u32, std::vector<Elem>> done;
    std::vector<std::pair<u32, std::vector<Elem>>> newDecl;
    for (const Mesh& m : M.ms) {
        if (!m.hasBones)
            continue;
        const std::vector<Elem> e = M.dc[m.decl];
        std::vector<Elem> n2;
        for (int s = 0; s < 2; ++s) {
            std::vector<Elem> es;
            for (const Elem& x : e)
                if (x.s == s)
                    es.push_back(x);
            std::stable_sort(es.begin(), es.end(), [](const Elem& a, const Elem& b2) { return a.off < b2.off; });
            auto vit = M.vbs.find(m.vb[s]);
            if (vit == M.vbs.end())
                return c.fail("animated stream");
            VB& v = vit->second;
            for (const Elem& x : es)
                if (!((x.t == 5 && x.n == 3) || (x.t == 4 && x.n == 4) || (x.t == 5 && x.n == 4)))
                    return c.fail("animated layout");
            auto dit = done.find(m.vb[s]);
            if (dit == done.end()) {
                done[m.vb[s]] = es;
                const u32 n = v.v[3], st = v.v[4];
                const Bytes old(g);
                bool bad = false;
                const Data r(old, &bad);
                if (!r.check(v.v[6], static_cast<std::size_t>(n) * st))
                    return c.fail("animated stream cut short");
                alignTo(g, 16);
                const u32 at = static_cast<u32>(g.size());
                for (u32 i = 0; i < n; ++i) {
                    const std::size_t row = v.v[6] + static_cast<std::size_t>(i) * st;
                    for (const Elem& x : es) {
                        if (x.off + x.n * (x.t == 5 ? 4u : 2u) > st)
                            return c.fail("animated layout");
                        for (u32 j = 0; j < 4; ++j) {
                            float f = 1.0f;
                            if (j < x.n)
                                f = x.t == 5 ? r.bef32(row + x.off + 4 * j)
                                             : static_cast<float>(halfToDouble(r.be16(row + x.off + 2 * j)));
                            beFloat(g, f);
                        }
                    }
                }
                v.v[4] = 16 * static_cast<u32>(es.size());
                v.v[6] = at;
            } else if (!(dit->second == es)) {
                return c.fail("stream read two ways");
            }
            for (std::size_t i = 0; i < es.size(); ++i)
                n2.push_back({es[i].s, es[i].f, static_cast<u16>(16 * i), 5, 4, es[i].u, es[i].z});
        }
        for (const Elem& x : e)
            if (x.s > 1)
                n2.push_back(x);
        newDecl.push_back({m.decl, n2});
    }
    for (auto& [k, v] : newDecl)
        M.dc[k] = v;

    // The draw list.
    u32 o = h[11];
    bool haveCur = false, havePal = false;
    u32 cur[4] = {}, pal[3] = {};
    for (int guard = 0; o < h[13] && guard < 100000; ++guard) {
        const u32 op = d.be16(o), sz = d.be16(o + 2);
        if (op == 0 || op == 2 || sz < 4)
            break;
        if (op == 10) {
            const u32 J = d.be16(o + 4), A = d.be16(o + 6), ref = d.be16(o + 8), lod = d.be16(o + 10),
                      vis = d.be32(o + 12);
            cur[0] = A;
            cur[1] = J;
            cur[2] = vis;
            cur[3] = ref != 0xffff ? lod : 0;
            haveCur = true;
            havePal = false;
        } else if (op == 11) {
            pal[0] = d.be32(o + 4);   // n
            pal[1] = d.be32(o + 20);  // mo
            pal[2] = d.be32(o + 16);  // io
            havePal = true;
        } else if (op == 1) {
            if (!haveCur)
                return c.fail("draw before its state");
            Draw x;
            x.mesh = d.be16(o + 4);
            auto f = [](u32 z) { return z == 0xffff ? 0xffffffffu : z; };
            x.A = f(cur[0]);
            x.J = f(cur[1]);
            x.mat = d.be32(o + 8);
            x.vis = cur[2];
            x.lod = cur[3];
            if (havePal) {
                x.skinned = true;
                x.skinN = pal[0];
                x.skinMo = pal[1];
                x.skinIo = pal[2];
            }
            M.D.push_back(x);
        } else if (op != 5 && op != 13) {
            return c.fail("draw op");
        }
        o += sz;
    }
    M.h[25] = M.h[11];  // palettes are counted from the draw list
    return c.ok() || c.fail("model cut short");
}

namespace {

struct Out {
    Bytes b;
    RelocList r;
    bool* bad;
    void u32at(std::size_t o, u32 v) { put32(b, o, v, bad); }
    void ptr(std::size_t o, std::size_t v, u32 k = 0) {
        u32at(o, static_cast<u32>(v));
        r.push_back({static_cast<u32>(o), k});
    }
};

// Byte-swaps each vertex element in place by its size. Pieces that overlap without being the
// same piece would make the result depend on the order of the elements: refused.
bool swapStream(Ctx& c, Data raw, u32 stride, const std::set<std::tuple<u32, u32, u32>>& els, Bytes& out) {
    if (!stride || raw.n % stride)
        return c.fail("vertex stream size");
    std::vector<u32> piece(stride, 0);  // size of the piece starting here, 0 if none
    std::vector<u8> owned(stride, 0);
    for (auto [off, t, n] : els) {
        bool ok = true;
        const u32 z = elemSize(static_cast<u8>(t), ok);
        if (!ok)
            return c.fail("vertex element type");
        for (u32 i = 0; i < n; ++i) {
            const u32 p = off + i * z;
            if (p + z > stride)
                return c.fail("vertex element past the stride");
            if (piece[p] == z)
                continue;  // the same piece again
            for (u32 j = 0; j < z; ++j)
                if (owned[p + j])
                    return c.fail("overlapping vertex elements");
            piece[p] = z;
            for (u32 j = 0; j < z; ++j)
                owned[p + j] = 1;
        }
    }
    for (u8 x : owned)
        if (!x)
            return c.fail("vertex bytes without a type");
    out = raw.bytes();
    const std::size_t rows = raw.n / stride;
    for (std::size_t row = 0; row < rows; ++row)
        for (u32 p = 0; p < stride; ++p)
            if (piece[p] > 1)
                std::reverse(out.begin() + static_cast<std::ptrdiff_t>(row * stride + p),
                             out.begin() + static_cast<std::ptrdiff_t>(row * stride + p + piece[p]));
    return true;
}

} // namespace

bool convModel(Ctx& c, Data d, Data gin, const Relocs& R, const Extra* extra, Bytes& cpu, Bytes& gpu, RelocList& rel) {
    auto I = [&](u32 o) { return d.be32(o); };
    const u32 b = I(12);
    Model M;
    if (!readModel360(c, d, gin, M))
        return false;
    auto& h = M.h;
    if (M.D.size() != h[9])
        return c.fail("draws and meshes differ");
    if (M.ms.empty())
        return c.fail("model without meshes");
    std::vector<u32> add;
    auto ibIt = M.vbs.find(M.ms[0].ib);
    if (ibIt == M.vbs.end())
        return c.fail("index buffer");
    std::vector<u16> ibuf;
    {
        const VB& ib = ibIt->second;
        bool bad = false;
        const Data g(M.g, &bad);
        if (!g.check(ib.v[6], static_cast<std::size_t>(ib.v[3]) * 2))
            return c.fail("index buffer cut short");
        ibuf.resize(ib.v[3]);
        for (u32 i = 0; i < ib.v[3]; ++i)
            ibuf[i] = g.be16(ib.v[6] + 2 * i);
    }
    if (extra) {
        add = extra->ids;
        if (!miihead::attach(c, extra->parts, I(0x40), M, ibuf))
            return false;
        h[9] = static_cast<u32>(M.D.size());
        h[18] = static_cast<u32>(M.vbs.size()) - 1;
        h[20] = static_cast<u32>(M.dc.size());
    }
    for (const Draw& x : M.D)
        if (x.mesh >= M.ms.size())
            return c.fail("draw mesh");
    const Bytes& g = M.g;
    Out O{{}, {}, &c.bad};
    Bytes& B = O.b;
    Bytes G;
    const std::string_view name = d.cstr(I(4));

    // Front: id, name, bounds, material ids, room for bone matrices, the name.
    const u32 nmat = I(0x40);
    if (nmat > 4096)
        return c.fail("material count");
    const u32 wf = 0x60 + 4 * nmat;
    const u32 front = wf + 4 * static_cast<u32>(add.size());
    if (I(0x44) != 0x60)
        return c.fail("material list");
    appZeros(B, front);
    for (u32 o = 0; o < wf; o += 4)
        O.u32at(o, I(o));
    if (!add.empty() && !R.count(0x60))
        return c.fail("material list relocation");
    for (std::size_t i = 0; i < add.size(); ++i)
        O.ptr(wf + 4 * i, add[i], R.at(0x60));
    O.u32at(0x40, nmat + static_cast<u32>(add.size()));
    for (u32 o = 0; o < wf; o += 4) {
        auto it = R.find(o);
        if (it == R.end())
            continue;
        const u32 k = it->second;
        if (k == 0 && (o == 4 || o == 12 || o == 0x44 || o == 0x58 || o == 0x5c))
            O.r.push_back({o, 0});
        else if (k != 0)
            O.r.push_back({o, k});
        else
            return c.fail("front pointer");
    }
    u32 pal = 0;
    for (const Draw& x : M.D)
        if (x.skinned)
            pal += 0x40 + 0x40 * x.skinN;
    if (I(0x50) != 1)
        return c.fail("instances");
    O.u32at(0x54, pal);
    O.u32at(0x58, 0);
    if (pal) {
        alignTo(B, 16);
        O.u32at(0x58, static_cast<u32>(B.size()));
        appZeros(B, pal);
        if (std::find(O.r.begin(), O.r.end(), std::pair<u32, u32>{0x58, 0}) == O.r.end())
            O.r.push_back({0x58, 0});
    }
    O.u32at(4, static_cast<u32>(B.size()));
    appBytes(B, name);
    B.push_back(0);
    alignTo(B, 4);

    // Header.
    const u32 H = static_cast<u32>(B.size());
    O.u32at(12, H);
    appZeros(B, 0x68);
    alignTo(B, 16);
    for (u32 i : {0u, 2u, 4u, 5u, 6u, 7u, 8u, 9u, 14u, 15u, 16u, 18u, 20u})
        O.u32at(H + 4 * i, h[i]);
    O.u32at(H + 12, h[3]);
    if (auto it = R.find(b + 12); it != R.end())
        O.r.push_back({H + 12, it->second});
    else if (h[3])
        return c.fail("skeleton without relocation");
    O.ptr(H + 68, H);

    // Meshes, bounds, skin weights.
    const u32 M0 = static_cast<u32>(B.size());
    O.ptr(H + 40, M0);
    appZeros(B, 0x38 * M.D.size());
    u32 ibase = 0;
    std::vector<u16> allidx;
    std::vector<std::pair<u32, const Mesh*>> fix;
    for (std::size_t k = 0; k < M.D.size(); ++k) {
        const Draw& x = M.D[k];
        const Mesh& m = M.ms[x.mesh];
        const u32 o = M0 + 0x38 * static_cast<u32>(k);
        if (m.raw0 != 3 || m.raw3 != 1)
            return c.fail("primitive");
        alignTo(B, 4);
        const u32 q[5] = {3, x.mat, m.base, ibase, 1};
        for (u32 i = 0; i < 5; ++i)
            O.u32at(o + 4 * i, q[i]);
        O.ptr(o + 20, B.size());
        for (double v : m.box)
            appf32(B, static_cast<float>(v));
        for (u32 v : {m.ni, m.x, m.nv, m.y})
            app32(B, v);
        if (static_cast<u64>(m.istart) + m.ni > ibuf.size())
            return c.fail("index range");
        for (u32 i = 0; i < m.ni; ++i) {
            const u16 v = ibuf[m.istart + i];
            if (v >= m.nv)
                return c.fail("index range");
            allidx.push_back(v);
        }
        ibase += m.ni;
        fix.push_back({o, &m});
        if (x.skinned && m.hasBones) {  // Xbox 360
            O.ptr(o + 44, B.size());
            for (float w : m.weights)
                appf32(B, w);
            alignTo(B, 16);
            O.ptr(o + 48, B.size());
            for (int q2 : m.bones)
                app32(B, static_cast<u32>(q2));
        } else if (x.skinned) {
            return c.fail("skinned mesh without weights");
        }
    }

    // The draw list.
    alignTo(B, 16);
    const u32 T = static_cast<u32>(B.size());
    O.ptr(H + 44, T);
    Bytes ops;
    auto op = [&](u32 code, std::initializer_list<u32> a) {
        app16(ops, static_cast<u16>(code));
        app16(ops, static_cast<u16>(4 + 4 * a.size()));
        for (u32 v : a)
            app32(ops, v);
    };
    u32 nl = 0;
    for (const Draw& x : M.D)
        nl = std::max(nl, x.lod + 1);
    double whole[12];
    for (u32 i = 0; i < 12; ++i)
        whole[i] = d.bef32(h[13] + 4 * i);
    if (extra) {  // room for the head
        double cc[3], e[3], lo[3], hi[3];
        for (int i = 0; i < 3; ++i) {
            cc[i] = whole[4 + i];
            e[i] = whole[8 + i];
            lo[i] = cc[i] - e[i];
            hi[i] = cc[i] + e[i];
        }
        hi[1] = extra->top;
        for (int i = 0; i < 3; ++i) {
            cc[i] = (lo[i] + hi[i]) / 2;
            e[i] = (hi[i] - lo[i]) / 2;
        }
        const double nrm = std::sqrt((e[0] * e[0] + e[1] * e[1]) + e[2] * e[2]);
        const double w2[12] = {cc[0], cc[1], cc[2], nrm, cc[0], cc[1], cc[2], 1.0, e[0], e[1], e[2], 0.0};
        std::copy(w2, w2 + 12, whole);
        for (u32 i = 0; i < 12; ++i)
            putf32(B, 0x10 + 4 * i, static_cast<float>(whole[i]), &c.bad);
    }
    std::vector<const double*> bounds{whole};
    if (nl > 1) {
        bounds.push_back(whole);
        std::vector<double> th;
        if (nl == 2)
            th = {.2};
        else if (nl == 3)
            th = {.2, .1};
        else
            return c.fail("detail levels");
        auto f = [](double z) { return floatBits(static_cast<float>(z)); };
        std::vector<u32> a{nl << 16, 0xffff0001};
        for (u32 i = 0; i < nl; ++i) {
            a.push_back(f(i < th.size() ? th[i] : 0.0));
            a.push_back(i == 0 ? f(1e8) : f(th[i - 1]));
            a.push_back(i);
        }
        app16(ops, 5);
        app16(ops, static_cast<u16>(4 + 4 * a.size()));
        for (u32 v : a)
            app32(ops, v);
    }
    const u32 ref = nl > 1 ? 0 : 0xffff;
    std::vector<std::pair<u32, std::size_t>> pats;  // (patch position, draw)
    std::vector<std::pair<u32, const Draw*>> ti;
    u32 pbase = 0;
    for (std::size_t k = 0; k < M.D.size(); ++k) {
        const Draw& x = M.D[k];
        const std::size_t s = ops.size();
        const u32 A = x.A == 0xffffffff ? 0xffff : x.A, J = x.J == 0xffffffff ? 0xffff : x.J;
        if (x.vis != 17 && x.vis != 18 && x.vis != 20)
            return c.fail("pass");
        op(10, {A << 16 | J, nl > 1 ? ((x.lod << 16) | ref) : 0xffffu, x.vis, 0, 0});
        if (x.skinned) {
            const u32 n = x.skinN;
            pats.push_back({static_cast<u32>(ops.size() + 8), k});
            op(13, {0x20002, 0, pbase});
            ti.push_back({static_cast<u32>(ops.size() + 16), &x});
            op(11, {n, pbase + 0x18, pbase + 0x40, 0, 0});
            pbase += 0x40 + 0x40 * n;
        }
        op(1, {(x.skinned ? 0xffffu : J) << 16 | static_cast<u32>(k), x.mat, x.skinned ? pbase : 0, 0});
        put32(ops, s + 20, static_cast<u32>(ops.size()));
    }
    app32(ops, 2);
    for (auto [p, k] : pats) {
        const Mesh& m = M.ms[M.D[k].mesh];
        put32(ops, p, static_cast<u32>(ops.size()));
        for (int s = 0; s < 2; ++s) {
            auto it = M.vbs.find(m.vb[s]);
            if (it == M.vbs.end())
                return c.fail("skinned stream");
            app16(ops, static_cast<u16>(m.nv));
            app16(ops, static_cast<u16>(it->second.v[4]));
        }
    }
    alignTo(ops, 16);
    for (auto [p, x] : ti) {
        const u32 n = x->skinN;
        const u32 mo = static_cast<u32>(ops.size());
        for (u32 i = 0; i < 16 * n; ++i)
            app32(ops, d.be32(h[25] + x->skinMo + 4 * i));
        const u32 io = static_cast<u32>(ops.size());
        for (u32 i = 0; i < n; ++i)
            app16(ops, d.be16(h[25] + x->skinIo + 2 * i));
        alignTo(ops, 16);
        put32(ops, p, io);
        put32(ops, p + 4, mo);
    }
    appBytes(B, ops);
    alignTo(B, 16);
    O.u32at(H + 48, static_cast<u32>(bounds.size()));
    O.ptr(H + 52, B.size());
    for (const double* z : bounds)
        for (int i = 0; i < 12; ++i)
            appf32(B, static_cast<float>(z[i]));

    // The second name.
    O.ptr(H + 4, B.size());
    appBytes(B, d.cstr(h[1]));
    B.push_back(0);
    alignTo(B, 4);

    // Vertex streams, layouts, indices.
    std::set<u32> sk, rigid, ibs;
    for (const Draw& x : M.D) {
        const Mesh& m = M.ms[x.mesh];
        for (int s = 0; s < 3; ++s)
            if (m.vb[s])
                (x.skinned ? sk : rigid).insert(m.vb[s]);
    }
    for (u32 x : rigid)
        if (sk.count(x))
            return c.fail("stream shared by skinned and rigid meshes");
    for (const Mesh& m : M.ms)
        ibs.insert(m.ib);
    std::vector<u32> vs;
    for (auto& [o, v] : M.vbs)
        if (!ibs.count(o))
            vs.push_back(o);
    std::map<u32, std::set<std::tuple<u32, u32, u32>>> els;
    for (const Mesh& m : M.ms)
        for (const Elem& x : M.dc[m.decl])
            if (x.s < 3)
                els[m.vb[x.s]].insert({x.off, x.t, x.n});
            else
                return c.fail("vertex stream number");
    const u32 V0 = static_cast<u32>(B.size());
    O.ptr(H + 76, V0);
    std::map<u32, u32> vo;
    std::map<u32, Bytes> dat;
    bool gbad = false;
    const Data gd(g, &gbad);
    for (std::size_t i = 0; i < vs.size(); ++i) {
        const u32 o = vs[i];
        const VB& v = M.vbs[o];
        vo[o] = V0 + 0x2c * static_cast<u32>(i);
        const std::size_t len = static_cast<std::size_t>(v.v[3]) * v.v[4];
        if (els.count(o)) {
            if (!gd.check(v.v[6], len))
                return c.fail("vertex stream cut short");
            if (!swapStream(c, gd.sub(v.v[6], len), v.v[4], els[o], dat[o]))
                return false;
        } else {
            dat[o] = Bytes(len, 0);
        }
    }
    appZeros(B, 0x2c * vs.size());
    for (u32 o : vs) {
        const u32 p = vo[o];
        const VB& v = M.vbs[o];
        O.u32at(p + 8, 1);
        O.u32at(p + 12, v.v[3]);
        O.u32at(p + 16, v.v[4]);
        O.ptr(p + 20, p);
        O.u32at(p + 28, 0x10);
        if (sk.count(o)) {
            alignTo(B, 4);
            O.ptr(p + 24, B.size());
            appBytes(B, dat[o]);
        } else {
            alignTo(G, 4);
            O.ptr(p + 24, G.size(), 16);
            appBytes(G, dat[o]);
        }
    }
    alignTo(B, 4);
    const u32 D0 = static_cast<u32>(B.size());
    O.ptr(H + 84, D0);
    appZeros(B, 0x1c * M.dc.size());
    std::map<u32, u32> dp;
    {
        u32 i = 0;
        for (auto& [o, e] : M.dc) {
            const u32 p = D0 + 0x1c * i++;
            dp[o] = p;
            O.u32at(p + 8, 1);
            O.u32at(p + 12, static_cast<u32>(e.size()));
            O.ptr(p + 16, B.size());
            O.ptr(p + 20, p);
            for (const Elem& x : e) {
                B.push_back(x.s);
                B.push_back(0);
                app16(B, x.off);
                B.push_back(x.t);
                B.push_back(x.n);
                B.push_back(x.u);
                B.push_back(x.z);
            }
        }
    }
    const u32 P = static_cast<u32>(B.size());
    O.ptr(H + 88, P);
    appZeros(B, 0x2c);
    O.u32at(P + 8, 1);
    O.u32at(P + 12, static_cast<u32>(allidx.size()));
    O.u32at(P + 16, 2);
    O.ptr(P + 20, P);
    O.u32at(P + 28, 0x10);
    alignTo(G, 4);
    O.ptr(P + 24, G.size(), 16);
    for (u16 v : allidx)
        app16(G, v);
    for (auto [o, m] : fix) {
        O.ptr(o + 24, dp[m->decl]);
        for (int i = 0; i < 3; ++i)
            if (m->vb[i])
                O.ptr(o + 28 + 4 * static_cast<u32>(i), vo[m->vb[i]]);
        O.ptr(o + 40, P);
    }
    cpu = std::move(B);
    gpu = std::move(G);
    rel = std::move(O.r);
    std::sort(rel.begin(), rel.end());
    return c.ok() || c.fail("model cut short");
}

} // namespace tl::racers
