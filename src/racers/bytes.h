#pragma once
// Byte helpers for the racer import (docs/PLAN.md §6, Racers). Console data is big-endian,
// PC data little-endian. Reads are bounds-checked: a read past the end returns 0 and marks
// the data damaged, so bad input never crashes the launcher; the caller checks `bad`.

#include <cstddef>
#include <cstdint>
#include <cstring>
#include <string>
#include <string_view>
#include <vector>

namespace tl::racers {

using u8 = std::uint8_t;
using u16 = std::uint16_t;
using u32 = std::uint32_t;
using u64 = std::uint64_t;
using i64 = std::int64_t;
using Bytes = std::vector<u8>;

// A view of bytes that remembers where to report a read out of range.
struct Data {
    const u8* p = nullptr;
    std::size_t n = 0;
    bool* bad = nullptr;

    Data() = default;
    Data(const u8* p_, std::size_t n_, bool* bad_) : p(p_), n(n_), bad(bad_) {}
    Data(const Bytes& b, bool* bad_) : p(b.data()), n(b.size()), bad(bad_) {}

    bool has(std::size_t o, std::size_t k) const { return o <= n && k <= n - o; }
    bool check(std::size_t o, std::size_t k) const {
        if (has(o, k))
            return true;
        if (bad)
            *bad = true;
        return false;
    }
    // Python slicing: clamped to the data.
    Data sub(std::size_t o, std::size_t k) const {
        if (o > n)
            o = n;
        if (k > n - o)
            k = n - o;
        return {p + o, k, bad};
    }
    Data from(std::size_t o) const { return sub(o, n); }
    Bytes bytes() const { return Bytes(p, p + n); }
    Bytes bytes(std::size_t o, std::size_t k) const {
        if (!check(o, k))
            return {};
        return Bytes(p + o, p + o + k);
    }

    u8 u8at(std::size_t o) const { return check(o, 1) ? p[o] : 0; }
    u16 be16(std::size_t o) const { return check(o, 2) ? static_cast<u16>(p[o] << 8 | p[o + 1]) : 0; }
    u16 le16(std::size_t o) const { return check(o, 2) ? static_cast<u16>(p[o] | p[o + 1] << 8) : 0; }
    u32 be32(std::size_t o) const {
        return check(o, 4) ? static_cast<u32>(p[o]) << 24 | static_cast<u32>(p[o + 1]) << 16 |
                                 static_cast<u32>(p[o + 2]) << 8 | p[o + 3]
                           : 0;
    }
    u32 le32(std::size_t o) const {
        return check(o, 4) ? static_cast<u32>(p[o + 3]) << 24 | static_cast<u32>(p[o + 2]) << 16 |
                                 static_cast<u32>(p[o + 1]) << 8 | p[o]
                           : 0;
    }
    u32 u32e(bool big, std::size_t o) const { return big ? be32(o) : le32(o); }
    u16 u16e(bool big, std::size_t o) const { return big ? be16(o) : le16(o); }
    float bef32(std::size_t o) const {
        const u32 v = be32(o);
        float f;
        std::memcpy(&f, &v, 4);
        return f;
    }
    // The NUL-terminated string at `o` (without the NUL). A missing NUL marks the data bad.
    std::string_view cstr(std::size_t o) const {
        if (!check(o, 1))
            return {};
        const void* z = std::memchr(p + o, 0, n - o);
        if (!z) {
            if (bad)
                *bad = true;
            return {};
        }
        return {reinterpret_cast<const char*>(p + o), static_cast<std::size_t>(static_cast<const u8*>(z) - (p + o))};
    }
    bool contains(std::string_view s) const {
        if (s.empty() || s.size() > n)
            return s.empty();
        return std::string_view(reinterpret_cast<const char*>(p), n).find(s) != std::string_view::npos;
    }
};

inline void put32(Bytes& b, std::size_t o, u32 v, bool* bad = nullptr) {
    if (o > b.size() || b.size() - o < 4) {
        if (bad)
            *bad = true;
        return;
    }
    b[o] = static_cast<u8>(v);
    b[o + 1] = static_cast<u8>(v >> 8);
    b[o + 2] = static_cast<u8>(v >> 16);
    b[o + 3] = static_cast<u8>(v >> 24);
}
inline void putf32(Bytes& b, std::size_t o, float f, bool* bad = nullptr) {
    u32 v;
    std::memcpy(&v, &f, 4);
    put32(b, o, v, bad);
}
inline void app32(Bytes& b, u32 v) {
    b.push_back(static_cast<u8>(v));
    b.push_back(static_cast<u8>(v >> 8));
    b.push_back(static_cast<u8>(v >> 16));
    b.push_back(static_cast<u8>(v >> 24));
}
inline void app16(Bytes& b, u16 v) {
    b.push_back(static_cast<u8>(v));
    b.push_back(static_cast<u8>(v >> 8));
}
inline void appf32(Bytes& b, float f) {
    u32 v;
    std::memcpy(&v, &f, 4);
    app32(b, v);
}
inline void appBytes(Bytes& b, const u8* p, std::size_t n) { b.insert(b.end(), p, p + n); }
inline void appBytes(Bytes& b, const Bytes& x) { b.insert(b.end(), x.begin(), x.end()); }
inline void appBytes(Bytes& b, std::string_view s) { b.insert(b.end(), s.begin(), s.end()); }
inline void appZeros(Bytes& b, std::size_t n) { b.insert(b.end(), n, 0); }
inline void alignTo(Bytes& b, std::size_t n) {
    while (b.size() % n)
        b.push_back(0);
}
inline u32 roundUp(u32 v, u32 n) { return (v + n - 1) / n * n; }

inline u32 floatBits(float f) {
    u32 v;
    std::memcpy(&v, &f, 4);
    return v;
}

// IEEE half precision, rounded to nearest even straight from a double, as numpy does.
inline u16 halfFromDouble(double v) {
    u64 b;
    std::memcpy(&b, &v, 8);
    const u16 sgn = static_cast<u16>((b >> 48) & 0x8000);
    const int e = static_cast<int>((b >> 52) & 0x7ff);
    const u64 m = b & ((u64(1) << 52) - 1);
    if (e == 0x7ff)
        return static_cast<u16>(sgn | 0x7c00 | (m ? 0x200 | (m >> 42) : 0));
    if (e == 0)
        return sgn;
    const int he = e - 1023 + 15;
    if (he >= 31)
        return static_cast<u16>(sgn | 0x7c00);
    const u64 full = m | (u64(1) << 52);
    const int shift = he <= 0 ? 43 - he : 42;
    if (shift > 62)
        return sgn;
    u64 q = full >> shift;
    const u64 r = full & ((u64(1) << shift) - 1), half = u64(1) << (shift - 1);
    if (r > half || (r == half && (q & 1)))
        ++q;
    if (he <= 0)
        return static_cast<u16>(sgn | q);
    return static_cast<u16>(sgn | ((static_cast<u32>(he) << 10) + (q - 0x400)));
}

inline double halfToDouble(u16 h) {
    const int e = (h >> 10) & 31;
    const int m = h & 1023;
    double v;
    if (e == 0)
        v = m * (1.0 / 16777216.0);
    else if (e == 31)
        v = m ? __builtin_nan("") : __builtin_inf();
    else
        v = (1024 + m) * __builtin_ldexp(1.0, e - 25);
    return (h & 0x8000) ? -v : v;
}

} // namespace tl::racers
