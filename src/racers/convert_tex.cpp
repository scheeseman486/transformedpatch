// Xbox 360 texture block -> PC texture block, a DDS file with every mip level
// (avatarimport x3tex.py and the DDS writer of tex2.py).

#include "racers/convert.h"

namespace tl::racers {

namespace {

struct Format {
    u32 fmt, bpb, wf;  // 360 format, bytes per block, Wii U format number (decides the DDS form)
};
constexpr Format kFormats[] = {{0x12, 8, 0x31}, {0x33, 8, 0x31}, {0x13, 16, 0x32}, {0x14, 16, 0x33},
                               {0x35, 16, 0x33}, {0x06, 4, 0x1a}, {0x32, 4, 0x1a}};

int log2c(i64 v) {
    if (v <= 1)
        return 0;
    int n = 0;
    for (u64 x = static_cast<u64>(v - 1); x; x >>= 1)
        ++n;
    return n;
}
i64 up(i64 v, i64 q) { return (v + q - 1) / q * q; }

// Byte offset of block (x, y) in a tiled surface.
i64 tiled(i64 x, i64 y, i64 pitch, i64 bpb) {
    const i64 al = (pitch + 31) & ~i64(31);
    const i64 lb = (bpb >> 2) + ((bpb >> 1) >> (bpb >> 2));
    const i64 mac = ((x >> 5) + (y >> 5) * (al >> 5)) << (lb + 7);
    const i64 mic = ((x & 7) + ((y & 6) << 2)) << lb;
    const i64 o = mac + ((mic & ~i64(15)) << 1) + (mic & 15) + ((y & 8) << (3 + lb)) + ((y & 1) << 4);
    return ((o & ~i64(511)) << 3) + ((o & 448) << 2) + (o & 63) + ((y & 16) << 7) +
           (((((y & 8) >> 2) + (x >> 3)) & 3) << 6);
}

} // namespace

bool convTexture(Ctx& c, Data d, Data g, Bytes& cpu, Bytes& gpu, RelocList& r) {
    u32 f[6];
    for (int i = 0; i < 6; ++i)
        f[i] = d.be32(0x44 + 4 * static_cast<u32>(i));
    const u32 fmt = f[1] & 63, end = (f[1] >> 6) & 3, dim = (f[5] >> 9) & 3, packed = (f[5] >> 11) & 1;
    const Format* F = nullptr;
    for (const Format& x : kFormats)
        if (x.fmt == fmt)
            F = &x;
    if (!F)
        return c.fail("texture format");
    if (!(f[0] >> 31))
        return c.fail("linear texture");
    if (end == 3)
        return c.fail("texture byte order");
    const i64 bpb = F->bpb, bs = (bpb != 4 || F->wf != 0x1a) ? 4 : 1;
    const i64 w = (f[2] & 0x1fff) + 1, h = ((f[2] >> 13) & 0x1fff) + 1;
    const int n = dim == 3 ? 6 : 1;
    const u32 mips = d.be32(0x1c);
    const i64 mb = f[5] & ~u32(0xfff), pitch = ((f[0] >> 22) & 0x1ff) * 32 / bs;
    if (static_cast<u32>(w) != d.be32(12) || static_cast<u32>(h) != d.be32(16))
        return c.fail("texture size");
    if (mips == 0 || mips > 16)
        return c.fail("texture levels");
    const int lw = log2c(w), lh = log2c(h);
    auto size = [&](i64 l) {
        return std::pair<i64, i64>{std::max<i64>((i64(1) << lw) >> l, 1), std::max<i64>((i64(1) << lh) >> l, 1)};
    };
    const i64 tail = packed ? std::max(0, std::min(lw, lh) - 4) : 99;
    const int group = end == 1 ? 2 : end == 2 ? 4 : 1;
    std::vector<std::vector<Bytes>> faces;
    i64 p = 0, sl = 0;  // carried from level to level, as in the original
    for (int z = 0; z < n; ++z) {
        std::vector<Bytes> out;
        for (i64 l = 0; l < static_cast<i64>(mips); ++l) {
            const i64 ww = std::max<i64>(1, w >> l), hh = std::max<i64>(1, h >> l);
            const i64 bw = (ww + bs - 1) / bs, bh = (hh + bs - 1) / bs;
            i64 x = 0, y = 0, base;
            const i64 q = std::min(l, tail);
            if (l == 0) {
                p = pitch;
                sl = up(p * up((h + bs - 1) / bs, 32) * bpb, 4096);
                base = sl * z;
            } else {
                base = mb;
                for (i64 i = 1; i <= q; ++i) {
                    auto [sw, sh] = size(i);
                    p = up((sw + bs - 1) / bs, 32);
                    sl = up(p * up((sh + bs - 1) / bs, 32) * bpb, 4096);
                    if (i < q)
                        base += sl * n;
                }
                base += sl * z;
            }
            if (l >= tail && !(l == 0 && tail > 0)) {
                if (l == 0)
                    p = pitch;
                const i64 k = l - tail;
                if (k < 3) {
                    if (lw > lh)
                        y = 16 >> k;
                    else
                        x = 16 >> k;
                } else if (lw > lh) {
                    x = (i64(1) << (lw - tail)) >> (k - 2);
                } else {
                    y = (i64(1) << (lh - tail)) >> (k - 2);
                }
                x /= bs;
                y /= bs;
            }
            Bytes lev(static_cast<std::size_t>(bw * bh * bpb));
            u8* o = lev.data();
            for (i64 yy = 0; yy < bh; ++yy)
                for (i64 xx = 0; xx < bw; ++xx) {
                    const i64 src = tiled(xx + x, yy + y, p, bpb) + base;
                    if (src < 0 || !g.check(static_cast<std::size_t>(src), static_cast<std::size_t>(bpb)))
                        return c.fail("texture data cut short");
                    const u8* s = g.p + src;
                    for (i64 b = 0; b < bpb; b += group)
                        for (int j = 0; j < group; ++j)
                            o[b + j] = s[b + group - 1 - j];
                    o += bpb;
                }
            out.push_back(std::move(lev));
        }
        faces.push_back(std::move(out));
    }

    // The DDS file. RGBA8 is swapped twice in the original (to RGBA, then to BGRA): unchanged.
    Bytes D;
    const bool bc = F->wf != 0x1a, cube = n == 6, many = mips > 1;
    for (u32 v : {0x20534444u, 124u, many ? 0xa1007u : 0x81007u, static_cast<u32>(h), static_cast<u32>(w),
                  static_cast<u32>(faces[0][0].size()), 0u, many ? mips : 0u})
        app32(D, v);
    appZeros(D, 44);
    if (bc) {
        app32(D, 32);
        app32(D, 4);
        const char* fcc = F->wf == 0x31 ? "DXT1" : F->wf == 0x32 ? "DXT3" : "DXT5";
        appBytes(D, std::string_view(fcc, 4));
        appZeros(D, 20);
    } else {
        for (u32 v : {32u, 0x41u, 0u, 32u, 0xff0000u, 0xff00u, 0xffu, 0xff000000u})
            app32(D, v);
    }
    for (u32 v : {many ? 0x401008u : 0x1008u, cube ? 0xfe00u : 0u, 0u, 0u, 0u})
        app32(D, v);
    for (const auto& face : faces)
        for (const Bytes& l : face)
            appBytes(D, l);

    const std::string_view nm = d.cstr(d.be32(4));
    cpu.assign(0x44, 0);
    for (u32 i = 0; i < 0x28; i += 4)
        put32(cpu, i, d.be32(i));
    put32(cpu, 4, 0x44);
    put32(cpu, 0x3c, static_cast<u32>(D.size()));
    put32(cpu, 0x40, 0);
    appBytes(cpu, nm);
    cpu.push_back(0);
    gpu = std::move(D);
    r = {{4, 0}, {36, 0}, {64, 16}};
    return c.ok() || c.fail("texture block cut short");
}

} // namespace tl::racers
