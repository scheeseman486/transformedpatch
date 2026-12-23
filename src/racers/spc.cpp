#include "racers/spc.h"

namespace tl::racers {

std::vector<Block> blocks(Data b, bool big) {
    std::vector<Block> L;
    std::size_t o = 0;
    u32 g = 0;
    while (o + 32 <= b.n) {
        Block x;
        for (int i = 0; i < 8; ++i)
            x.h[i] = b.u32e(big, o + 4 * static_cast<std::size_t>(i));
        if (x.h[2] < 32)
            break;
        x.d = b.sub(o + 32, x.h[2] - 32);
        x.g = g;
        x.o = static_cast<u32>(o);
        L.push_back(x);
        o += x.h[2];
        g += x.h[4];
    }
    return L;
}

Relocs relmap(const std::vector<Block>& L, std::size_t k, bool big) {
    Relocs r;
    if (k + 1 >= L.size() || L[k + 1].h[0] != kRel)
        return r;
    const Data& d = L[k + 1].d;
    const u32 n = d.u32e(big, 0);
    if (static_cast<u64>(n) * 8 + 4 > d.n) {
        if (d.bad)
            *d.bad = true;
        return r;
    }
    for (u32 i = 0; i < n; ++i)
        r[d.u32e(big, 4 + 8 * i)] = d.u32e(big, 8 + 8 * i);
    return r;
}

RelocList sorted(const Relocs& r) { return RelocList(r.begin(), r.end()); }

void PackageOut::add(u32 type, u32 flag, const Bytes& d, const Bytes& g, const RelocList& R) {
    const u32 cc = roundUp(static_cast<u32>(d.size()) + 32, 128), gc = roundUp(static_cast<u32>(g.size()), 256);
    for (u32 v : {type, 34u, cc, static_cast<u32>(d.size()), gc, static_cast<u32>(g.size()), 0u, flag})
        app32(cpu, v);
    appBytes(cpu, d);
    appZeros(cpu, cc - 32 - d.size());
    appBytes(gpu, g);
    appZeros(gpu, gc - g.size());
    Bytes r;
    app32(r, static_cast<u32>(R.size()));
    for (auto [a, b] : R) {
        app32(r, a);
        app32(r, b);
    }
    const u32 rc = roundUp(static_cast<u32>(r.size()) + 32, 128);
    for (u32 v : {kRel, 0u, rc, static_cast<u32>(r.size()), 0u, 0u, 0u, 0u})
        app32(cpu, v);
    appBytes(cpu, r);
    appZeros(cpu, rc - 32 - r.size());
}

u32 jenkins(std::string_view s) {
    auto mix = [](u32& a, u32& b, u32& c) {
        a -= b + c; a ^= c >> 13;
        b -= c + a; b ^= a << 8;
        c -= a + b; c ^= b >> 13;
        a -= b + c; a ^= c >> 12;
        b -= c + a; b ^= a << 16;
        c -= a + b; c ^= b >> 5;
        a -= b + c; a ^= c >> 3;
        b -= c + a; b ^= a << 10;
        c -= a + b; c ^= b >> 15;
    };
    auto at = [&](std::size_t i) -> u32 { return i < s.size() ? static_cast<u8>(s[i]) : 0u; };
    auto word = [&](std::size_t i) { return at(i) | at(i + 1) << 8 | at(i + 2) << 16 | at(i + 3) << 24; };
    u32 a = 0x9e3779b9, b = 0x9e3779b9, c = 0x4c11db7;
    const std::size_t n = s.size();
    std::size_t i = 0;
    while (n - i >= 12) {
        a += word(i);
        b += word(i + 4);
        c += word(i + 8);
        mix(a, b, c);
        i += 12;
    }
    c += static_cast<u32>(n);
    a += word(i);
    b += word(i + 4);
    if (n - i > 8)
        c += at(i + 8) << 8 | at(i + 9) << 16 | at(i + 10) << 24;
    mix(a, b, c);
    return c;
}

} // namespace tl::racers
