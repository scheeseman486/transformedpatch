#pragma once
// Xbox 360 racer package -> PC racer package (docs/PLAN.md §6, Racers). A port of the
// avatarimport tools; its output matches theirs byte for byte. Shaders, constant-buffer
// descriptors and template materials come from the user's own PC game.

#include "racers/archives.h"
#include "racers/spc.h"

#include <functional>
#include <map>
#include <string>
#include <vector>

namespace tl::racers {

// Errors from the conversion. `bad` is set by any read past the end of a block.
struct Ctx {
    bool bad = false;
    std::string err;
    bool fail(std::string m) {
        if (err.empty())
            err = std::move(m);
        return false;
    }
    bool ok() const { return !bad && err.empty(); }
};

// --- block converters (each returns false and sets ctx.err on unexpected data) ---------------
bool isNodeType(u32 t);
bool convNode(Ctx& c, u32 t, Data d, const Relocs& R, Bytes& out);
bool convAnim(Ctx& c, Data d, Bytes& out);
bool convSkel(Ctx& c, Data d, const Relocs& R, Bytes& out);

// Texture: cpu block, DDS file for the .gpu half, relocations.
bool convTexture(Ctx& c, Data d, Data g, Bytes& cpu, Bytes& gpu, RelocList& r);

// A material, filled into a PC material `tpl` that uses the same shader.
struct ShaderMap {
    std::map<u32, u32> map;  // 360 shader -> PC shader
    u32 get(u32 s) const {
        auto it = map.find(s);
        return it == map.end() ? s : it->second;
    }
};
const ShaderMap& shaderMap360();
inline constexpr u32 kTintShader = 0x959e5195, kTintBase = 0xfcdf0373;
bool convMaterial(Ctx& c, Data d, Data tpl, const Relocs& tplRelocs, const ShaderMap& shm, bool own, u32 ownId,
                  u32 ownBase, Bytes& out, RelocList& r);
// The PC carpaint shader rebuilt as the tint version the PC game lacks.
bool tintShader(Ctx& c, const Bytes& d, const Bytes& g, const Relocs& R, Bytes& outD, Bytes& outG);

// --- models -----------------------------------------------------------------------------------
struct Elem {  // one vertex element: stream, ?, offset, type, count, usage, usage index
    u8 s, f;
    u16 off;
    u8 t, n, u, z;
    bool operator==(const Elem&) const = default;
};
struct VB {  // a vertex or index buffer: [3] count, [4] stride, [6] offset in the GPU data
    u32 v[7];
};
struct Mesh {
    u32 mat = 0, base = 0, istart = 0, decl = 0;
    u32 vb[3] = {0, 0, 0};
    u32 ib = 0;
    u32 raw0 = 3, raw3 = 1;
    double box[7] = {};
    u32 ni = 0, x = 0, nv = 0, y = 0;
    bool hasBones = false;
    std::vector<float> weights;  // nv * 4, as float32
    std::vector<int> bones;      // nv * 4
};
struct Draw {
    u32 mesh = 0, A = 0xffffffff, J = 0xffffffff, mat = 0, vis = 0, lod = 0;
    bool skinned = false;
    u32 skinN = 0, skinMo = 0, skinIo = 0;
};
struct Model {
    std::vector<u32> h;  // the model header, 30 words
    std::vector<Mesh> ms;
    std::map<u32, VB> vbs;
    std::map<u32, std::vector<Elem>> dc;
    std::vector<Draw> D;
    Bytes g;
};
bool readModel360(Ctx& c, Data d, Data g, Model& m);

// The Mii's head, from parts of the user's own characters/Mii package.
struct HeadPart {
    std::vector<double> p, n, uv;  // nv*3, nv*3, nv*2
    std::vector<u16> t;            // triangles
};
struct Extra {
    std::vector<u32> ids;  // material ids added to the model
    std::vector<HeadPart> parts;
    double top = 1.45;
};
bool convModel(Ctx& c, Data d, Data g, const Relocs& R, const Extra* extra, Bytes& cpu, Bytes& gpu, RelocList& r);

namespace miihead {
inline constexpr std::string_view kModel = "se_entity_mii_mesh.model";
bool materials(Ctx& c, const std::vector<Block>& HL, std::vector<Bytes>& out);
bool textures(Ctx& c, const std::vector<Block>& HL, std::vector<const Block*>& out);  // to add
bool ids(Ctx& c, const std::vector<Block>& HL, std::vector<u32>& out);
bool parts(Ctx& c, const std::vector<Block>& HL, Data gpu, std::vector<HeadPart>& out);
bool attach(Ctx& c, const std::vector<HeadPart>& parts, u32 nmat, Model& m, std::vector<u16>& ibuf);
} // namespace miihead

// --- the PC game's shaders, descriptors and template materials ---------------------------------
// The first of each in the PC packages in name order, found on demand.
class PcLibrary {
public:
    explicit PcLibrary(const PcArchives& pc) : pc_(pc) {}
    struct Found {
        std::string pkg;  // ".cpu.spc" path
        std::size_t k;
    };
    // Each finds the first package that has it, scanning further as needed.
    const Found* shader(u32 id);
    const Found* cb(u32 id);
    const Found* material(u32 shader);
    // Block k of a package: data without padding, its GPU data, relocations.
    bool get(Ctx& c, const Found& f, Bytes& d, Bytes& g, Relocs& R);
    // After each PC package read; returning false stops the search (cancel).
    std::function<bool(std::size_t scanned, std::size_t total)> onScan;

private:
    bool scanNext();
    const PcArchives& pc_;
    std::vector<std::string> order_;
    std::size_t next_ = 0;
    bool started_ = false, stopped_ = false;
    std::map<u32, Found> shaders_, cbs_, mats_;
    struct Cached {
        std::string pkg;
        Bytes cpu, gpu;
    };
    std::vector<Cached> cache_;
};

// One package: q is the console path, e.g. "characters/Mii/Mii". `step` gets the part done
// (0..1) and returns false to stop.
using ReadPackage = std::function<bool(const std::string& q, Bytes& cpu, Bytes& gpu)>;
bool convertPackage(Ctx& c, const std::string& q, const ReadPackage& read, PcLibrary& lib, Bytes& cpu, Bytes& gpu,
                    const std::function<bool(float)>& step);

} // namespace tl::racers
