#include "racers/miku.h"

#include "gridext/miku_sounds.h"
#include "platform/win.h"
#include "racers/archives.h"
#include "racers/spc.h"
#include "racers/unpack.h"

#include <algorithm>
#include <cstring>
#include <map>
#include <memory>
#include <set>
#include <string_view>

namespace tl::racers {

const DownloadSpec kMikuModel{L"gamebanana.com", L"/dl/1254068", 111517020,
                              "3a2b2d29826b88624e37cfb3cf7fcde432b9bedeab03e35a62a7550f6f66f60c"};
const DownloadSpec kMikuVoice{L"gamebanana.com", L"/dl/1543309", 151845544,
                              "8be969c4387c462454db36b17b764d11d24d4bada776033692b72bd9a1de7af7"};

namespace {

constexpr const char* kCantWrite = "The game folder can't be written to.";
constexpr const char* kDamaged = "The download is damaged.";
constexpr u32 kDanicaBankCrc = 0xb5c3f8ea;
constexpr const char* kWrongGame = "This copy of the game isn't supported.";

u32 le32(const u8* p) { return p[0] | static_cast<u32>(p[1]) << 8 | static_cast<u32>(p[2]) << 16 | static_cast<u32>(p[3]) << 24; }
void set32(u8* p, u32 v) {
    for (int i = 0; i < 4; ++i)
        p[i] = static_cast<u8>(v >> (8 * i));
}
// The game's id for a name, and Wwise's (which ignores case).
u32 fnv(std::string_view s) {
    u32 h = 0x811c9dc5;
    for (char c : s)
        h = (h * 0x1000193) ^ static_cast<u8>(c);
    return h;
}
u32 wwise(std::string_view s) { return fnv(lower(s)); }

// Danica's names to hers, in place: both "danicapatrick" (as "charmybee") and "danicar".
std::string renamed(const std::string& s) {
    const std::string l = lower(s);
    std::string out;
    for (std::size_t i = 0; i < s.size();) {
        if (l.compare(i, 13, "danicapatrick") == 0) {
            out += s[i] < 'a' ? "CharmyBee" : "charmybee";
            i += 13;
        } else if (l.compare(i, 7, "danicar") == 0 && (i + 7 == s.size() || s[i + 7] == '_' || s[i + 7] == '.')) {
            out += "mikucar";
            i += 7;
        } else {
            out += s[i++];
        }
    }
    return out;
}

} // namespace

Bytes mikuPackage(const u8* in, std::size_t n) {
    Bytes out(in, in + n);
    std::map<u32, u32> ids;  // of every renamed string, and of its tail without up to 3 characters
    for (std::size_t i = 0; i < n;) {
        std::size_t e = i;
        while (e < n && in[e] >= 32 && in[e] <= 126)
            ++e;
        if (e - i >= 6 && e < n && in[e] == 0) {
            const std::string s(reinterpret_cast<const char*>(in + i), e - i), t = renamed(s);
            if (t != s) {
                std::memset(&out[i], 0, s.size());
                std::memcpy(&out[i], t.data(), t.size());
                for (std::size_t k = 0; k < 4; ++k)
                    for (const std::string& u : {s.substr(k), lower(s.substr(k))})
                        if (const std::string v = renamed(u); v != u)
                            ids[fnv(u)] = fnv(v);
            }
        }
        i = e + 1;
    }
    std::vector<bool> maybe(65536);
    for (const auto& [a, b] : ids)
        maybe[a & 0xffff] = true;
    auto replace = [&](std::size_t o, const std::map<u32, u32>& m) {
        const u32 v = le32(&out[o]);
        if (!maybe[v & 0xffff])
            return false;
        const auto it = m.find(v);
        if (it == m.end())
            return false;
        set32(&out[o], it->second);
        return true;
    };
    for (std::size_t o = 0; o + 4 <= n; o += 4)
        replace(o, ids);
    // A resource's own id also stands at odd places.
    std::map<u32, u32> own;
    bool bad = false;
    for (const Block& b : blocks(Data(in, n, &bad), false)) {
        const std::size_t at = b.o + (b.h[7] ? 32u : 52u);
        if (b.h[0] == kRel || at + 4 > n)
            continue;
        if (const auto it = ids.find(le32(in + at)); it != ids.end())
            own[it->first] = it->second;
    }
    for (std::size_t o = 0; !own.empty() && o + 4 <= n;)
        o += replace(o, own) ? 4 : 1;
    return out;
}

bool mikuVoiceBank(const Bytes& in, Bytes& out) {
    // The one this was worked out on: 132 sounds, all replaced by the mod.
    if (in.size() != 10940 || crc32(in.data(), in.size()) != kDanicaBankCrc)
        return false;
    // Ids shared by every racer's voice bank stay, the rest move up by one: free in all of the
    // game's banks and packs, as are the sounds' numbers plus one (checked for the Steam release).
    static constexpr u32 kShared[] = {223533364, 84900608};
    const u32 oldEvent = wwise("CHVO_DanicaPatrick"), newEvent = wwise("CHVO_CharmyBee");
    std::map<u32, u32> own;
    std::set<u32> media;
    std::size_t hirc = 0;
    for (std::size_t o = 0; o + 8 <= in.size(); o += 8 + le32(&in[o + 4]))
        if (!std::memcmp(&in[o], "HIRC", 4))
            hirc = o + 8;
    out = in;
    if (!hirc || std::memcmp(&in[0], "BKHD", 4) || le32(&in[12]) != wwise("Cvo_DanicaPatrick"))
        return false;
    set32(&out[12], wwise("Cvo_CharmyBee"));
    const u32 count = le32(&in[hirc]);
    for (int pass = 0; pass < 2; ++pass) {
        std::size_t o = hirc + 4;
        for (u32 i = 0; i < count; ++i) {
            if (o + 9 > in.size())
                return false;
            const u8 type = in[o];
            const std::size_t size = le32(&in[o + 1]), end = o + 5 + size;
            if (size < 4 || end > in.size())
                return false;
            const u32 id = le32(&in[o + 5]);
            if (pass == 0) {
                if (id != kShared[0] && id != kShared[1])
                    own[id] = id == oldEvent ? newEvent : id + 1;
                if (type == 2 && size >= 16)
                    media.insert(le32(&in[o + 17]));
            } else {
                if (const auto it = own.find(id); it != own.end())
                    set32(&out[o + 5], it->second);
                for (std::size_t k = o + 9; k + 4 <= end;) {
                    const u32 v = le32(&in[k]);
                    const auto it = own.find(v);
                    if (it != own.end() && v != oldEvent)
                        set32(&out[k], it->second);
                    else if (type == 2 && media.count(v))
                        set32(&out[k], v + 1);
                    else {
                        ++k;
                        continue;
                    }
                    k += 4;
                }
            }
            o = end;
        }
    }
    return true;
}

namespace {

// Wwise's package files (.pck): numbered banks and streams, one after another.
class Pack {
public:
    struct Item {
        u64 at;
        u32 size;
    };
    // `read` gets bytes from the package.
    template <class Read>
    bool open(const Read& read) {
        u8 h[28];
        if (!read(0, h, sizeof h) || std::memcmp(h, "AKPK", 4))
            return false;
        const u32 langs = le32(h + 12), bankBytes = le32(h + 16), streamBytes = le32(h + 20);
        if (langs > 65536 || bankBytes > (4u << 20) || streamBytes > (4u << 20))
            return false;
        std::vector<u8> t(static_cast<std::size_t>(bankBytes) + streamBytes);
        return read(28 + static_cast<u64>(langs), t.data(), t.size()) && table(t.data(), bankBytes, banks) &&
               table(t.data() + bankBytes, streamBytes, streams);
    }
    std::map<u32, Item> banks, streams;

private:
    static bool table(const u8* p, std::size_t n, std::map<u32, Item>& out) {
        if (n < 4)
            return n == 0;
        const u32 count = le32(p);
        if (static_cast<u64>(count) * 20 + 4 > n)
            return false;
        for (u32 i = 0; i < count; ++i) {
            const u8* e = p + 4 + 20 * static_cast<std::size_t>(i);
            out.emplace(le32(e), Item{static_cast<u64>(le32(e + 12)) * le32(e + 4), le32(e + 8)});
        }
        return true;
    }
};

// One picture cut from a menu sheet, whole 4x4 blocks around it, as a small DDS.
struct Cell {
    u32 name = 0;
    u32 x = 0, y = 0, w = 0, h = 0;
    Bytes dds;
};
bool cutPicture(const Bytes& sheet, u32 name, Cell& c) {
    bool bad = false;
    const Data d(sheet, &bad);
    if (!d.has(0, 0x1c) || std::memcmp(sheet.data(), "PTEX", 4))
        return false;
    const u32 count = d.le32(0x10);
    if (count > 4096)
        return false;
    for (u32 i = 0; i < count && !bad; ++i) {
        const std::size_t e = 0x1c + 40 * static_cast<std::size_t>(i);
        if (d.le32(e) != name)
            continue;
        const std::size_t t = 0x1c + 40 * static_cast<std::size_t>(count) + 8 * static_cast<std::size_t>(d.le32(e + 36));
        const Data dds = d.sub(0x10 + static_cast<std::size_t>(d.le32(t)), d.le32(t + 4));
        const u32 high = dds.le32(12), wide = dds.le32(16);
        if (bad || !dds.has(0, 128) || std::memcmp(dds.p, "DDS ", 4) || std::memcmp(dds.p + 84, "DXT3", 4) || !wide || !high ||
            wide > 8192 || high > 8192 || wide % 4)
            return false;
        float lo[2] = {2, 2}, hi[2] = {-1, -1};
        for (std::size_t k = 0; k < 8; ++k) {
            float v;
            const u32 b = d.le32(e + 4 + 4 * k);
            std::memcpy(&v, &b, 4);
            if (!(v >= 0 && v <= 1))
                return false;
            lo[k & 1] = std::min(lo[k & 1], v);
            hi[k & 1] = std::max(hi[k & 1], v);
        }
        auto px = [](float v, u32 size) { return static_cast<u32>(v * static_cast<float>(size) + 0.5f); };
        const u32 x0 = px(lo[0], wide), y0 = px(lo[1], high), x1 = px(hi[0], wide), y1 = px(hi[1], high);
        const u32 bx = x0 / 4, by = y0 / 4, bw = (x1 + 3) / 4 - bx, bh = (y1 + 3) / 4 - by;
        if (!bw || !bh)
            return false;
        c.name = name;
        c.x = x0 - bx * 4;
        c.y = y0 - by * 4;
        c.w = x1 - x0;
        c.h = y1 - y0;
        c.dds = dds.bytes(0, 128);
        put32(c.dds, 12, bh * 4);
        put32(c.dds, 16, bw * 4);
        put32(c.dds, 20, bw * bh * 16);
        put32(c.dds, 28, 0);
        for (u32 r = 0; r < bh; ++r)
            appBytes(c.dds, dds.bytes(128 + (static_cast<std::size_t>(by + r) * (wide / 4) + bx) * 16, static_cast<std::size_t>(bw) * 16));
        return !bad;
    }
    return false;
}

// Her menu pictures, for src/gridext/miku.h.
bool pictures(const std::function<bool(const std::string&, Buffer&)>& unpack, Bytes& out) {
    static const struct {
        const char* sheet;
        u32 names[2];
    } kSheets[] = {
        {"ui/frontend/newfe/mainfe_en.stz", {0x6dc641af, 0x9fd60e97}},  // character select, and focused
        {"ui/frontend/versus_overlay_screen/versus_overlay_screen_en.stz", {0xa5c6f172, 0}},
        {"ui/frontend/hud_elements/hud_elements_en.stz", {0x4fc6be9c, 0}},  // the map
        {"ui/frontend/leaderboard/leaderboard_en.stz", {0xce01a923, 0}},
    };
    std::vector<Cell> cells;
    for (const auto& s : kSheets) {
        Buffer file, sheet;
        if (!unpack(s.sheet, file) || file.n < 0x48)
            return false;
        const u32 size = le32(file.data() + 0x28), packed = le32(file.data() + 0x2c);
        if (packed > file.n - 0x48 || !inflateZlib(file.data() + 0x48, packed, size, sheet))
            return false;
        const Bytes b(sheet.data(), sheet.data() + sheet.n);
        for (u32 name : s.names)
            if (name && !cutPicture(b, name, cells.emplace_back()))
                return false;
    }
    out.clear();
    app32(out, 0x554b494d);  // "MIKU"
    app32(out, static_cast<u32>(cells.size()));
    u32 at = 8 + 20 * static_cast<u32>(cells.size());
    for (const Cell& c : cells) {
        app32(out, c.name);
        for (u32 v : {c.x, c.y, c.w, c.h})
            app16(out, static_cast<u16>(v));
        app32(out, at);
        app32(out, static_cast<u32>(c.dds.size()));
        at += static_cast<u32>(c.dds.size());
    }
    for (const Cell& c : cells)
        appBytes(out, c.dds);
    return true;
}

// The sheet with her full picture, shown after a race: named for Danica inside too, as the scene
// it stands in and the picture's own id (the racer table's ImageUnlockHash).
bool resultsSheet(const Buffer& in, Bytes& out) {
    constexpr std::size_t kHead = 0x48;
    if (in.n < kHead)
        return false;
    const u32 size = le32(in.data() + 0x28), packed = le32(in.data() + 0x2c);
    const u32 sceneAt = le32(in.data() + 0x30), scenePacked = le32(in.data() + 0x38);
    Buffer sheet;
    if (packed > in.n - kHead || sceneAt > in.n || scenePacked > in.n - sceneAt ||
        !inflateZlib(in.data() + kHead, packed, size, sheet) || sheet.n < 0x100)
        return false;
    u8* const d = sheet.data();
    const u32 scene = jenkins("CHAR_DANICAPATRICK");
    std::size_t at = 0;  // the scene's record comes last, after the texture
    for (std::size_t o = sheet.n - 0x80; o + 4 <= sheet.n; o += 4)
        if (le32(d + o) == scene)
            at = o;
    if (!at || le32(d + 0x1c) != 0xcefedfbf)
        return false;
    set32(d + 0x1c, jenkins("charmybee_RaceResults"));
    set32(d + at, jenkins("CHAR_CHARMYBEE"));

    // Packed again without compressing: half a megabyte, and no compressor needed.
    Bytes z{0x78, 0x01};
    u32 a = 1, b = 0;
    for (std::size_t o = 0; o < sheet.n; o += 65535) {
        const std::size_t n = std::min<std::size_t>(65535, sheet.n - o);
        z.push_back(o + n == sheet.n);
        app16(z, static_cast<u16>(n));
        app16(z, static_cast<u16>(~n));
        z.insert(z.end(), d + o, d + o + n);
    }
    for (std::size_t o = 0; o < sheet.n; ++o) {
        a = (a + d[o]) % 65521;
        b = (b + a) % 65521;
    }
    for (const u32 v : {b, a}) {
        z.push_back(static_cast<u8>(v >> 8));
        z.push_back(static_cast<u8>(v));
    }
    auto pad = [&] { out.resize(kHead + (out.size() - kHead + 63) / 64 * 64); };
    out.assign(in.data(), in.data() + kHead);
    set32(&out[0x2c], static_cast<u32>(z.size()));
    appBytes(out, z);
    pad();
    set32(&out[0x30], static_cast<u32>(out.size()));
    out.insert(out.end(), in.data() + sceneAt, in.data() + sceneAt + scenePacked);
    pad();
    set32(&out[0x3c], static_cast<u32>(out.size()));
    return true;
}

const struct {
    const char* from;
    const char* to;
} kPackages[] = {
    {"characters/danicapatrick/danicapatrick", "characters\\charmybee\\charmybee"},
    {"localcharacters/danicapatrick/danicapatrick", "localcharacters\\charmybee\\charmybee"},
    {"fecharacters/danicapatrick_fe/danicapatrick_fe", "fecharacters\\charmybee_fe\\charmybee_fe"},
};
constexpr const char* kPictures = "fecharacters\\charmybee_fe\\pictures.dat";
constexpr const char* kBank = "sound\\miku\\Cvo_CharmyBee.bnk";
const char* const kLanguages[] = {"en", "fr", "ge", "it", "jp", "sp", "us"};

} // namespace

std::vector<std::wstring> mikuInstalledFiles() {
    std::vector<std::wstring> out;
    for (const auto& p : kPackages)
        for (const char* half : {".cpu.spc", ".gpu.spc"})
            out.push_back(win::wide(std::string(p.to) + half));
    for (const char* l : kLanguages)
        out.push_back(win::wide(std::string("ui\\frontend\\raceresults\\raceresultscharmybee_") + l + ".stz"));
    out.push_back(win::wide(kPictures));
    out.push_back(win::wide(kBank));
    for (const miku::Sound& s : miku::kSounds) {
        const std::wstring p = L"sound\\miku\\" + std::to_wstring(s.file) + L".wem";
        if (std::find(out.begin(), out.end(), p) == out.end())
            out.push_back(p);
    }
    return out;
}

std::string convertMiku(const std::wstring& gameDir, const std::wstring& modelPath, const std::wstring& voicePath,
                        const std::wstring& staging, std::vector<MikuFile>& files,
                        const std::function<bool(float)>& step) {
    files.clear();
    auto save = [&](const std::string& path, const void* p, std::size_t n) {
        const std::wstring to = staging + L"\\" + std::to_wstring(files.size()) + L".new";
        if (!win::writeFileAtomic(to, {static_cast<const char*>(p), n}))
            return false;
        files.push_back({win::wide(path), to});
        return true;
    };

    // The model: three packages, the pictures and the results portraits.
    {
        File zip;
        std::vector<PackedFile> list;
        if (!zip.open(modelPath) || !listZip(zip, list))
            return kDamaged;
        const auto unpack = [&](const std::string& name, Buffer& out) {
            for (const PackedFile& e : list)
                if (lower(e.name) == name)
                    return unpackZip(zip, e, out);
            return false;
        };
        float done = 0;
        for (const auto& p : kPackages) {
            Buffer b;
            if (!unpack(std::string(p.from) + ".cpu.spc", b))
                return kDamaged;
            const Bytes cpu = mikuPackage(b.data(), b.n);
            if (!save(std::string(p.to) + ".cpu.spc", cpu.data(), cpu.size()))
                return kCantWrite;
            if (!step(done += 0.05f))
                return "";
            if (!unpack(std::string(p.from) + ".gpu.spc", b))
                return kDamaged;
            if (!save(std::string(p.to) + ".gpu.spc", b.data(), b.n))
                return kCantWrite;
            if (!step(done += 0.05f))
                return "";
        }
        Bytes pics;
        if (!pictures(unpack, pics))
            return kDamaged;
        if (!save(kPictures, pics.data(), pics.size()))
            return kCantWrite;
        for (const char* l : kLanguages) {
            Buffer b;
            if (!unpack(std::string("ui/frontend/raceresults/raceresultsdanicapatrick_") + l + ".stz", b))
                return kDamaged;
            Bytes sheet;
            if (!resultsSheet(b, sheet))
                return kDamaged;
            if (!save(std::string("ui\\frontend\\raceresults\\raceresultscharmybee_") + l + ".stz", sheet.data(), sheet.size()))
                return kCantWrite;
        }
    }
    if (!step(0.35f))
        return "";

    // Her voice bank: Danica's, from the player's game, under new numbers.
    {
        File f;
        Pack pack;
        if (!f.open(gameDir + L"\\Data\\sound\\SoundBanks.pck") ||
            !pack.open([&](u64 at, void* p, std::size_t n) { return f.read(at, p, n); }))
            return "The game's files can't be read.";
        const auto it = pack.banks.find(wwise("Cvo_DanicaPatrick"));
        Bytes danica, bank;
        if (it != pack.banks.end() && it->second.size < (1u << 20)) {
            danica.resize(it->second.size);
            if (!f.read(it->second.at, danica.data(), danica.size()))
                return "The game's files can't be read.";
        }
        if (!mikuVoiceBank(danica, bank))
            return kWrongGame;
        if (!save(kBank, bank.data(), bank.size()))
            return kCantWrite;
    }

    // Her sounds. The announcer's lines about her come from the mod's copy of the English pack.
    {
        File rar;
        std::vector<PackedFile> list;
        if (!rar.open(voicePath) || !listRar(rar, list))
            return kDamaged;
        std::size_t sounds = 0;
        for (const PackedFile& e : list) {
            const std::string name = e.name.substr(e.name.rfind('/') + 1);
            Buffer b;
            if (name == "StreamsEng.pck") {
                const bool ok = unpackRar(rar, e, b, [&](float f) { return step(0.4f + 0.5f * f); });
                if (!step(0.9f))
                    return "";
                if (!ok)
                    return b.n ? kDamaged : "There isn't enough memory free.";
                Pack pack;
                if (!pack.open([&](u64 at, void* p, std::size_t n) {
                        if (at > b.n || n > b.n - at)
                            return false;
                        std::memcpy(p, b.data() + at, n);
                        return true;
                    }))
                    return kDamaged;
                std::set<u32> got;
                for (const miku::Sound& s : miku::kSounds) {
                    if (s.line >= miku::kLineCount || !got.insert(s.file).second)
                        continue;
                    const auto it = pack.streams.find(s.file - 1);
                    if (it == pack.streams.end() || it->second.at > b.n || it->second.size > b.n - it->second.at)
                        return kDamaged;
                    if (!save("sound\\miku\\" + std::to_string(s.file) + ".wem", b.data() + it->second.at, it->second.size))
                        return kCantWrite;
                }
            } else if (name.size() > 4 && name.ends_with(".wem")) {
                const std::string id = name.substr(0, name.size() - 4);
                if (id.size() > 10 || !std::all_of(id.begin(), id.end(), [](char c) { return c >= '0' && c <= '9'; }))
                    continue;
                if (!unpackRar(rar, e, b))
                    return kDamaged;
                if (!save("sound\\miku\\" + std::to_string(std::stoul(id) + 1) + ".wem", b.data(), b.n))
                    return kCantWrite;
                ++sounds;
            }
        }
        if (sounds != 135)
            return kDamaged;
    }
    step(1.f);
    return "";
}

} // namespace tl::racers
