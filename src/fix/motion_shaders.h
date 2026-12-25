#pragma once
// Rewrites the game's compiled shaders so that a model draw also writes how far each pixel moved since the last frame.
// Plain functions on Direct3D 9 bytecode, without a device: tests/fix/motion checks them against every shader of the game.
#include <cstdint>
#include <vector>

namespace motion {

// Vertex shader constants the rewritten shaders read. No shader of the game uses any above 208.
constexpr unsigned kLastWorld = 240;          // 3, last frame's c128: the part's matrix
constexpr unsigned kLastView = 243;           // 3, c131
constexpr unsigned kLastViewProjection = 246; // 4, c138
constexpr unsigned kLastTime = 250;           // 1, c145
constexpr unsigned kShift = 251;              // 1, see rewriteShift
// Pixel shader constant: half the viewport's size, and its middle, in pixels. y points down.
constexpr unsigned kToPixels = 222;
constexpr unsigned kBrightness = 221; // used by the water shaders, which define it themselves
// What is written where there is no last position. Far outside any picture.
constexpr float kNoHistory = 30000;

// The vertex shader also works out where the vertex was, by running its own position code again with last frame's constants.
// With `lastVertex` it takes last frame's vertex as well, from POSITION1.
// False if the shader doesn't place its vertices with the camera's matrix, or does something not foreseen here.
bool rewriteVertex(const uint32_t* code, bool lastVertex, std::vector<uint32_t>& out);

// The pixel shader also writes the motion to `target`: pixels, from here to where it was, x right, y down. With alpha 1.
// False if it already writes there, or has no room.
// Water shows two moving things at once, its surface and the ground below, and there is room for one motion. For the game's
// five water shaders alpha is 0 where the ground gives over half the light, before sparkle, foam and fog: draw them blended
// by source alpha, and the ground's own motion stays there.
// `blended`: a see-through model. Its own motion where it covers at least half, else that of what is behind it, by the same alpha.
bool rewritePixel(const uint32_t* code, unsigned target, bool blended, std::vector<uint32_t>& out);

// The vertex shader's picture moves by kShift.xy, in clip space per unit of distance: undoes the camera's jitter for things drawn after antialiasing.
// Anything else the shader works out stays as it is, so what it looks up in the jittered scene still fits.
// False for pictures drawn over the whole screen, which no camera moves.
// `elsewhere`: its points' places come from POSITION1 instead.
bool rewriteShift(const uint32_t* code, std::vector<uint32_t>& out, bool elsewhere = false);

// The pixel shader's colour goes to the second target as well. False if it writes there itself.
bool rewriteLayer(const uint32_t* code, std::vector<uint32_t>& out);

// The game's five water shaders look their shadow up themselves, with one hard-edged sample. This puts `filter` in place of
// that: KIND 3 of shadow.hlsl, compiled. `code` is the game's shader `game`, or what one of the above made of it.
// False, and `code` as it was, for any other shader.
bool rewriteShadow(const uint32_t* game, const uint32_t* filter, std::vector<uint32_t>& code);
constexpr uint32_t kWaterShaders[] = {0x9b97132b, 0xc1b7527a, 0xf73c4c87, 0x6cfade05, 0x8e4a4949};

} // namespace motion
