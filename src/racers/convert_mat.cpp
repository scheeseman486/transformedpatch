// Materials (avatarimport conv_mat.py, mat.py) and the rebuilt tint paint shader
// (tintshader.py, sm3.py).

#include "racers/convert.h"

#include <algorithm>
#include <set>

namespace tl::racers {

const ShaderMap& shaderMap360() {
    // Learned from the packages both versions have (avatarimport x3map.py): shader ids only.
    static const ShaderMap m{{
        {0x0276cbe6, 0x98cf6f5f}, {0x05d30dbc, 0x05d30dbc}, {0x1036beaa, 0xae0d1004}, {0x116047c2, 0x173fb0dc},
        {0x11ec5726, 0x11ec5726}, {0x1283200e, 0xd38cf0bc}, {0x129c40c4, 0x129c40c4}, {0x1466c140, 0x3e81671a},
        {0x1657f98d, 0xae060bd7}, {0x16a30eca, 0xc4edaac6}, {0x1cb3fe2e, 0x64a256ad}, {0x1cbb12e2, 0x1cbb12e2},
        {0x1e2cfe6a, 0x1e2cfe6a}, {0x20589356, 0x20589356}, {0x28293d31, 0xb821356e}, {0x299351bd, 0x895fdb28},
        {0x2a52c4b9, 0xf1fc3035}, {0x2a81f7c5, 0x2a81f7c5}, {0x2e05d49a, 0x20486945}, {0x2e262af7, 0x2e262af7},
        {0x2e54fc51, 0x2e54fc51}, {0x306fab0d, 0xcdd84048}, {0x3bc6d2b2, 0xd3c63fd6}, {0x3e6f707d, 0xd9407a28},
        {0x42bfbabb, 0x906e865f}, {0x4d042541, 0xf9b1f654}, {0x4ecd6e44, 0x21037416}, {0x503646dc, 0xf544f079},
        {0x51ffa4bf, 0xc137e524}, {0x52b961a2, 0x52b961a2}, {0x545c057c, 0x3594963e}, {0x5500322f, 0x0fae4886},
        {0x5529f540, 0x43aa6daf}, {0x5820a8b0, 0x5820a8b0}, {0x5a35bbcf, 0x51fad643}, {0x6665287e, 0x7303c8af},
        {0x6946f4d3, 0x086d4dbe}, {0x6be5a8c5, 0xb0bae185}, {0x6f0d6e2f, 0x9a1139a0}, {0x747120ee, 0xb5189e3c},
        {0x7604c960, 0x6ed0b45f}, {0x813c8554, 0x813c8554}, {0x83725c60, 0x83725c60}, {0x89a6f5d7, 0x86f555f4},
        {0x8aa2fe69, 0x74080fa5}, {0x8d424958, 0xcf335cd1}, {0x8f7c13d5, 0x35db18a1}, {0x91a1fd34, 0x91a1fd34},
        {0x950f4d25, 0x950f4d25}, {0x99302c78, 0xa5d9985a}, {0x9baf1940, 0x090fc44a}, {0x9c309a57, 0x8cefd4ad},
        {0xa32a6377, 0xc6464be5}, {0xa43511f7, 0xa43511f7}, {0xa546b8de, 0xa546b8de}, {0xa6afd315, 0xbacd267f},
        {0xaa378208, 0x9fe8eb67}, {0xaab60d07, 0xaab60d07}, {0xbb893477, 0x16295754}, {0xc0b513a3, 0x1a8ba656},
        {0xc7afb9db, 0xced7f41a}, {0xc9143389, 0xc9143389}, {0xc934dd6f, 0xc934dd6f}, {0xc9934081, 0x97b388f0},
        {0xc9d76d8c, 0x5debb1f5}, {0xd028df39, 0x3ac20e19}, {0xe098a940, 0xed9ab71d}, {0xe588624c, 0xe588624c},
        {0xe615e696, 0x3cc0d11f}, {0xe67de63e, 0x2847fe9e}, {0xe7c83f31, 0xe7c83f31}, {0xe908373f, 0xf82b4997},
        {0xe9ed3866, 0x292eaaa7}, {0xf30dfb27, 0x9d3b546d}, {0xf332bcbd, 0x6ff3abb6}, {0xf5844c52, 0xf5844c52},
        {0xf8c5f6ed, 0xf8c5f6ed}, {0xfcdf0373, 0xfcdf0373}, {0xfe29a1ab, 0xfe29a1ab},
    }};
    return m;
}

namespace {

struct MatTex {
    u32 h, id, slot, smp, raw6, at;
    std::string name;
};
struct Mat {
    u32 id, shader, ntex;
    u32 state[12];
    std::vector<MatTex> tex;
};

Mat parse(Data d, bool big) {
    Mat m{};
    auto I = [&](u32 o) { return d.u32e(big, o); };
    m.id = I(0);
    m.shader = I(12);
    const u32 s = I(0x18);
    for (u32 i = 0; i < 12; ++i)
        m.state[i] = I(s + 4 * i);
    m.ntex = I(0x20);
    std::vector<u32> ps;
    auto addp = [&](u32 v) {
        if (v && std::find(ps.begin(), ps.end(), v) == ps.end())
            ps.push_back(v);
    };
    addp(I(0x24));
    for (u32 o = 0x2c; o < 0x4c; o += 4)
        addp(I(o));
    for (u32 p : ps)
        m.tex.push_back({I(p), I(p + 12), I(p + 16), I(p + 20), I(p + 24), p, std::string(d.cstr(I(p + 4)))});
    return m;
}

struct Cb {
    u32 key, p;
    u32 v[10];
};
bool cbs(Ctx& c, Data d, bool big, std::vector<Cb>& out) {
    out.clear();
    const u32 n = d.u32e(big, 0x4c);
    std::vector<u32> ps;
    for (u32 o = 0x50; o < 0x74; o += 4) {
        const u32 p = d.u32e(big, o);
        if (p && std::find(ps.begin(), ps.end(), p) == ps.end())
            ps.push_back(p);
    }
    for (u32 p : ps) {
        Cb e{};
        e.p = p;
        for (u32 i = 0; i < 10; ++i)
            e.v[i] = d.u32e(big, p + 4 * i);
        e.key = e.v[5];
        auto it = std::find_if(out.begin(), out.end(), [&](const Cb& x) { return x.key == e.key; });
        if (it != out.end())
            *it = e;  // a dict: the value changes, the place doesn't
        else
            out.push_back(e);
    }
    if (out.size() != n)
        return c.fail("buffer count");
    return true;
}

bool state(Ctx& c, const u32 (&v)[12], u32 (&out)[12]) {
    const u32 w = v[0];
    auto n = [&](int i) { return (w >> i) & 15; };
    u32 lo = w & 0xfffff, o = n(28) | n(24) << 4 | n(20) << 8;
    static const u32 kBits[][2] = {{4, 0x20}, {8, 0x10}, {0x10, 8}, {0x20, 4}, {0x100, 2}};
    for (auto& ab : kBits)
        if (lo & ab[0]) {
            o |= ab[1] << 24;
            lo &= ~ab[0];
        }
    auto m = [](u32 x, u32& r) {
        if (x == 0) r = 0;
        else if (x == 0x00cffffe) r = 0xbfffde00;
        else return false;
        return true;
    };
    auto f = [](u32 x, u32& r) {
        if (x == 0) r = 0;
        else if (x == 0xf0000000) r = 0xf;
        else if (x == 0xffffffff) r = 0xffffffff;
        else return false;
        return true;
    };
    u32 m1 = 0, f4[4] = {};
    bool ok = !lo && m(v[1], m1) && !v[2] && !v[3];
    for (int i = 8; i < 12; ++i)
        ok = ok && !v[i];
    for (int i = 0; i < 4; ++i)
        ok = ok && f(v[4 + i], f4[i]);
    if (!ok)
        return c.fail("render state");
    const u32 r[12] = {o, m1, 0, 0, f4[0], f4[1], f4[2], f4[3], 0, 0, 0, 0};
    std::copy(r, r + 12, out);
    return true;
}

bool sampler(Ctx& c, u32 v, u32& out) {
    const u32 lo = v >> 16;
    u32 hi;
    if (lo == 0x0054) hi = 0x00;
    else if (lo == 0x4954) hi = 0x92;
    else if (lo == 0x4854) hi = 0x12;
    else return c.fail("sampler");
    const u32 k = (v >> 12) & 15;
    if (k != 1 && k != 3)
        return c.fail("sampler");
    out = 0x5400 | hi | ((k & 2 ? 0x0cu : 0x08u) << 16);
    return true;
}

} // namespace

bool convMaterial(Ctx& c, Data d, Data tpl, const Relocs& TR, const ShaderMap& shm, bool own, u32 ownId,
                  u32 ownBase, Bytes& o, RelocList& r) {
    const Mat w = parse(d, true), p = parse(tpl, false);
    if ((own ? ownBase : shm.get(w.shader)) != p.shader)
        return c.fail("template shader");
    const u32 n = tpl.le32(4);
    o = tpl.sub(0, n).bytes();
    auto put = [&](u32 a, u32 v) { put32(o, a, v, &c.bad); };
    auto w4 = [&](u32 a) { return d.be32(a); };
    put(0, w.id);
    if (own)
        put(12, ownId);
    for (u32 a : {8u, 0x28u})
        put(a, w4(a));
    if (w.ntex != p.ntex || w.tex.size() != w.ntex)
        return c.fail("texture count");
    u32 st[12];
    if (!state(c, w.state, st))
        return false;
    const u32 q = tpl.le32(0x18);
    for (u32 i = 0; i < 12; ++i)
        put(q + 4 * i, st[i]);
    for (const MatTex& t : w.tex) {
        const MatTex* u = nullptr;
        for (const MatTex& x : p.tex)
            if (x.h == t.h)
                u = &x;  // the last one wins, as in a dict
        if (!u)
            return c.fail("texture slot " + t.name);
        u32 smp;
        if (!sampler(c, t.smp, smp))
            return false;
        put(u->at + 12, t.id);
        put(u->at + 16, t.slot);
        put(u->at + 20, smp);
        put(u->at + 24, t.raw6);
    }
    std::vector<Cb> a, b;
    if (!cbs(c, d, true, a) || !cbs(c, tpl, false, b))
        return false;
    std::set<u32> ka, kb;
    for (const Cb& x : a)
        ka.insert(x.key);
    for (const Cb& x : b)
        kb.insert(x.key);
    if (ka != kb)
        return c.fail("buffer names");
    for (const Cb& x : a) {
        const Cb& y = *std::find_if(b.begin(), b.end(), [&](const Cb& z) { return z.key == x.key; });
        const u32* vw = x.v;
        const u32* vp = y.v;
        if (own && x.key == 0) {  // tint paint: gAlbedoTint (last here) takes gMetalNoise's place (first)
            if (vw[6] != 80 || vp[6] != 64)
                return c.fail("tint buffer size");
            const u32 from[4] = {4, 1, 2, 3};
            for (u32 i = 0; i < 4; ++i)
                for (u32 z = 0; z < 16; z += 4)
                    put(vp[8] + 16 * i + z, w4(vw[8] + 16 * from[i] + z));
            continue;
        }
        if (vw[6] != vp[6])
            return c.fail("buffer size");
        if (!vw[8] != !vp[8])
            return c.fail("buffer data");
        if (vw[8])
            for (u32 i = 0; i < vw[6]; i += 4)
                put(vp[8] + i, w4(vw[8] + i));
    }
    appBytes(o, d.cstr(w4(4)));
    o.push_back(0);
    alignTo(o, 4);
    r = sorted(TR);
    return c.ok() || c.fail("material cut short");
}

// --- the tint shader -----------------------------------------------------------------------------

namespace {

struct Ins {
    std::size_t i;
    u32 op, t;
    std::vector<u32> a;
};
u32 rtype(u32 t) { return ((t >> 28) & 7) | ((t >> 8) & 0x18); }

// Shader model 3 tokens: version, instructions, index of the end token.
bool ins(Data b, std::vector<u32>& D, std::vector<Ins>& L, std::size_t& end) {
    D.clear();
    L.clear();
    for (std::size_t o = 0; o + 4 <= b.n; o += 4)
        D.push_back(b.le32(o));
    std::size_t i = 1;
    while (true) {
        if (i >= D.size())
            return false;
        if (D[i] == 0xffff)
            break;
        const u32 t = D[i], op = t & 0xffff;
        const std::size_t n = op == 0xfffe ? (t >> 16) & 0x7fff : (t >> 24) & 15;
        if (i + 1 + n > D.size())
            return false;
        L.push_back({i, op, t, std::vector<u32>(D.begin() + static_cast<std::ptrdiff_t>(i + 1),
                                                D.begin() + static_cast<std::ptrdiff_t>(i + 1 + n))});
        i += 1 + n;
    }
    end = i;
    return !D.empty();
}

struct Const {
    char set;
    u32 reg, count;
};
std::map<std::string, Const> ctab(Data b, const std::vector<Ins>& L) {
    std::map<std::string, Const> C;
    for (const Ins& x : L) {
        if (x.op != 0xfffe || x.a.empty() || x.a[0] != 0x42415443)  // "CTAB"
            continue;
        const std::size_t B = (x.i + 2) * 4;
        const u32 n = b.le32(B + 12), inf = b.le32(B + 16);
        for (u32 k = 0; k < n && !*b.bad; ++k) {
            const std::size_t e = B + inf + 20 * k;
            const u32 nm = b.le32(e);
            const u32 rs = b.le16(e + 4), ri = b.le16(e + 6), rc = b.le16(e + 8);
            C[std::string(b.cstr(B + nm))] = {rs < 4 ? "bics"[rs] : '?', ri, rc};
        }
    }
    return C;
}

// One ps_3_0 program. Returns false on error; `patched` is empty if the program has no gMetalNoise.
bool patch(Ctx& c, const Bytes& prog, Bytes& patched) {
    patched.clear();
    bool bad = false;
    const Data b(prog, &bad);
    std::vector<u32> D;
    std::vector<Ins> L;
    std::size_t e;
    if (!ins(b, D, L, e))
        return c.fail("shader program");
    const auto C = ctab(b, L);
    if (bad)
        return c.fail("shader constants");
    auto mn = C.find("gMetalNoise");
    if (mn == C.end())
        return true;
    auto gg = C.find("gGradient");
    if (gg == C.end())
        return c.fail("shader without gGradient");
    const u32 n = mn->second.reg, g = gg->second.reg;
    if (D[0] != 0xffff0300 || mn->second.set != 'c' || n != 4)
        return c.fail("unexpected shader");
    using RN = std::pair<u32, u32>;
    auto rn = [](u32 x) { return RN{rtype(x), x & 2047}; };
    u32 tmp = 0;
    bool anyUsed = false;
    for (const Ins& x : L)
        if (x.op != 0xfffe && x.op != 81 && x.op != 48)
            for (u32 v : x.a)
                if (rtype(v) == 0) {
                    tmp = std::max(tmp, v & 2047);
                    anyUsed = true;
                }
    if (!anyUsed)
        return c.fail("shader registers");
    tmp += 1;
    if (tmp > 31)
        return c.fail("no free register");
    std::set<u32> vc;  // vertex colour inputs
    for (const Ins& x : L)
        if (x.op == 31 && x.a.size() > 1 && rtype(x.a[1]) == 1 && (x.a[0] & 31) == 10)
            vc.insert(x.a[1] & 2047);
    std::vector<u32> out{D[0]};
    int noise = 0, paint = 0;
    bool haveGrad = false;
    u32 grad = 0;
    for (const Ins& x : L) {
        const std::vector<u32>& a = x.a;
        std::vector<u32> w{x.t};
        w.insert(w.end(), a.begin(), a.end());
        if (x.op == 0xfffe) {
            out.insert(out.end(), w.begin(), w.end());
            continue;
        }
        if (x.op != 81 && x.op != 48 && x.op != 31) {
            std::vector<std::size_t> k;
            for (std::size_t j = 1; j < a.size(); ++j)
                if (rn(a[j]) == RN{2, n})
                    k.push_back(j);
            if (!k.empty() && x.op == 5 && k.size() == 1) {  // noise * gMetalNoise.x  ->  s - s = 0
                if (a.size() < 3)
                    return c.fail("shader operands");
                const u32 s = a[3 - k[0]];
                w = {(x.t & ~u32(0xffff)) | 2, a[0], s, s ^ 0x01000000};
                ++noise;
                if (((s >> 24) & 15) > 1)
                    return c.fail("source modifier");
            } else if (!k.empty() && x.op == 4) {
                ++noise;  // the falloff: multiplies the zero above
            } else if (!k.empty()) {
                return c.fail("unexpected use of gMetalNoise");
            }
        }
        out.insert(out.end(), w.begin(), w.end());
        if (x.op == 66 && a.size() > 2 && rtype(a[2]) == 10 && (a[2] & 2047) == g) {
            grad = a[0] & 2047;
            haveGrad = true;
        } else if (x.op == 5 && haveGrad && a.size() > 2 && rtype(a[0]) == 0 && rn(a[1]) != rn(a[2]) &&
                   ((a[0] >> 16) & 7) == 7) {
            auto okSrc = [&](u32 v) {
                const RN r = rn(v);
                return r == RN{0, grad} || (r.first == 1 && vc.count(r.second));
            };
            if (okSrc(a[1]) && okSrc(a[2])) {
                const u32 d = a[0] & 2047, dst = 0x80000000 | (a[0] & 0x000f0000 & 0x00070000), src = 0x80e40000;
                for (u32 v : {0x03000005u, dst | tmp, src | d, 0xa0e40000u | n})  // mul tmp.xyz, paint, gAlbedoTint
                    out.push_back(v);
                for (u32 v : {0x04000012u, dst | d, 0xa0ff0000u | n, src | tmp, src | d})  // lrp paint.xyz, ...
                    out.push_back(v);
                ++paint;
                haveGrad = false;
            }
        }
    }
    out.push_back(0xffff);
    if (paint != 1 || noise != 2)
        return c.fail("paint lines");
    Bytes r;
    for (u32 v : out)
        app32(r, v);
    static constexpr std::string_view kOld{"gMetalNoise\0", 12}, kNew{"gAlbedoTint\0", 12};
    std::string_view rs(reinterpret_cast<const char*>(r.data()), r.size());
    const std::size_t at = rs.find(kOld);
    if (at == std::string_view::npos || rs.find(kOld, at + 1) != std::string_view::npos)
        return c.fail("constant name");
    std::memcpy(r.data() + at, kNew.data(), kNew.size());
    patched = std::move(r);
    return true;
}

} // namespace

bool tintShader(Ctx& c, const Bytes& din, const Bytes& g, const Relocs& R, Bytes& outD, Bytes& outG) {
    static constexpr std::string_view kName = "carpaint_gradient_overlay_nonoise_tint_dse.shader";
    Bytes d = din;
    bool bad = false;
    auto I = [&](u32 o) { return Data(d, &bad).le32(o); };
    if (I(0) != kTintBase)
        return c.fail("wrong base shader");
    std::vector<std::pair<u32, u32>> P;
    for (auto [o, k] : R)
        if (k == 16)
            P.push_back({I(o), o});
    std::sort(P.begin(), P.end());
    Bytes G;
    const Data gd(g, &bad);
    for (auto [a, o] : P) {
        std::vector<u32> D;
        std::vector<Ins> L;
        std::size_t e;
        if (!ins(gd.from(a), D, L, e) || I(o - 4) != e * 4 + 4)
            return c.fail("program size");
        Bytes b = gd.sub(a, I(o - 4)).bytes();
        if (b.size() >= 4 && b[0] == 0 && b[1] == 3 && b[2] == 0xff && b[3] == 0xff) {
            Bytes q;
            if (!patch(c, b, q))
                return false;
            if (!q.empty())
                b = std::move(q);
        }
        alignTo(G, 32);
        put32(d, o - 4, static_cast<u32>(b.size()), &c.bad);
        put32(d, o, static_cast<u32>(G.size()), &c.bad);
        appBytes(G, b);
    }
    const u32 s = I(4);
    put32(d, 0, kTintShader, &c.bad);
    if (s > d.size())
        return c.fail("shader name");
    std::size_t endName = d.size();
    while (endName > s && d[endName - 1] == 0)
        --endName;
    if (std::find(d.begin() + s, d.begin() + static_cast<std::ptrdiff_t>(endName), 0) !=
        d.begin() + static_cast<std::ptrdiff_t>(endName))
        return c.fail("name is not last");
    outD.assign(d.begin(), d.begin() + s);
    appBytes(outD, kName);
    outD.push_back(0);
    outG = std::move(G);
    return !bad && c.ok();
}

} // namespace tl::racers
