#include "racers/unpack.h"

#include <ft2build.h>
#include FT_FREETYPE_H
#include <freetype/ftgzip.h>
#include <freetype/ftsystem.h>

#include <algorithm>
#include <cstdlib>
#include <cstring>

namespace tl::racers {

namespace {

void* ftAlloc(FT_Memory, long size) { return std::malloc(static_cast<std::size_t>(size)); }
void ftFree(FT_Memory, void* block) { std::free(block); }
void* ftRealloc(FT_Memory, long, long newSize, void* block) {
    return std::realloc(block, static_cast<std::size_t>(newSize));
}

// zlib's inflate, from FreeType. Takes a zlib or a gzip stream.
bool inflate(const u8* in, std::size_t n, Buffer& out) {
    FT_MemoryRec_ memory{nullptr, ftAlloc, ftFree, ftRealloc};
    FT_ULong len = static_cast<FT_ULong>(out.n);
    return FT_Gzip_Uncompress(&memory, out.data(), &len, in, static_cast<FT_ULong>(n)) == 0 && len == out.n;
}

u32 at16(const u8* p) { return p[0] | static_cast<u32>(p[1]) << 8; }
u32 at32(const u8* p) { return at16(p) | at16(p + 2) << 16; }
void set32(u8* p, u32 v) {
    for (int i = 0; i < 4; ++i)
        p[i] = static_cast<u8>(v >> (8 * i));
}

constexpr u64 kMaxFile = 512u << 20;  // far above anything in the mods

} // namespace

u32 crc32(const u8* p, std::size_t n, u32 crc) {
    static const auto table = [] {
        std::vector<u32> t(256);
        for (u32 i = 0; i < 256; ++i) {
            u32 c = i;
            for (int k = 0; k < 8; ++k)
                c = c & 1 ? 0xedb88320u ^ (c >> 1) : c >> 1;
            t[i] = c;
        }
        return t;
    }();
    crc = ~crc;
    for (std::size_t i = 0; i < n; ++i)
        crc = table[(crc ^ p[i]) & 255] ^ (crc >> 8);
    return ~crc;
}

bool Buffer::alloc(std::size_t size) {
    p.reset(static_cast<u8*>(std::malloc(size ? size : 1)));
    n = p ? size : 0;
    return p != nullptr;
}

bool inflateZlib(const u8* in, std::size_t n, std::size_t size, Buffer& out) {
    return size <= kMaxFile && out.alloc(size) && inflate(in, n, out);
}

// --- zip -------------------------------------------------------------------------------------

bool listZip(const File& f, std::vector<PackedFile>& out) {
    out.clear();
    const std::size_t tail = static_cast<std::size_t>(std::min<u64>(f.size(), 65535 + 22));
    std::vector<u8> t(tail);
    if (tail < 22 || !f.read(f.size() - tail, t.data(), tail))
        return false;
    std::size_t e = tail - 22;
    while (at32(&t[e]) != 0x06054b50) {
        if (e == 0)
            return false;
        --e;
    }
    const u32 count = at16(&t[e + 10]), size = at32(&t[e + 12]), start = at32(&t[e + 16]);
    if (static_cast<u64>(start) + size > f.size())
        return false;
    std::vector<u8> d(size);
    if (size && !f.read(start, d.data(), size))
        return false;
    std::size_t o = 0;
    for (u32 i = 0; i < count; ++i) {
        if (o + 46 > d.size() || at32(&d[o]) != 0x02014b50)
            return false;
        const u8* h = &d[o];
        const std::size_t name = at16(h + 28), next = 46 + name + at16(h + 30) + at16(h + 32);
        if (o + next > d.size())
            return false;
        PackedFile p;
        p.name.assign(reinterpret_cast<const char*>(h + 46), name);
        p.method = static_cast<int>(at16(h + 10));
        p.crc = at32(h + 16);
        p.packed = at32(h + 20);
        p.size = at32(h + 24);
        u8 local[30];
        const u64 lo = at32(h + 42);
        if (!f.read(lo, local, sizeof local) || at32(local) != 0x04034b50)
            return false;
        p.at = lo + 30 + at16(local + 26) + at16(local + 28);
        p.readable = !(at16(h + 8) & 1) && (p.method == 0 || p.method == 8) && p.size <= kMaxFile &&
                     p.at + p.packed <= f.size();
        o += next;
        if (!p.name.empty() && p.name.back() != '/')
            out.push_back(std::move(p));
    }
    return !out.empty();
}

bool unpackZip(const File& f, const PackedFile& e, Buffer& out) {
    if (!e.readable || !out.alloc(static_cast<std::size_t>(e.size)))
        return false;
    if (e.method == 0) {
        if (e.packed != e.size || (out.n && !f.read(e.at, out.data(), out.n)))
            return false;
    } else {
        // Deflate without a wrapper: give it gzip's, which the inflate also checks.
        Buffer in;
        const std::size_t n = static_cast<std::size_t>(e.packed);
        if (!in.alloc(n + 18) || !f.read(e.at, in.data() + 10, n))
            return false;
        const u8 head[10] = {0x1f, 0x8b, 8, 0, 0, 0, 0, 0, 0, 255};
        std::memcpy(in.data(), head, 10);
        set32(in.data() + 10 + n, e.crc);
        set32(in.data() + 14 + n, static_cast<u32>(e.size));
        if (!inflate(in.data(), in.n, out))
            return false;
    }
    return crc32(out.data(), out.n) == e.crc;
}

// --- rar 5 -----------------------------------------------------------------------------------

namespace {

// Seven bits per byte, low first; the high bit says more follow.
bool vint(const std::vector<u8>& d, std::size_t& o, u64& v) {
    v = 0;
    for (int shift = 0; shift < 64 && o < d.size(); shift += 7) {
        const u8 b = d[o++];
        v |= static_cast<u64>(b & 127) << shift;
        if (!(b & 128))
            return true;
    }
    return false;
}

constexpr int kMain = 306, kDist = 64, kLowDist = 16, kRep = 44, kAll = kMain + kDist + kLowDist + kRep;
constexpr int kLengthCodes = 20, kQuick = 10;

// Bits, high first, from a file read a piece at a time.
class Bits {
public:
    Bits(const File& f, u64 at, u64 size) : f_(f), at_(at), left_(size), buf_(1 << 18) {}
    // The next 16 bits without taking them. Past the end they are zeros.
    u32 peek16() {
        while (count_ < 16) {
            word_ = word_ << 8 | byte();
            count_ += 8;
        }
        return static_cast<u32>(word_ >> (count_ - 16)) & 0xffff;
    }
    void skip(int n) {
        while (count_ < n) {
            word_ = word_ << 8 | byte();
            count_ += 8;
        }
        count_ -= n;
        taken_ += static_cast<u64>(n);
    }
    u32 get(int n) {
        u32 v = 0;
        if (n > 16) {
            v = get(16);
            n -= 16;
            return v << n | get(n);
        }
        if (n == 0)
            return 0;
        v = peek16() >> (16 - n);
        skip(n);
        return v;
    }
    void toByte() {
        const int odd = static_cast<int>(taken_ & 7);
        if (odd)
            skip(8 - odd);
    }
    u64 taken() const { return taken_; }
    bool bad() const { return over_ > 8; }  // read well past the end
    float part() const { return size_ ? static_cast<float>(static_cast<double>(read_) / static_cast<double>(size_)) : 1.f; }

private:
    u8 byte() {
        if (pos_ == have_) {
            const std::size_t n = static_cast<std::size_t>(std::min<u64>(buf_.size(), left_));
            if (n == 0 || !f_.read(at_, buf_.data(), n)) {
                left_ = 0;
                ++over_;
                return 0;
            }
            at_ += n;
            left_ -= n;
            read_ += n;
            have_ = n;
            pos_ = 0;
        }
        return buf_[pos_++];
    }
    const File& f_;
    u64 at_, left_, size_ = left_, read_ = 0, taken_ = 0, word_ = 0;
    std::vector<u8> buf_;
    std::size_t have_ = 0, pos_ = 0;
    int count_ = 0, over_ = 0;
};

// Canonical Huffman codes of up to 15 bits.
struct Codes {
    u32 limit[17] = {};  // first 16-bit value past the codes of each length
    int first[17] = {};  // index in `symbol` of the first code of each length
    std::vector<u16> symbol;
    u16 quick[1 << kQuick] = {};     // symbol
    u8 quickBits[1 << kQuick] = {};  // 0: a longer code

    bool build(const u8* len, int n) {
        int count[16] = {};
        for (int i = 0; i < n; ++i)
            ++count[len[i]];
        count[0] = 0;
        symbol.assign(static_cast<std::size_t>(n), 0);
        u32 code = 0;
        int index = 0;
        int next[16] = {};
        for (int b = 1; b <= 15; ++b) {
            first[b] = next[b] = index;
            code += static_cast<u32>(count[b]) << (16 - b);
            if (code > 0x10000)
                return false;
            limit[b] = code;
            index += count[b];
        }
        for (int i = 0; i < n; ++i)
            if (len[i])
                symbol[static_cast<std::size_t>(next[len[i]]++)] = static_cast<u16>(i);
        std::memset(quickBits, 0, sizeof quickBits);
        u32 at = 0;
        for (int b = 1; b <= kQuick; ++b)
            for (int k = 0; k < count[b]; ++k)
                for (u32 j = 0; j < 1u << (kQuick - b); ++j, ++at) {
                    quick[at] = symbol[static_cast<std::size_t>(first[b] + k)];
                    quickBits[at] = static_cast<u8>(b);
                }
        return true;
    }
    // -1 for a code that isn't there.
    int read(Bits& in) const {
        const u32 v = in.peek16();
        const u32 q = v >> (16 - kQuick);
        if (quickBits[q]) {
            in.skip(quickBits[q]);
            return quick[q];
        }
        for (int b = kQuick + 1; b <= 15; ++b)
            if (v < limit[b]) {
                in.skip(b);
                const u32 k = (v - limit[b - 1]) >> (16 - b);
                return symbol[static_cast<std::size_t>(first[b]) + k];
            }
        return -1;
    }
};

struct Filter {
    std::size_t at, size;
    int type, channels;
};

// Undoes a filter the packer ran over a stretch of the file.
void unfilter(u8* data, const Filter& f) {
    const std::size_t n = f.size;
    const u32 base = static_cast<u32>(f.at);
    if (f.type == 0) {  // each channel stored on its own, as differences
        std::vector<u8> src(data, data + n);
        std::size_t s = 0;
        for (std::size_t c = 0; c < static_cast<std::size_t>(f.channels); ++c) {
            u8 prev = 0;
            for (std::size_t d = c; d < n; d += static_cast<std::size_t>(f.channels))
                data[d] = prev = static_cast<u8>(prev - src[s++]);
        }
    } else if (f.type == 1 || f.type == 2) {  // x86 calls (and jumps), stored as absolute
        constexpr u32 kSpan = 0x1000000;
        for (std::size_t i = 0; i + 4 < n;) {
            const u8 op = data[i++];
            if (op != 0xe8 && (f.type != 2 || op != 0xe9))
                continue;
            const u32 here = (static_cast<u32>(i) + base) % kSpan, a = at32(data + i);
            if (a & 0x80000000u) {
                if (!((a + here) & 0x80000000u))
                    set32(data + i, a + kSpan);
            } else if ((a - kSpan) & 0x80000000u) {
                set32(data + i, a - here);
            }
            i += 4;
        }
    } else if (f.type == 3) {  // ARM branches
        for (std::size_t i = 0; i + 3 < n; i += 4)
            if (data[i + 3] == 0xeb) {
                const u32 v = (data[i] | static_cast<u32>(data[i + 1]) << 8 | static_cast<u32>(data[i + 2]) << 16) -
                              (base + static_cast<u32>(i)) / 4;
                data[i] = static_cast<u8>(v);
                data[i + 1] = static_cast<u8>(v >> 8);
                data[i + 2] = static_cast<u8>(v >> 16);
            }
    }
}

std::size_t lengthOf(Bits& in, int slot) {
    if (slot < 8)
        return static_cast<std::size_t>(2 + slot);
    const int bits = slot / 4 - 1;
    return 2 + (static_cast<std::size_t>(4 | (slot & 3)) << bits) + in.get(bits);
}

bool readCodes(Bits& in, Codes (&c)[4]) {
    u8 small[kLengthCodes];
    for (int i = 0; i < kLengthCodes;) {
        const u32 v = in.get(4);
        if (v == 15) {
            int zeros = static_cast<int>(in.get(4));
            if (zeros) {
                for (zeros += 2; zeros > 0 && i < kLengthCodes; --zeros)
                    small[i++] = 0;
                continue;
            }
        }
        small[i++] = static_cast<u8>(v);
    }
    auto lengths = std::make_unique<Codes>();
    if (!lengths->build(small, kLengthCodes))
        return false;
    u8 all[kAll];
    for (int i = 0; i < kAll;) {
        const int s = lengths->read(in);
        if (s < 0 || in.bad())
            return false;
        if (s < 16) {
            all[i++] = static_cast<u8>(s);
            continue;
        }
        int n = s & 1 ? static_cast<int>(in.get(7)) + 11 : static_cast<int>(in.get(3)) + 3;
        if (s < 18 && i == 0)
            return false;
        const u8 v = s < 18 ? all[i - 1] : 0;
        for (; n > 0 && i < kAll; --n)
            all[i++] = v;
    }
    return c[0].build(all, kMain) && c[1].build(all + kMain, kDist) && c[2].build(all + kMain + kDist, kLowDist) &&
           c[3].build(all + kMain + kDist + kLowDist, kRep);
}

bool decompress(Bits& in, u8* out, std::size_t size, const UnpackStep& step) {
    auto codes = std::make_unique<Codes[]>(4);
    Codes(&c)[4] = *reinterpret_cast<Codes(*)[4]>(codes.get());
    std::vector<Filter> filters;
    std::size_t pos = 0, dist[4] = {}, last = 0;
    bool have = false;

    auto copy = [&](std::size_t from, std::size_t n) {
        if (from == 0 || from > pos)
            return false;
        n = std::min(n, size - pos);
        const u8* s = out + pos - from;
        u8* d = out + pos;
        pos += n;
        while (n--)
            *d++ = *s++;
        return true;
    };
    auto number = [&] {
        const int bytes = static_cast<int>(in.get(2)) + 1;
        u32 v = 0;
        for (int i = 0; i < bytes; ++i)
            v |= in.get(8) << (8 * i);
        return static_cast<std::size_t>(v);
    };

    for (bool lastBlock = false; !lastBlock;) {
        in.toByte();
        const u32 flags = in.get(8), check = in.get(8);
        const int bytes = static_cast<int>(flags >> 3 & 3) + 1;
        if (bytes == 4)
            return false;
        u32 blockSize = 0, sum = 0x5a ^ flags;
        for (int i = 0; i < bytes; ++i) {
            const u32 b = in.get(8);
            blockSize |= b << (8 * i);
            sum ^= b;
        }
        if (sum != check || blockSize == 0)
            return false;
        lastBlock = flags & 0x40;
        const u64 end = in.taken() + static_cast<u64>(blockSize - 1) * 8 + (flags & 7) + 1;
        if (flags & 0x80) {
            if (!readCodes(in, c))
                return false;
            have = true;
        }
        if (!have || in.bad() || (step && !step(in.part())))
            return false;
        while (in.taken() < end) {
            const int s = c[0].read(in);
            if (s < 0 || in.bad())
                return false;
            if (s < 256) {
                if (pos == size)
                    return false;
                out[pos++] = static_cast<u8>(s);
            } else if (s >= 262) {
                std::size_t n = lengthOf(in, s - 262);
                const int slot = c[1].read(in);
                if (slot < 0)
                    return false;
                std::size_t d = static_cast<std::size_t>(1 + slot);
                if (slot >= 4) {
                    const int bits = slot / 2 - 1;
                    d = 1 + (static_cast<std::size_t>(2 | (slot & 1)) << bits);
                    if (bits >= 4) {
                        if (bits > 4)
                            d += static_cast<std::size_t>(in.get(bits - 4)) << 4;
                        const int low = c[2].read(in);
                        if (low < 0)
                            return false;
                        d += static_cast<std::size_t>(low);
                    } else {
                        d += in.get(bits);
                    }
                }
                n += (d > 0x100) + (d > 0x2000) + (d > 0x40000);
                dist[3] = dist[2];
                dist[2] = dist[1];
                dist[1] = dist[0];
                dist[0] = d;
                last = n;
                if (!copy(d, n))
                    return false;
            } else if (s == 256) {
                Filter f;
                f.at = pos + number();
                f.size = number();
                f.type = static_cast<int>(in.get(3));
                f.channels = f.type == 0 ? static_cast<int>(in.get(5)) + 1 : 0;
                if (f.type > 3 || f.at > size || f.size > size - f.at)
                    return false;
                filters.push_back(f);
            } else if (s == 257) {
                if (last && !copy(dist[0], last))
                    return false;
            } else {
                const int k = s - 258;
                const std::size_t d = dist[k];
                for (int i = k; i > 0; --i)
                    dist[i] = dist[i - 1];
                dist[0] = d;
                const int slot = c[3].read(in);
                if (slot < 0)
                    return false;
                last = lengthOf(in, slot);
                if (!copy(d, last))
                    return false;
            }
        }
    }
    if (pos != size)
        return false;
    // Later matches copy from the text as packed, so the filters come off only now.
    for (const Filter& f : filters)
        unfilter(out + f.at, f);
    return true;
}

} // namespace

bool listRar(const File& f, std::vector<PackedFile>& out) {
    out.clear();
    u8 sig[8];
    if (!f.read(0, sig, 8) || std::memcmp(sig, "Rar!\x1a\x07\x01\x00", 8) != 0)
        return false;
    for (u64 at = 8;;) {
        std::vector<u8> h(static_cast<std::size_t>(std::min<u64>(16, f.size() - std::min(at, f.size()))));
        if (h.size() < 7 || !f.read(at, h.data(), h.size()))
            return false;
        std::size_t o = 4;
        u64 size = 0;
        if (!vint(h, o, size) || size == 0 || size > (2u << 20) || at + o + size > f.size())
            return false;
        const u32 crc = at32(h.data());
        h.assign(o - 4 + static_cast<std::size_t>(size), 0);
        if (!f.read(at + 4, h.data(), h.size()) || crc32(h.data(), h.size()) != crc)
            return false;
        const u64 dataAt = at + 4 + h.size();
        o -= 4;
        u64 type = 0, flags = 0, extra = 0, data = 0;
        if (!vint(h, o, type) || !vint(h, o, flags) || ((flags & 1) && !vint(h, o, extra)) ||
            ((flags & 2) && !vint(h, o, data)) || dataAt + data > f.size())
            return false;
        if (type == 5)
            return !out.empty();
        if (type == 4)
            return false;  // encrypted
        if (type == 2) {
            u64 fileFlags = 0, unpacked = 0, attributes = 0, info = 0, os = 0, length = 0;
            PackedFile p;
            if (!vint(h, o, fileFlags) || !vint(h, o, unpacked) || !vint(h, o, attributes))
                return false;
            if (fileFlags & 2)
                o += 4;
            if (fileFlags & 4) {
                if (o + 4 > h.size())
                    return false;
                p.crc = at32(&h[o]);
                o += 4;
            }
            if (!vint(h, o, info) || !vint(h, o, os) || !vint(h, o, length) || o > h.size() || length > h.size() - o)
                return false;
            p.name.assign(reinterpret_cast<const char*>(&h[o]), static_cast<std::size_t>(length));
            p.at = dataAt;
            p.packed = data;
            p.size = unpacked;
            p.method = static_cast<int>(info >> 7 & 7);
            // Not split over volumes, version 0, not solid, size and checksum known.
            p.readable = !(flags & 0x18) && (info & 0x7f) == 0 && !(fileFlags & 8) && (fileFlags & 4) &&
                         unpacked <= kMaxFile && p.method <= 5;
            // The extra records: a name one marks encryption.
            std::size_t x = h.size() - static_cast<std::size_t>(std::min<u64>(extra, h.size()));
            while (extra && x < h.size()) {
                u64 n = 0, kind = 0;
                if (!vint(h, x, n) || n > h.size() - x)
                    return false;
                std::size_t y = x;
                if (vint(h, y, kind) && kind == 1)
                    p.readable = false;
                x += static_cast<std::size_t>(n);
            }
            if (!(fileFlags & 1))
                out.push_back(std::move(p));
        }
        at = dataAt + data;
    }
}

bool unpackRar(const File& f, const PackedFile& e, Buffer& out, const UnpackStep& step) {
    if (!e.readable || !out.alloc(static_cast<std::size_t>(e.size)))
        return false;
    if (e.method == 0) {
        if (e.packed != e.size || (out.n && !f.read(e.at, out.data(), out.n)))
            return false;
    } else {
        Bits in(f, e.at, e.packed);
        if (!decompress(in, out.data(), out.n, step))
            return false;
    }
    return crc32(out.data(), out.n) == e.crc;
}

} // namespace tl::racers
