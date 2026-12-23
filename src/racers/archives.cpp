#include "racers/archives.h"

#include "platform/win.h"

#include <algorithm>
#include <cstdio>
#include <set>

namespace tl::racers {

std::string lower(std::string_view s) {
    std::string r(s);
    for (char& c : r)
        if (c >= 'A' && c <= 'Z')
            c = static_cast<char>(c - 'A' + 'a');
    return r;
}

File::~File() { close(); }

bool File::open(const std::wstring& path) {
    close();
    HANDLE h = CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING,
                           FILE_ATTRIBUTE_NORMAL | FILE_FLAG_RANDOM_ACCESS, nullptr);
    if (h == INVALID_HANDLE_VALUE)
        return false;
    LARGE_INTEGER sz;
    if (!GetFileSizeEx(h, &sz)) {
        CloseHandle(h);
        return false;
    }
    h_ = h;
    size_ = static_cast<u64>(sz.QuadPart);
    return true;
}

void File::close() {
    if (h_)
        CloseHandle(h_);
    h_ = nullptr;
    size_ = 0;
}

bool File::read(u64 offset, void* dst, std::size_t n) const {
    if (!h_ || offset > size_ || n > size_ - offset)
        return false;
    auto* out = static_cast<u8*>(dst);
    while (n) {
        OVERLAPPED ov{};
        ov.Offset = static_cast<DWORD>(offset);
        ov.OffsetHigh = static_cast<DWORD>(offset >> 32);
        const DWORD chunk = n > (1u << 24) ? (1u << 24) : static_cast<DWORD>(n);
        DWORD got = 0;
        if (!ReadFile(h_, out, chunk, &got, &ov) || got == 0)
            return false;
        out += got;
        offset += got;
        n -= got;
    }
    return true;
}

namespace {

// The keys' places in the Steam release's exe (docs/PLAN.md §6, Racers).
constexpr u32 kTocKeyVa = 0xa5ae50;
constexpr u32 kZatKeyVa = 0xb69ec0;

bool vaToOffset(const Bytes& hdr, u32 va, u32 len, u64& off) {
    bool bad = false;
    const Data d(hdr, &bad);
    const u32 pe = d.le32(0x3c);
    if (d.le32(pe) != 0x4550)
        return false;
    const u32 n = d.le16(pe + 6), opt = d.le16(pe + 20), base = d.le32(pe + 24 + 28);
    for (u32 i = 0; i < n; ++i) {
        const u32 o = pe + 24 + opt + 40 * i;
        const u32 vs = d.le32(o + 8), rva = d.le32(o + 12), rs = d.le32(o + 16), ro = d.le32(o + 20);
        const u32 want = va - base;
        if (want >= rva && want + len <= rva + vs && want + len <= rva + rs) {
            off = ro + (want - rva);
            return !bad;
        }
    }
    return false;
}

} // namespace

// .zat tables: halves swapped, key subtracted, bytes reversed.
Bytes zatDecode(const u8* in, std::size_t n, const u8 (&K)[16]) {
    Bytes b(in, in + n);
    const std::size_t h = n / 2;
    std::swap_ranges(b.begin(), b.begin() + static_cast<std::ptrdiff_t>(h), b.begin() + static_cast<std::ptrdiff_t>(h));
    for (std::size_t i = 0; i < n; ++i)
        b[i] = static_cast<u8>(b[i] - K[i & 15]);
    std::reverse(b.begin(), b.end());
    return b;
}
Bytes zatEncode(const Bytes& d, const u8 (&K)[16]) {
    Bytes b(d.rbegin(), d.rend());
    for (std::size_t i = 0; i < b.size(); ++i)
        b[i] = static_cast<u8>(b[i] + K[i & 15]);
    const std::size_t h = b.size() / 2;
    std::swap_ranges(b.begin(), b.begin() + static_cast<std::ptrdiff_t>(h), b.begin() + static_cast<std::ptrdiff_t>(h));
    return b;
}

bool readGameKeys(const std::wstring& exePath, GameKeys& out) {
    File f;
    if (!f.open(exePath) || f.size() < 4096)
        return false;
    Bytes hdr(4096);
    if (!f.read(0, hdr.data(), hdr.size()))
        return false;
    u64 a, b;
    if (!vaToOffset(hdr, kTocKeyVa, 1024, a) || !vaToOffset(hdr, kZatKeyVa, 16, b))
        return false;
    u8 raw[1024];
    if (!f.read(a, raw, 1024) || !f.read(b, out.zat, 16))
        return false;
    for (int i = 0; i < 1024; ++i)
        out.toc[i] = static_cast<u8>((raw[i] << 4) | (raw[i] >> 4));
    return true;
}

bool addToc(Index& idx, const Bytes& raw, const GameKeys& keys, bool big, const char* archiveFormat) {
    Bytes t(raw.size());
    for (std::size_t i = 0; i < raw.size(); ++i)
        t[i] = raw[i] ^ keys.toc[i & 1023];
    bool bad = false;
    const Data d(t, &bad);
    const u32 base = d.u32e(big, 0x14), names = d.u32e(big, 0x18);
    if (bad || base >= t.size())
        return false;
    const u32 count = static_cast<u32>((t.size() - base) / 24);
    std::map<int, int> archiveSlot;  // archive number -> index in idx.archives
    auto slot = [&](u32 a) {
        auto it = archiveSlot.find(static_cast<int>(a));
        if (it != archiveSlot.end())
            return it->second;
        char name[96];
        std::snprintf(name, sizeof name, archiveFormat, static_cast<int>(a));
        const int s = static_cast<int>(idx.archives.size());
        idx.archives.push_back(name);
        archiveSlot[static_cast<int>(a)] = s;
        return s;
    };
    auto entryName = [&](u32 h, u32 nm) -> std::string {
        if (!names) {
            char b[16];
            std::snprintf(b, sizeof b, "#%08x", static_cast<unsigned>(h));
            return b;
        }
        return std::string(d.cstr(static_cast<std::size_t>(names) + nm));
    };
    auto strip = [](std::string s) {
        std::size_t a = s.find_first_not_of('/');
        if (a == std::string::npos)
            return std::string();
        std::size_t b = s.find_last_not_of('/');
        return s.substr(a, b - a + 1);
    };
    // Disc (big-endian): a stack, popped from the end. PC: depth first, in order.
    struct Item {
        u32 i;
        std::string p;
    };
    std::vector<Item> todo{{0, ""}};
    std::size_t steps = 0;
    while (!todo.empty()) {
        if (++steps > 4u * count + 16)
            return false;  // a loop in a damaged index
        Item it;
        if (big) {
            it = std::move(todo.back());
            todo.pop_back();
        } else {
            it = std::move(todo.back());
            todo.pop_back();
        }
        if (it.i >= count)
            return false;
        const std::size_t o = base + static_cast<std::size_t>(it.i) * 24;
        const u32 h = d.u32e(big, o), f = d.u32e(big, o + 4), a = d.u32e(big, o + 8), off = d.u32e(big, o + 12),
                  z = d.u32e(big, o + 16), nm = d.u32e(big, o + 20);
        const std::string q = strip(it.p + "/" + entryName(h, nm));
        if (bad)
            return false;
        if (f & 1) {
            if (z > count)
                return false;
            if (big) {
                for (u32 j = 0; j < z; ++j)
                    todo.push_back({off + j, q});
            } else {
                // Recursion in order: push in reverse so the first child comes out first.
                for (u32 j = z; j-- > 0;)
                    todo.push_back({off + j, q});
            }
        } else {
            idx.entries[lower(q)] = {slot(a), off, z};
        }
    }
    return true;
}

// --- Xbox 360 disc ------------------------------------------------------------------------

namespace {
constexpr char kMagic[] = "MICROSOFT*XBOX*MEDIA";
constexpr u32 kSector = 2048;
} // namespace

std::string Disc::open(const std::wstring& path, const GameKeys& keys) {
    iso_.clear();
    idx_ = {};
    if (!f_.open(path))
        return "The disc image can't be opened.";
    if (f_.size() < 0x10800)
        return "That's not an Xbox 360 disc image.";
    static const u64 kBases[] = {0, 0xFD90000, 0x2080000, 0x18300000, 0x89D80000};
    bool found = false;
    for (u64 b : kBases) {
        char m1[20], m2[20];
        if (f_.read(b + 0x10000, m1, 20) && f_.read(b + 0x107EC, m2, 20) && !std::memcmp(m1, kMagic, 20) &&
            !std::memcmp(m2, kMagic, 20)) {
            base_ = b;
            found = true;
            break;
        }
    }
    if (!found)
        return "That's not an Xbox 360 disc image.";
    u8 root[8];
    if (!f_.read(base_ + 0x10014, root, 8))
        return "That's not an Xbox 360 disc image.";
    const u32 rs = static_cast<u32>(root[0] | root[1] << 8 | root[2] << 16 | root[3] << 24);
    const u32 rz = static_cast<u32>(root[4] | root[5] << 8 | root[6] << 16 | root[7] << 24);
    if (std::string e = walk(rs, rz, "", 0); !e.empty())
        return e;
    static const char* const kTocs[] = {"GameAssets", "GameData", "Frontend"};
    for (const char* n : kTocs)
        if (!iso_.count(lower(std::string("data/") + n + ".toc")))
            return "That disc isn't Sonic & All-Stars Racing Transformed.";
    for (const char* n : kTocs) {
        Bytes raw;
        const std::string toc = lower(std::string("data/") + n + ".toc");
        if (!readIso(toc, 0, iso_[toc].size, raw))
            return "The disc image is cut short.";
        const std::string fmt = lower(std::string("data/") + n) + ".m%02d";
        if (!addToc(idx_, raw, keys, true, fmt.c_str()))
            return "The disc's archives can't be read.";
    }
    return "";
}

std::string Disc::walk(u32 sector, u32 size, const std::string& prefix, int depth) {
    if (!size || depth > 32)
        return "";
    const u64 t = base_ + static_cast<u64>(sector) * kSector;
    if (t + size > f_.size())
        return "The disc image is cut short.";
    // Names may run a little past the table, as the original reader allows.
    const u64 n = std::min<u64>(static_cast<u64>(size) + 256, f_.size() - t);
    Bytes tab(static_cast<std::size_t>(n));
    if (!f_.read(t, tab.data(), tab.size()))
        return "The disc image is cut short.";
    bool bad = false;
    const Data d(tab, &bad);
    std::vector<u32> todo{0};
    std::set<u32> seen;
    while (!todo.empty()) {
        const u32 o = todo.back();
        todo.pop_back();
        if (seen.count(o) || o + 14 > size)
            continue;
        seen.insert(o);
        const u32 l = d.le16(o), r = d.le16(o + 2), st = d.le32(o + 4), sz = d.le32(o + 8);
        const u32 at = d.u8at(o + 12), nl = d.u8at(o + 13);
        if (l == 0xffff)
            continue;
        if (!d.check(o + 14, nl))
            return "The disc image is cut short.";
        const std::string nm(reinterpret_cast<const char*>(tab.data() + o + 14), nl);
        if (l)
            todo.push_back(l * 4);
        if (r && r != 0xffff)
            todo.push_back(r * 4);
        if (at & 0x10) {
            if (std::string e = walk(st, sz, prefix + nm + "/", depth + 1); !e.empty())
                return e;
        } else {
            iso_[lower(prefix + nm)] = {base_ + static_cast<u64>(st) * kSector, sz};
        }
    }
    return "";
}

bool Disc::readIso(const std::string& name, u64 o, u64 k, Bytes& out) const {
    auto it = iso_.find(name);
    if (it == iso_.end() || o > it->second.size)
        return false;
    k = std::min<u64>(k, it->second.size - o);
    out.resize(static_cast<std::size_t>(k));
    return f_.read(it->second.offset + o, out.data(), out.size());
}

bool Disc::read(const std::string& lowerPath, Bytes& out) const {
    const Index::Entry* e = idx_.find(lowerPath);
    if (!e)
        return false;
    return readIso(idx_.archives[static_cast<std::size_t>(e->archive)], e->offset, e->size, out) &&
           out.size() == e->size;
}

// --- PC archives --------------------------------------------------------------------------

std::string PcArchives::open(const std::wstring& gameDir, const GameKeys& keys) {
    idx_ = {};
    dataDir_ = gameDir + L"\\Data\\";
    static const char* const kTocs[] = {"GameAssets", "GameData", "Frontend"};
    for (const char* n : kTocs) {
        std::string raw;
        if (!win::readFile(dataDir_ + win::wide(n) + L".toc", raw))
            return "The game's files can't be read.";
        const std::string fmt = std::string(n) + ".M%02d";
        if (!addToc(idx_, Bytes(raw.begin(), raw.end()), keys, false, fmt.c_str()))
            return "This version of the game isn't supported.";
    }
    return "";
}

std::wstring PcArchives::archivePath(int archive) const {
    return dataDir_ + win::wide(idx_.archives[static_cast<std::size_t>(archive)]);
}

bool PcArchives::read(const std::string& lowerPath, Bytes& out) const {
    const Index::Entry* e = idx_.find(lowerPath);
    if (!e)
        return false;
    File f;
    if (!f.open(archivePath(e->archive)))
        return false;
    out.resize(e->size);
    return f.read(e->offset, out.data(), out.size());
}

} // namespace tl::racers
