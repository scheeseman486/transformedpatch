#pragma once
// AMD's or Nvidia's upscaler for the game's picture. They are 64-bit, so a helper beside the game runs them
// (src/upscaler): this starts it, hands it each frame's pictures in the graphics card's memory and takes the result back,
// all on the card's own time. Needs DXVK. If its files are missing, the helper can't start, or it ends, the patch is
// as with neither chosen from then on (fix.cpp, fallBack).
#include <d3d9.h>
#include "contact.h"
#include "frame.h"
#include "temporal.h"

namespace upscale {

enum class Method { None, Copy, Fsr, Dlss }; // Copy: for tests, the picture goes there and back as it is

// Why the folder can't serve these, such as "nvngx_dlss.dll isn't in upscalers", or nullptr if it can.
const char* missing(const wchar_t* folder, Method antialiasing, Method generation);
void install(const wchar_t* folder, frame::Log log); // where the helper and the vendors' files are
void want(Method antialiasing, Method generation); // two separate choices, and they needn't be the same maker's
void preset(int dlss); // which of DLSS's models ([Graphics] DlssPreset): 10 is J, 11 K, 12 L, 13 M. 0: Nvidia's choice
void fsrVersion(int major); // [Graphics] FsrVersion: 3 or 4. A card without FSR 4 gets 3, and the log says so
// How the antialiasing's start goes, for the note that outlives a hang (core/upscaler_trial.h). From any thread.
enum class Trial { Starting, Over, Hung }; // Over: it works, or failed without harm
void onTrial(void (*note)(Trial, const char* name)); // the name is as in "FSR 3.1.6", or "" before the helper has said
void debugPicture(bool on); // the vendor's own, in place of the result
Method wanted();           // for the antialiasing
bool active();             // either

// Once a frame, between frames. `w`, `h`: what the scene is drawn at, `toW`, `toH`: what the game shows it at.
struct Output { // the finished picture
    UINT w, h;
    bool hdr;      // HDR10
    float nits;    // the screen's brightest
};
void update(IDirect3DDevice9* dev, UINT w, UINT h, UINT toW, UINT toH, const Output& o);
bool ready(); // the helper is there
bool gaveUp(); // it failed or ended, and won't be started again for what is wanted
const char* why(); // it gave up, for the log
bool unproven(); // the helper has jobs and none has come back yet
bool generates(); // frames, as far as the last one tells: not in split-screen

struct Camera {
    float right[3], up[3], ahead[3], at[3];
    float nearest, farthest, fov, aspect; // fov is vertical, in radians
};
struct Frame {
    int view; // which of the frame's, from 0
    IDirect3DTexture9 *colour, *result, *motion, *depth; // the result may go back to `colour`, or be larger
    UINT w, h;
    temporal::Shift shift; // how far the picture is moved
    bool follows; // the same view was drawn a frame ago
    Camera camera;
};
// Right after the game's occlusion draw, for frame generation. `colour` and `result` aren't needed.
void occlusion(IDirect3DDevice9* dev, const Frame& f, const contact::Quad& q, bool blurred);
// Between two draws. False: the picture is as it was, though frame generation may have got what it needs.
bool run(IDirect3DDevice9* dev, const Frame& f);
// Then, once the game's own pictures are back in place (scaled::finish): the scene as it now is.
void finished(IDirect3DDevice9* dev, IDirect3DTexture9* scene);

// Frame generation: makes the picture halfway between the last finished one and this one. False: there is none to show, as in
// menus, split-screen, and after a cut or a teleport. Call it for every frame.
// `bare` is that picture without the interface.
bool between(IDirect3DDevice9* dev, IDirect3DTexture9* finished, IDirect3DTexture9* bare, IDirect3DTexture9* to);

void release(); // before a reset

} // namespace upscale
