#pragma once
// Last frame's shape of the game's water and lava. The game rebuilds each surface from waves every frame, as patches in
// finer or coarser grids, so the motion of its points is known only to whoever keeps them.
#include <d3d9.h>

namespace water {

bool install(bool (*call)(DWORD at, DWORD from, const void* to, const char* what));

bool drawing(IDirect3DDevice9* dev, UINT* firstVertex); // whether the vertices selected now are a surface's
const void* surfaceAt(UINT firstVertex);                // which one, or null

// Selects, as an extra stream, where each vertex of the surface that starts at `firstVertex` was last frame. Those that
// weren't drawn then are put at `nowhere`. False if there is none.
constexpr UINT kStride = 12;
bool selectLast(IDirect3DDevice9* dev, UINT stream, UINT firstVertex, const float (&nowhere)[3]);

void release(); // before a reset

} // namespace water
