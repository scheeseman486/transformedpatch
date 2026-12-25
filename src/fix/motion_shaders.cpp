#include "motion_shaders.h"

#include <algorithm>
#include <cstring>

namespace motion {

namespace {

// Direct3D 9 shader bytecode: one token for the instruction with its length, then one per register.
enum Op : uint32_t {
    Mov = 1, Add = 2, Sub = 3, Mad = 4, Mul = 5, Rcp = 6, Rsq = 7, Dp3 = 8, Dp4 = 9, Min = 10, Max = 11, Slt = 12, Sge = 13,
    Exp = 14, Log = 15, Lrp = 18, Frc = 19, Dcl = 31, Pow = 32, Crs = 33, Abs = 35, Nrm = 36, SinCos = 37, DefB = 47, DefI = 48,
    Def = 81, Cmp = 88, Comment = 0xfffe, End = 0xffff
};
enum File : uint32_t { Temp = 0, Input = 1, Constant = 2, Output = 6, Color = 8, Misc = 17 };
enum Usage : uint32_t { Position = 0, TexCoord = 5 };

constexpr uint32_t kVertex3 = 0xfffe0300, kPixel3 = 0xffff0300;
constexpr uint32_t kAll = 0xf, kSame = 0xe4; // every component; unswizzled
constexpr uint32_t kSlot = 10;              // TEXCOORD10 carries the position across. The game stops at 9

uint32_t fileOf(uint32_t t) { return (t >> 28 & 7) | (t >> 8 & 0x18); }
uint32_t indexOf(uint32_t t) { return t & 0x7ff; }
uint32_t maskOf(uint32_t t) { return t >> 16 & 0xf; }
bool relative(uint32_t t) { return t >> 13 & 1; }

constexpr uint32_t reg(uint32_t file, uint32_t index) { return 0x80000000 | (file & 7) << 28 | (file & 0x18) << 8 | index; }
constexpr uint32_t to(uint32_t file, uint32_t index, uint32_t mask = kAll) { return reg(file, index) | mask << 16; }
constexpr uint32_t from(uint32_t file, uint32_t index, uint32_t swizzle = kSame) { return reg(file, index) | swizzle << 16; }
constexpr uint32_t kX = 0x00, kZ = 0xaa, kZW = 0xee, kNegative = 1u << 24;

void put(std::vector<uint32_t>& out, uint32_t op, std::initializer_list<uint32_t> regs) {
    out.push_back(op | uint32_t(regs.size()) << 24);
    out.insert(out.end(), regs);
}
void declare(std::vector<uint32_t>& out, uint32_t usage, uint32_t index, uint32_t where) {
    put(out, Dcl, {0x80000000 | usage | index << 16, where});
}

struct Step { // one instruction
    uint32_t op;
    size_t at, count; // its first token, and how many follow
};

struct Program {
    const uint32_t* code;
    size_t start; // behind the version and the comments that follow it
    size_t end;   // of the End token
    std::vector<Step> steps;
};

bool read(const uint32_t* code, uint32_t version, Program& p) {
    if (code[0] != version) return false;
    p = {code, 1, 0, {}};
    for (size_t i = 1; i < 16384;) {
        const uint32_t t = code[i], op = t & 0xffff;
        if (op == End) {
            p.end = i;
            return true;
        }
        const size_t n = op == Comment ? t >> 16 & 0x7fff : t >> 24 & 0xf;
        if (op != Comment) p.steps.push_back({op, i, n});
        else if (p.steps.empty()) p.start = i + 1 + n;
        i += 1 + n;
    }
    return false;
}

bool declares(const Step& s) { return s.op == Dcl || s.op == Def || s.op == DefI || s.op == DefB; }

// Which components of one source an instruction reads, given which of its results matter.
// 0 for instructions this doesn't know.
uint32_t reads(uint32_t op, uint32_t source, uint32_t wanted) {
    uint32_t lanes;
    switch (op) {
    case Mov: case Add: case Sub: case Mad: case Mul: case Min: case Max: case Slt: case Sge: case Frc: case Abs: case Lrp: case Cmp:
        lanes = wanted;
        break;
    case Dp3: case Crs: case Nrm:
        lanes = 7;
        break;
    case Dp4: case Rcp: case Rsq: case Exp: case Log: case Pow: case SinCos:
        lanes = kAll;
        break;
    default:
        return 0;
    }
    uint32_t read = 0;
    for (int i = 0; i < 4; i++)
        if (lanes >> i & 1) read |= 1u << (source >> (16 + 2 * i) & 3);
    return read;
}

// The constants that change from frame to frame, and where last frame's are kept.
uint32_t lastConstant(uint32_t c) {
    if (c >= 128 && c < 131) return c - 128 + kLastWorld;
    if (c >= 131 && c < 134) return c - 131 + kLastView;
    if (c >= 138 && c < 142) return c - 138 + kLastViewProjection;
    return c == 145 ? kLastTime : c;
}
// More of the same, but not kept: a position that depends on them can't be redone.
bool unknownConstant(uint32_t c) { return (c >= 134 && c < 138) || (c >= 142 && c < 145); }

// Where each water shader has the light from the ground, by instruction, and in which register.
struct Water {
    uint32_t hash;
    uint32_t deep;             // before this one, `ground` is that light and `depth` how much of it the water hides
    uint32_t ground, depth;
    uint32_t foam, foamCover;  // before this one, foam hides `foamCover` of what is left. 0: none
    uint32_t total, all;       // after this one, `all` is the whole light, reflection included
    uint32_t shadow;           // so many instructions from the first on work out r0.x, 1 in the light and 0 in shadow
    uint32_t maps;             // from three inputs from this one on: where in each map, and the depth there
    uint32_t distance;         // to the camera
    bool split;                // the inputs are for a whole map, in w is one coordinate of the place each. Else: the distance from the map's middle, squared
};
constexpr uint32_t kYZW = 0xf9, kXZW = 0xf8, kW = 0xff; // swizzles: .yzww .xzww .wwww
constexpr Water kWater[] = {
    {0x9b97132b, 85, from(Temp, 2), from(Temp, 4, kW), 0, 0, 104, from(Temp, 0), 19, 4, from(Input, 1, kW), false},
    {0xc1b7527a, 104, from(Temp, 2), from(Temp, 4, kW), 0, 0, 123, from(Temp, 0), 19, 4, from(Input, 1, kW), false},
    {0xf73c4c87, 94, from(Temp, 0, kYZW), from(Temp, 1, kX), 0, 0, 112, from(Temp, 0), 32, 5, from(Input, 0, kZ), true},
    {0x6cfade05, 82, from(Temp, 0, kYZW), from(Temp, 1, kX), 0, 0, 101, from(Temp, 0), 19, 4, from(Input, 1, kW), false},
    {0x8e4a4949, 118, from(Temp, 0, kYZW), from(Temp, 1, kX), 123, from(Temp, 1, kX), 138, from(Temp, 0, kXZW), 32, 5, from(Input, 2, kW), true},
};
const Water* waterOf(const Program& p) {
    uint32_t h = 2166136261u;
    const auto bytes = reinterpret_cast<const unsigned char*>(p.code);
    for (size_t i = 0; i < (p.end + 1) * 4; i++) h = (h ^ bytes[i]) * 16777619u;
    for (const Water& w : kWater)
        if (w.hash == h) return &w;
    return nullptr;
}

} // namespace

bool rewriteVertex(const uint32_t* code, bool lastVertex, std::vector<uint32_t>& out) {
    Program p;
    if (!read(code, kVertex3, p)) return false;

    uint32_t position = ~0u, vertex = ~0u, outputs = 0, inputs = 0;
    for (const Step& s : p.steps) {
        if (s.op != Dcl) continue;
        const uint32_t what = code[s.at + 1], where = code[s.at + 2], usage = what & 0x1f, index = what >> 16 & 0xf;
        if (fileOf(where) == Output) {
            outputs |= 1u << indexOf(where);
            if (usage == Position && index == 0) position = indexOf(where);
            if (usage == TexCoord && index == kSlot) return false;
        } else if (fileOf(where) == Input) {
            inputs |= 1u << indexOf(where);
            if (usage == Position && index == 0) vertex = indexOf(where);
            if (usage == Position && index == 1) return false;
        }
    }
    uint32_t freeOutput = 0, freeInput = 0;
    while (outputs >> freeOutput & 1) freeOutput++;
    while (inputs >> freeInput & 1) freeInput++;
    if (position == ~0u || vertex == ~0u || freeOutput > 11 || freeInput > 15) return false;

    // Backwards from the position: only the instructions it depends on.
    std::vector<const Step*> path;
    uint32_t wantedPosition = kAll, wanted[32] = {}, temps = 0;
    bool camera = false;
    for (size_t k = p.steps.size(); k--;) {
        const Step& s = p.steps[k];
        if (declares(s) || !s.count) {
            if (!declares(s) && s.op) return false; // a loop or a branch
            continue;
        }
        const uint32_t result = code[s.at + 1], file = fileOf(result);
        if (code[s.at] >> 28 & 1 || relative(result)) return false;
        uint32_t* want = file == Temp && indexOf(result) < 32 ? &wanted[indexOf(result)] : file == Output && indexOf(result) == position ? &wantedPosition : nullptr;
        if (!want) {
            if (file != Output && file != Temp) return false; // address registers, predicates
            continue;
        }
        const uint32_t gives = *want & maskOf(result);
        if (!gives) continue;
        *want &= ~gives;
        path.push_back(&s);
        for (size_t i = 2; i <= s.count; i++) {
            const uint32_t t = code[s.at + i], n = indexOf(t), lanes = reads(s.op, t, gives);
            if (!lanes || relative(t)) return false;
            if (fileOf(t) == Temp && n < 32) {
                wanted[n] |= lanes;
                temps |= 1u << n;
            } else if (fileOf(t) == Constant) {
                if (unknownConstant(n)) return false;
                camera |= n >= 138 && n < 142;
            } else if (fileOf(t) != Input) return false;
        }
        if (file == Temp) temps |= 1u << indexOf(result);
    }
    if (!camera || wantedPosition) return false;
    for (uint32_t w : wanted)
        if (w) return false; // read before it was written
    uint32_t spare = 0;
    while (spare < 32 && temps >> spare & 1) spare++;
    if (spare == 32) return false;

    out.assign(code, code + p.start);
    declare(out, TexCoord, kSlot, to(Output, freeOutput, 7));
    if (lastVertex) declare(out, Position, 1, to(Input, freeInput));
    out.insert(out.end(), code + p.start, code + p.end);
    // At the end every temporary register is free again, so the same instructions run once more as they are.
    for (size_t k = path.size(); k--;) {
        const Step& s = *path[k];
        out.push_back(code[s.at]);
        const uint32_t result = code[s.at + 1];
        out.push_back(fileOf(result) == Output ? (result & ~(reg(31, 0x7ff) & 0x7fffffff)) | reg(Temp, spare) : result);
        for (size_t i = 2; i <= s.count; i++) {
            const uint32_t t = code[s.at + i], n = indexOf(t);
            const uint32_t swapped = fileOf(t) == Constant ? lastConstant(n) : lastVertex && fileOf(t) == Input && n == vertex ? freeInput : n;
            out.push_back((t & ~0x7ffu) | swapped);
        }
    }
    put(out, Mov, {to(Output, freeOutput, 7), from(Temp, spare, 0xf4)}); // x, y, w
    out.push_back(End);
    return true;
}

namespace {

// Whether the distance (the position's w) is worked out, not just passed on: only then a camera was involved.
bool hasDistance(const Program& p, uint32_t position) {
    uint32_t file = Output, index = position, lane = 3;
    for (size_t k = p.steps.size(); k--;) {
        const Step& s = p.steps[k];
        if (declares(s) || !s.count) continue;
        const uint32_t result = p.code[s.at + 1];
        if (fileOf(result) != file || indexOf(result) != index || !(maskOf(result) >> lane & 1)) continue;
        if (s.op != Mov) {
            for (size_t i = 2; i <= s.count; i++) {
                const uint32_t t = p.code[s.at + i];
                if (fileOf(t) == Temp) return true;
                if (fileOf(t) != Constant) continue;
                bool literal = false; // a number in the shader itself, as in 0 * x + 1
                for (const Step& d : p.steps) literal = literal || (d.op == Def && indexOf(p.code[d.at + 1]) == indexOf(t));
                if (!literal) return true;
            }
            return false;
        }
        const uint32_t t = p.code[s.at + 2];
        if (fileOf(t) != Temp) return false;
        file = Temp, index = indexOf(t), lane = t >> (16 + 2 * lane) & 3;
    }
    return false;
}

} // namespace

bool rewriteShift(const uint32_t* code, std::vector<uint32_t>& out, bool elsewhere) {
    Program p;
    if (!read(code, kVertex3, p)) return false;
    uint32_t position = ~0u, temp = 0;
    size_t place = 0;
    for (const Step& s : p.steps) {
        if (s.op == Def || s.op == DefI || s.op == DefB) continue;
        if (s.op == Dcl) {
            const uint32_t what = code[s.at + 1], index = what >> 16 & 0xf;
            if ((what & 0x1f) != Position) continue;
            if (fileOf(code[s.at + 2]) == Output && !index) position = indexOf(code[s.at + 2]);
            if (fileOf(code[s.at + 2]) == Input && index) return false;
            if (fileOf(code[s.at + 2]) == Input) place = s.at + 1;
            continue;
        }
        for (size_t i = 1; i <= s.count; i++) {
            const uint32_t t = code[s.at + i];
            if (fileOf(t) == Temp) temp = std::max(temp, indexOf(t) + 1);
            if (fileOf(t) == Output && relative(t)) return false;
            if (fileOf(t) == Constant && indexOf(t) >= kShift) return false;
        }
    }
    if (position == ~0u || temp > 31 || !hasDistance(p, position) || (elsewhere && !place)) return false;
    out.assign(code, code + p.end);
    if (elsewhere) out[place] |= 1u << 16;
    for (const Step& s : p.steps) {
        if (declares(s) || !s.count) continue;
        uint32_t& result = out[s.at + 1];
        if (fileOf(result) == Output && indexOf(result) == position) result = (result & ~(reg(31, 0x7ff) & 0x7fffffff)) | reg(Temp, temp);
    }
    put(out, Mad, {to(Temp, temp, 3), from(Constant, kShift), from(Temp, temp, kW), from(Temp, temp)});
    put(out, Mov, {to(Output, position), from(Temp, temp)});
    out.push_back(End);
    return true;
}

bool rewritePixel(const uint32_t* code, unsigned target, bool blended, std::vector<uint32_t>& out) {
    Program p;
    if (!read(code, kPixel3, p)) return false;
    uint32_t inputs = 0, temp = 0;
    bool pixel = false;
    for (const Step& s : p.steps) {
        if (s.op == Def || s.op == DefI || s.op == DefB) continue;
        for (size_t i = s.op == Dcl ? 2 : 1; i <= s.count; i++) {
            const uint32_t t = code[s.at + i], n = indexOf(t);
            if (fileOf(t) == Temp) temp = std::max(temp, n + 1);
            if (fileOf(t) == Color && n == target) return false;
            if (fileOf(t) == Constant && n >= kToPixels) return false;
            if (s.op != Dcl) continue;
            if (fileOf(t) == Input) inputs |= 1u << n;
            if (fileOf(t) == Misc && n == 0) pixel = true;
        }
    }
    uint32_t in = 0;
    while (inputs >> in & 1) in++;
    const Water* const water = waterOf(p);
    if (water) blended = false;
    if (in > 9 || temp > (water || blended ? 30 : 31)) return false;

    constexpr uint32_t kLiteral = kToPixels + 1; // no history, 1
    const float literal[4] = {kNoHistory, 1, 0, -0.5f};
    uint32_t bits[4];
    std::memcpy(bits, literal, sizeof bits);
    out.assign(code, code + p.start);
    put(out, Def, {to(Constant, kLiteral), bits[0], bits[1], bits[2], bits[3]});
    declare(out, TexCoord, kSlot, to(Input, in, 7));
    if (!pixel) declare(out, 0, 0, to(Misc, 0, 3));
    if (!water) {
        const size_t shift = out.size() - p.start;
        out.insert(out.end(), code + p.start, code + p.end);
        if (blended) { // its colour goes through a register of ours, to be read again
            for (const Step& s : p.steps) {
                if (declares(s) || !s.count) continue;
                uint32_t& result = out[s.at + 1 + shift];
                if (fileOf(result) == Color && indexOf(result) == 0) result = (result & ~(reg(31, 0x7ff) & 0x7fffffff)) | reg(Temp, temp + 1);
            }
            put(out, Mov, {to(Color, 0), from(Temp, temp + 1)});
        }
    } else {
        const float brightness[4] = {0.2126f, 0.7152f, 0.0722f, 2};
        std::memcpy(bits, brightness, sizeof bits);
        put(out, Def, {to(Constant, kBrightness), bits[0], bits[1], bits[2], bits[3]});
        const uint32_t ground = temp + 1, left = from(Temp, ground);
        size_t done = p.start;
        const auto copyTo = [&](size_t at) {
            out.insert(out.end(), code + done, code + at);
            done = at;
        };
        copyTo(p.steps[water->deep].at);
        put(out, Mad, {to(Temp, ground, 7), water->ground, water->depth | kNegative, water->ground});
        if (water->foam) {
            copyTo(p.steps[water->foam].at);
            put(out, Mad, {to(Temp, ground, 7), left, water->foamCover | kNegative, left});
        }
        copyTo(p.steps[water->total + 1].at);
        put(out, Dp3, {to(Temp, ground, 1), left, from(Constant, kBrightness)});
        put(out, Dp3, {to(Temp, ground, 2), water->all, from(Constant, kBrightness)});
        put(out, Mad, {to(Temp, ground, 8), from(Temp, ground, kX) | kNegative, from(Constant, kBrightness, kW), from(Temp, ground, 0x55)});
        copyTo(p.end);
    }
    put(out, Rcp, {to(Temp, temp, 4), from(Input, in, kZ)});
    put(out, Mul, {to(Temp, temp, 3), from(Input, in), from(Temp, temp, kZ)});
    put(out, Mad, {to(Temp, temp, 3), from(Temp, temp), from(Constant, kToPixels), from(Constant, kToPixels, kZW)});
    put(out, Add, {to(Temp, temp, 3), from(Temp, temp), from(Misc, 0) | kNegative});
    put(out, Cmp, {to(Temp, temp, 3), from(Input, in, kZ) | kNegative, from(Constant, kLiteral, kX), from(Temp, temp)}); // behind the camera
    put(out, Mov, {to(Temp, temp, 12), from(Constant, kLiteral, 0x55)});
    if (blended) put(out, Add, {to(Temp, temp + 1, 8), from(Temp, temp + 1), from(Constant, kLiteral, kW)});
    if (water || blended) put(out, Cmp, {to(Temp, temp, 8), from(Temp, temp + 1, kW), from(Constant, kLiteral, 0x55), from(Constant, kLiteral, kZ)});
    if (blended) put(out, Mul, {to(Temp, temp, 3), from(Temp, temp), from(Temp, temp, kW)}); // for blending with ONE as well
    put(out, Mov, {to(Color, target), from(Temp, temp)});
    out.push_back(End);
    return true;
}

bool rewriteLayer(const uint32_t* code, std::vector<uint32_t>& out) {
    Program p;
    if (!read(code, kPixel3, p)) return false;
    uint32_t temp = 0;
    for (const Step& s : p.steps) {
        if (declares(s)) continue;
        for (size_t i = 1; i <= s.count; i++) {
            const uint32_t t = code[s.at + i];
            if (fileOf(t) == Temp) temp = std::max(temp, indexOf(t) + 1);
            if (fileOf(t) == Color && indexOf(t)) return false;
        }
    }
    if (temp > 31) return false;
    out.assign(code, code + p.end);
    for (const Step& s : p.steps) {
        if (declares(s) || !s.count) continue;
        uint32_t& result = out[s.at + 1];
        if (fileOf(result) == Color) result = (result & ~(reg(31, 0x7ff) & 0x7fffffff)) | reg(Temp, temp);
    }
    put(out, Mov, {to(Color, 0), from(Temp, temp)});
    put(out, Mov, {to(Color, 1), from(Temp, temp)});
    out.push_back(End);
    return true;
}

bool rewriteShadow(const uint32_t* game, const uint32_t* filter, std::vector<uint32_t>& code) {
    constexpr uint32_t kOffset = 194, kReach = 190, kSplit = 195; // the game's, three each but the first
    constexpr uint32_t kOurs = 64, kRoom = 64;                        // for the filter's own numbers. No water shader uses these
    Program g, p, f;
    if (!read(game, kPixel3, g) || !read(code.data(), kPixel3, p) || !read(filter, kPixel3, f)) return false;
    const Water* const water = waterOf(g);
    if (!water) return false;

    uint32_t temp = 0;
    for (const Step& s : p.steps) {
        if (s.op == DefI || s.op == DefB) return false;
        if (s.op == Def) continue;
        for (size_t i = s.op == Dcl ? 2 : 1; i <= s.count; i++) {
            const uint32_t t = code[s.at + i];
            if (fileOf(t) == Temp) temp = std::max(temp, indexOf(t) + 1);
            if (fileOf(t) == Constant && indexOf(t) >= kOurs && indexOf(t) < kOurs + kRoom) return false;
        }
    }
    // The filter goes first, where every register is still free: its inputs become the first three, its own follow, and its
    // result stays in one that neither uses. Its numbers move out of the way.
    uint32_t own = 3, result = temp, input[16] = {}, number[224], numbers = 0;
    std::fill(std::begin(number), std::end(number), ~0u);
    for (const Step& s : f.steps) {
        const uint32_t what = filter[s.at + 1];
        if (s.op == Dcl && fileOf(filter[s.at + 2]) == Input) input[indexOf(filter[s.at + 2]) & 15] = what >> 16 & 0xf;
        if (s.op == Def) number[indexOf(what) % 224] = kOurs + numbers++;
        if (declares(s)) continue;
        for (size_t i = 1; i <= s.count; i++)
            if (fileOf(filter[s.at + i]) == Temp) result = std::max(result, own + indexOf(filter[s.at + i]) + 1);
    }
    if (numbers > kRoom || result > 31) return false;
    const auto moved = [&](uint32_t t) {
        const uint32_t n = indexOf(t), rest = t & ~(reg(31, 0x7ff) & 0x7fffffff);
        switch (fileOf(t)) {
        case Temp: return rest | reg(Temp, own + n);
        case Input: return rest | reg(Temp, input[n & 15]);
        case Color: return rest | reg(Temp, result);
        case Constant: return n < 224 && number[n] != ~0u ? rest | reg(Constant, number[n]) : t;
        }
        return t;
    };
    std::vector<uint32_t> before, body; // declarations go first
    for (const Step& s : f.steps) {
        if (s.op == Dcl) continue;
        std::vector<uint32_t>& to = declares(s) ? before : body;
        const size_t at = to.size();
        to.insert(to.end(), filter + s.at, filter + s.at + 1 + s.count);
        for (size_t i = 1; i <= (declares(s) ? 1 : s.count); i++) to[at + i] = moved(to[at + i]);
    }

    std::vector<uint32_t> places;
    for (uint32_t i = 0; i < 3; i++) {
        const uint32_t in = water->maps + i, at = i;
        if (water->split) {
            for (uint32_t k = 0; k < 3; k++) put(places, Mov, {to(Temp, at, 1u << k), from(Input, water->maps + k, kW)});
            put(places, Add, {to(Temp, at, 7), from(Temp, at), from(Constant, kReach + i) | kNegative});
            put(places, Dp3, {to(Temp, at, 8), from(Temp, at), from(Temp, at)});
            put(places, Mad, {to(Temp, at, 3), from(Input, in), from(Constant, kSplit + i), from(Constant, kSplit + i, kZW)});
        } else {
            put(places, Mov, {to(Temp, at, 11), from(Input, in)});
        }
        put(places, Mov, {to(Temp, at, 4), water->distance}); // one input at a time is all ps_3_0 can read
        put(places, Mad, {to(Temp, at, 4), from(Temp, at), from(Constant, kOffset, kX), from(Input, in, kZ)});
        if (water->split) put(places, Add, {to(Temp, at, 4), from(Temp, at), from(Constant, kOffset, 0x55) | kNegative});
    }

    size_t first = 0;
    while (first < p.steps.size() && declares(p.steps[first])) first++;
    if (first + water->shadow >= p.steps.size()) return false;
    // The game's own lookup stays: something later may use its other registers. The driver drops what nobody reads.
    const size_t start = p.steps[first].at, then = p.steps[first + water->shadow].at;
    std::vector<uint32_t> out(code.begin(), code.begin() + p.start);
    out.insert(out.end(), before.begin(), before.end());
    out.insert(out.end(), code.begin() + p.start, code.begin() + start);
    out.insert(out.end(), places.begin(), places.end());
    out.insert(out.end(), body.begin(), body.end());
    out.insert(out.end(), code.begin() + start, code.begin() + then);
    put(out, Mov, {to(Temp, 0, 1), from(Temp, result, kX)});
    out.insert(out.end(), code.begin() + then, code.end());
    code.swap(out);
    return true;
}

} // namespace motion
