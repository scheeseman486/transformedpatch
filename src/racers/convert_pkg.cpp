// One racer package, Xbox 360 -> PC (avatarimport convert.py), and the PC game's library of
// shaders, constant-buffer descriptors and template materials (pclib.py), found on demand.

#include "racers/convert.h"

#include <algorithm>

namespace tl::racers {

namespace {
constexpr std::string_view kCpu = ".cpu.spc";
bool endsWith(const std::string& s, std::string_view e) {
    return s.size() >= e.size() && s.compare(s.size() - e.size(), e.size(), e) == 0;
}
std::string gpuName(const std::string& cpu) {
    std::string g = cpu;
    g.replace(g.size() - kCpu.size(), 5, ".gpu.");
    return g;
}
} // namespace

bool PcLibrary::scanNext() {
    if (!started_) {
        started_ = true;
        for (const auto& [name, e] : pc_.index().entries)
            if (endsWith(name, kCpu))
                order_.push_back(name);  // std::map: already in name order
    }
    if (stopped_ || next_ >= order_.size())
        return false;
    const std::string& q = order_[next_++];
    Bytes b;
    if (pc_.read(q, b)) {
        bool bad = false;
        const std::vector<Block> L = blocks(Data(b, &bad), false);
        for (std::size_t k = 0; k < L.size(); ++k) {
            const Block& x = L[k];
            const u32 t = x.h[0], i = x.d.n >= 4 ? x.d.le32(0) : 0;
            if (t == kShd)
                shaders_.try_emplace(i, Found{q, k});
            else if (t == kCbd)
                cbs_.try_emplace(i, Found{q, k});
            else if (t == kMat && x.d.n >= 16)
                mats_.try_emplace(x.d.le32(12), Found{q, k});
        }
    }
    if (onScan && !onScan(next_, order_.size())) {
        stopped_ = true;
        return false;
    }
    return true;
}

namespace {
template <class M>
const PcLibrary::Found* lookup(M& m, u32 id, const std::function<bool()>& more) {
    while (true) {
        auto it = m.find(id);
        if (it != m.end())
            return &it->second;
        if (!more())
            return nullptr;
    }
}
} // namespace

const PcLibrary::Found* PcLibrary::shader(u32 id) { return lookup(shaders_, id, [this] { return scanNext(); }); }
const PcLibrary::Found* PcLibrary::cb(u32 id) { return lookup(cbs_, id, [this] { return scanNext(); }); }
const PcLibrary::Found* PcLibrary::material(u32 s) { return lookup(mats_, s, [this] { return scanNext(); }); }

bool PcLibrary::get(Ctx& c, const Found& f, Bytes& d, Bytes& g, Relocs& R) {
    auto it = std::find_if(cache_.begin(), cache_.end(), [&](const Cached& x) { return x.pkg == f.pkg; });
    if (it == cache_.end()) {
        Cached x;
        x.pkg = f.pkg;
        if (!pc_.read(f.pkg, x.cpu) || !pc_.read(gpuName(f.pkg), x.gpu))
            return c.fail("The game's files can't be read.");
        if (cache_.size() >= 8)
            cache_.erase(cache_.begin());
        cache_.push_back(std::move(x));
        it = cache_.end() - 1;
    }
    bool bad = false;
    const std::vector<Block> L = blocks(Data(it->cpu, &bad), false);
    if (f.k >= L.size())
        return c.fail("PC package changed");
    const Block& x = L[f.k];
    d = x.data().bytes();
    g = Data(it->gpu, &bad).sub(x.g, x.h[5]).bytes();
    R = relmap(L, f.k, false);
    return !bad || c.fail("PC package cut short");
}

namespace {

struct Converted {
    Bytes d;
    RelocList r;
};

std::string hex8(u32 v) {
    char b[12];
    std::snprintf(b, sizeof b, "%08x", static_cast<unsigned>(v));
    return b;
}

// A material converted on a PC template; cb ids it refers to are added to cbn.
bool material(Ctx& c, PcLibrary& lib, Data d, bool head, Converted& out, std::vector<u32>& need,
              std::vector<u32>& cbn) {
    const ShaderMap& shm = shaderMap360();
    const u32 s = shm.get(d.be32(12));
    const bool own = !head && s == kTintShader;
    const u32 tplShader = own ? kTintBase : s;
    const PcLibrary::Found* f = lib.material(tplShader);
    if (!f)
        return c.fail("No PC material with shader " + hex8(tplShader));
    Bytes td, tg;
    Relocs TR;
    if (!lib.get(c, *f, td, tg, TR))
        return false;
    bool bad = false;
    if (!convMaterial(c, d, Data(td, &bad), TR, shm, own, s, kTintBase, out.d, out.r))
        return false;
    if (std::find(need.begin(), need.end(), s) == need.end())
        need.push_back(s);
    for (auto [o, kd] : out.r)
        if (kd == 0xe905cf43) {
            const u32 i = Data(out.d, &bad).le32(o);
            if (std::find(cbn.begin(), cbn.end(), i) == cbn.end())
                cbn.push_back(i);
        }
    return !bad || c.fail("material");
}

} // namespace

bool convertPackage(Ctx& c, const std::string& q, const ReadPackage& read, PcLibrary& lib, Bytes& cpuOut,
                    Bytes& gpuOut, const std::function<bool(float)>& step) {
    auto going = [&](float f) { return !step || step(f) || c.fail("cancelled"); };
    Bytes cpu, gpu;
    if (!read(q, cpu, gpu))
        return c.fail("The disc image can't be read.");
    const std::string p = "/" + lower(q) + "/";
    const bool wantHead = p.find("/mii/") != std::string::npos || p.find("/mii_fe/") != std::string::npos;
    Bytes hcpu, hgpu;
    if (wantHead && !read("characters/Mii/Mii", hcpu, hgpu))
        return c.fail("The disc image can't be read.");
    const Data C(cpu, &c.bad), G(gpu, &c.bad);
    const std::vector<Block> L = blocks(C, true);

    std::map<std::size_t, Converted> mats;
    std::vector<u32> need, cbn;
    for (std::size_t k = 0; k < L.size(); ++k) {
        if (L[k].h[0] != kMat)
            continue;
        if (!going(0.5f * static_cast<float>(k) / static_cast<float>(L.size())))
            return false;
        if (!material(c, lib, L[k].data(), false, mats[k], need, cbn))
            return false;
    }
    struct Tex {
        Bytes d, g;
        RelocList r;
    };
    std::vector<Converted> xm;
    std::vector<Tex> xt;
    Extra extra;
    bool haveExtra = false;
    if (wantHead) {
        const Data HC(hcpu, &c.bad), HG(hgpu, &c.bad);
        const std::vector<Block> HL = blocks(HC, true);
        std::vector<u32> have;
        for (const Block& x : L)
            if (x.h[0] == kTex)
                have.push_back(x.d.be32(0));
        std::vector<Bytes> hm;
        if (!miihead::materials(c, HL, hm))
            return false;
        for (const Bytes& d : hm) {
            Converted m;
            if (!material(c, lib, Data(d, &c.bad), true, m, need, cbn))
                return false;
            xm.push_back(std::move(m));
        }
        std::vector<const Block*> ht;
        if (!miihead::textures(c, HL, ht))
            return false;
        for (const Block* x : ht)
            if (std::find(have.begin(), have.end(), x->d.be32(0)) == have.end()) {
                Tex t;
                if (!convTexture(c, x->data(), HG.sub(x->g, x->h[5]), t.d, t.g, t.r))
                    return false;
                std::sort(t.r.begin(), t.r.end());
                xt.push_back(std::move(t));
            }
        if (!miihead::ids(c, HL, extra.ids) || !miihead::parts(c, HL, HG, extra.parts))
            return false;
        extra.top = 1.45;
        haveExtra = true;
    }

    PackageOut O;
    bool done = false, first = true;
    for (std::size_t k = 0; k < L.size(); ++k) {
        if (!going(0.5f + 0.5f * static_cast<float>(k) / static_cast<float>(L.size())))
            return false;
        const Block& x = L[k];
        const u32 t = x.h[0];
        if (t == kRel || t == kBind || t == kCbd || t == kShd)
            continue;
        if (t != kTex && !done) {
            done = true;
            for (const Tex& z : xt)
                O.add(kTex, 1, z.d, z.g, z.r);
            for (u32 i : cbn) {
                const PcLibrary::Found* f = lib.cb(i);
                if (!f)
                    return c.fail("No PC buffer layout " + hex8(i));
                Bytes d, g;
                Relocs R;
                if (!lib.get(c, *f, d, g, R))
                    return false;
                O.add(kCbd, 1, d, g, sorted(R));
            }
            for (u32 i : need) {
                const u32 src = i == kTintShader ? kTintBase : i;
                const PcLibrary::Found* f = lib.shader(src);
                if (!f)
                    return c.fail("No PC shader " + hex8(src));
                Bytes d, g;
                Relocs R;
                if (!lib.get(c, *f, d, g, R))
                    return false;
                if (i == kTintShader) {
                    Bytes d2, g2;
                    if (!tintShader(c, d, g, R, d2, g2))
                        return false;
                    d = std::move(d2);
                    g = std::move(g2);
                }
                O.add(kShd, 1, d, g, sorted(R));
            }
        }
        const Data d = x.data(), g = G.sub(x.g, x.h[5]);
        const Relocs R = relmap(L, k, true);
        if (t == kMat && first) {
            first = false;
            for (const Converted& m : xm)
                O.add(kMat, 1, m.d, {}, m.r);
        }
        Bytes D, Gd;
        RelocList r;
        if (t == kTex) {
            if (!convTexture(c, d, g, D, Gd, r))
                return false;
        } else if (t == kMat) {
            D = mats[k].d;
            r = mats[k].r;
        } else if (t == kMod) {
            const bool head = haveExtra && d.contains(miihead::kModel);
            if (!convModel(c, d, g, R, head ? &extra : nullptr, D, Gd, r))
                return false;
        } else if (t == kAni) {
            if (!convAnim(c, d, D))
                return false;
            r = sorted(R);
        } else if (t == kSke) {
            if (!convSkel(c, d, R, D))
                return false;
            r = sorted(R);
        } else if (isNodeType(t)) {
            if (!convNode(c, t, d, R, D))
                return false;
            r = sorted(R);
        } else {
            return c.fail("unknown block " + hex8(t));
        }
        O.add(t, x.h[7], D, Gd, r);
    }
    if (!c.ok())
        return c.fail("package cut short");
    cpuOut = std::move(O.cpu);
    gpuOut = std::move(O.gpu);
    return true;
}

} // namespace tl::racers
