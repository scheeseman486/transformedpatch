#pragma once
// Where every particle was half a frame ago, for the pictures in between that frame generation makes. Nothing is estimated: the
// game moves a particle by its velocity times the time gone by, and keeps both, and its age.
#include <d3d9.h>
#include "frame.h"
#include "motion.h"

namespace particles {

bool install(const motion::Patch& patch, frame::Log log);
void want(bool on); // from the next frame on

struct Drawing {
    const void* where;  // the system, or what stands for it: the game shows one system in many places
    const float* world; // the matrix of that, as the game has it
    IDirect3DVertexBuffer9* places; // three floats for each of the game's own points, at the same number. Null: not known
};
const Drawing* drawing(); // the draw going on, or null if it isn't one of particles

struct Counts { DWORD sets, drawn, unborn, differs; };
Counts counts(); // for tests, since the last call
void release(); // before a reset

} // namespace particles
