// Scene nodes, animations and skeletons: byte swaps by field size (avatarimport nodes.py, anim.py).

#include "racers/convert.h"

#include <algorithm>
#include <utility>

namespace tl::racers {

namespace {

struct NodeType {
    u32 t, head;
};
constexpr NodeType kHead[] = {{0x7e3f80a, 224}, {0xb692bdd, 208}, {0x941231b, 224}, {0x95ed9fa, 240},
                              {0x9830022, 144}, {0x2a8c3a5, 192}, {0x7b0aae, 144},  {0xec545d9, 224},
                              {0x454183d, 448}, {0xe090cf7, 640}, {0x1728227, 128}, {0x6da5672, 288}};

u32 headOf(u32 t) {
    for (const NodeType& n : kHead)
        if (n.t == t)
            return n.head;
    return 0;
}

std::vector<u32> revOf(u32 t) {
    switch (t) {
    case 0x7e3f80a: case 0xb692bdd: case 0x941231b: case 0x6da5672: return {192};
    case 0x95ed9fa: return {192, 232};
    case 0xec545d9: return {192, 208};
    case 0x454183d: return {192, 208, 324};
    case 0xe090cf7: return {200};
    default: return {};
    }
}

// Bit fields: the console packs them from the top bit down, PC from the bottom up.
struct BitField {
    u32 t, at;
    std::vector<int> w;
};
const std::vector<BitField>& bitFields() {
    static const std::vector<BitField> f = [] {
        std::vector<BitField> v;
        for (u32 t : {0x941231bu, 0xb692bddu, 0x7e3f80au, 0x95ed9fau, 0xec545d9u, 0x454183du, 0x6da5672u})
            v.push_back({t, 196, {1, 10, 1, 10}});
        v.push_back({0xe090cf7, 284, {1, 1, 1, 8, 8, 8, 1, 1, 1, 1, 1}});
        v.push_back({0xe090cf7, 328, {4, 4, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 2, 1, 1, 1, 1, 4}});
        return v;
    }();
    return f;
}

bool bits(Ctx& c, u32 v, const std::vector<int>& widths, u32& out) {
    out = 0;
    int pos = 0;
    for (int w : widths) {
        const u32 f = (v >> (32 - pos - w)) & ((1u << w) - 1);
        out |= f << pos;
        pos += w;
    }
    if (pos < 32 && (v & ((1u << (32 - pos)) - 1)))
        return c.fail("bits beyond the known fields");
    return true;
}

u32 rev32(u32 v) {
    u32 r = 0;
    for (int i = 0; i < 32; ++i)
        if (v >> i & 1)
            r |= 1u << (31 - i);
    return r;
}

// Swap 32-bit (or 16-bit) words in [a, b).
bool w32(Ctx& c, Bytes& o, Data d, std::size_t a, std::size_t b) {
    if (b < a || !d.check(a, b - a))
        return c.fail("block range");
    for (std::size_t i = a; i + 4 <= b; i += 4)
        put32(o, i, d.be32(i), &c.bad);
    return (b - a) % 4 == 0 || c.fail("block range");
}
bool w16(Ctx& c, Bytes& o, Data d, std::size_t a, std::size_t b) {
    if (b < a || !d.check(a, b - a))
        return c.fail("block range");
    for (std::size_t i = a; i + 2 <= b; i += 2) {
        const u16 v = d.be16(i);
        o[i] = static_cast<u8>(v);
        o[i + 1] = static_cast<u8>(v >> 8);
    }
    return (b - a) % 2 == 0 || c.fail("block range");
}

} // namespace

bool isNodeType(u32 t) { return headOf(t) != 0; }

bool convNode(Ctx& c, u32 t, Data d, const Relocs& R, Bytes& o) {
    const u32 H = headOf(t);
    if (!d.check(0, H))
        return c.fail("node size");
    o = d.bytes();
    for (u32 i = 0; i < H; i += 4)
        put32(o, i, d.be32(i));
    std::vector<u32> rv{12, 16};
    for (u32 x : revOf(t))
        rv.push_back(x);
    for (u32 i : rv)
        put32(o, i, rev32(d.be32(i)));
    o[112] = d.u8at(113);
    o[113] = d.u8at(112);
    o[114] = d.u8at(115);
    o[115] = d.u8at(114);
    for (const BitField& f : bitFields()) {
        if (f.t != t)
            continue;
        u32 v;
        if (!bits(c, d.be32(f.at), f.w, v))
            return false;
        put32(o, f.at, v, &c.bad);
    }
    for (auto [i, k] : R)
        if (i >= H) {
            if (!d.check(i, 4))
                return c.fail("node pointer");
            put32(o, i, d.be32(i));
        }
    if (R.count(64)) {
        const u32 a = d.be32(64);
        if (!d.check(a, 4))
            return c.fail("node pointer");
        put32(o, a, d.be32(a));
    }
    return true;
}

bool convAnim(Ctx& c, Data d, Bytes& o) {
    o = d.bytes();
    const u32 B = d.be32(12);
    if (!d.check(B, 8) || std::memcmp(d.p + B, "ANIM", 4) || d.be32(B + 4) > (1u << 20))
        return c.fail("not an animation");
    if (!w32(c, o, d, 0, B + 0x14) || !w16(c, o, d, B + 0x14, B + 0x2c) || !w16(c, o, d, B + 0x30, B + 0x40))
        return false;
    u32 f[8];
    for (int i = 0; i < 8; ++i)
        f[i] = d.be16(B + 0x30 + 2 * static_cast<u32>(i));
    const u32 X = B + 0x30, n = d.be16(B + 0x1a);
    const u32 u = B + 0x38 + f[4], r = X + f[0];
    if (!w32(c, o, d, B + 0x40, u) || !w16(c, o, d, u, r))
        return false;
    const u32 t = (X + f[5] + 15) / 16 * 16;
    if (!w32(c, o, d, t, t + 16 * n))
        return false;
    for (u32 i = 0; i < n; ++i) {
        const u32 a = B + d.be32(t + 16 * i + 12);
        if (!w16(c, o, d, a, a + 0x28))
            return false;
    }
    return c.ok();
}

bool convSkel(Ctx& c, Data d, const Relocs& R, Bytes& o) {
    o = d.bytes();
    const u32 B = d.be32(12);
    if (!d.check(B, 4) || std::memcmp(d.p + B, "SKEL", 4))
        return c.fail("not a skeleton");
    bool any = false;
    u32 s = 0;
    for (auto [p, k] : R)
        if (k == 0 && (p == 4 || p >= B)) {
            const u32 v = d.be32(p);
            s = any ? std::min(s, v) : v;
            any = true;
        }
    if (!any)
        return c.fail("skeleton without pointers");
    s -= s % 4;
    if (!w32(c, o, d, 0, s) || !w16(c, o, d, B + 8, B + 12))
        return false;
    const u32 a = B + 0x14 + d.be32(B + 0x14), b = B + 0x1c + d.be32(B + 0x1c);
    return w16(c, o, d, a, b) && c.ok();
}

} // namespace tl::racers
