# Transformed Patch

A launcher and a runtime patch for *Sonic & All-Stars Racing Transformed*. Unofficial: not affiliated with SEGA or Sumo Digital.

- **A modern launcher** with better controller support and configurability.
- **Ultrawide support** minimizing graphical garbage at the sides and expanding UI graphics where appropriate.
- **Vertically split 2-player split-screen** for use with Ultrawide.
- **Unlocked framerate** without breaking vehicle handling.
- **High resolution shadowmaps** up to 4x (4096x4096).
- **Increased shadow draw distance** up to a 10x increase, when at max it's effectively impossible to see any shadow boundary. Rogue's Landing looks gorgeous.
- **Enhanced shadow and ambient occlusion filtering** eliminating grainy shadows.
- **Smoother shadow fade** eliminating the obvious shadow cut-off boundary.
- **Seriously, shadows look so much better now** oh my god.
- **Full LOD at all distances**
- **Application native supersampling** FXAA remains but if you have the GPU horsepower, this cleans up aliasing substantially.
- **HDR output** with real highlights from the game's own lighting, separate brightness for the scene and the interface, and settings you can change mid-race. Off by default.
- **WiiU Mii and Xbox 360 Avatar racers added to the roster** requires a copy of the Xbox 360 version. Doesn't overwrite existing racers.
- **Hatsune Miku as an extra racer**, downloaded and installed for you from two mods on GameBanana. Danica Patrick stays.
- **A few other smaller fixes here and there** like explicit support for anisotropic filtering and full detail split-screen.

You need a legally owned copy of the game on Steam. Transformed Patch contains no game code or game data.

It has two parts bundled together, though each works without the other:

- **Transformed Launcher** replaces the game's rather busted `Launcher.exe` (which isn't actually a launcher lol). The new launcher replicates the functionality of the original configuration utility, but with a new, more controller friendly fullscreen UI. It also installs Transformed Fix and holds its settings.
- **Transformed Fix** is an ASI patch that fixes bugs and enhances the game: unlocked frame rate, supersampling, anisotropic filtering, arbitrary aspect ratio, *much* better shadows and ambient occlusion, full-detail LODs.

## The new launcher

The original game's launcher was pretty broken. Controller support was "handled" using mouse emulation and it's been known to crash on some setups. The new launcher is entirely new, runs at desktop resolution in fullscreen by default and has more traditional controller input. It also contains the patch, the Avatar/Mii racer importer and the Hatsune Miku installer.

- **Display:** Resolution, frame rate, V-Sync, HDR and split-screen, plus anti-aliasing (FXAA, FSR or DLSS), upscaling and supersampling.
- **Quality:** The game's detail options together with the patch's better models, shadows and ambient occlusion. One button brings the recommended settings back.
- **Fixes:** A switch for each bug fix.
- **Mods:** Imports the Avatar and Mii racers from your own Xbox 360 copy of the game, adds Hatsune Miku (see below), and switches patched online play on.
- **Controls:** Controllers are detected and bound automatically, with button prompts for Xbox, PlayStation and Nintendo layouts. Race controls can be rebound on each controller and the keyboard; menu buttons cannot be rebound for the moment.
- **Settings:** allows you to configure the game's language, set an auto launch countdown and change the launcher's own window config (fullscreen or windowed).

The menu button next to **Launch** has **Launch unpatched**, which starts the game without the patch, for official online play. Turn off the added racers in Mods first.

Mouse cursor, keyboard or a controller works fine. Touch is untested, but *should* work. Let me know!

## Install

1. Download the latest version of Transformed Patch.
2. In the game folder (in Steam: right-click the game › Manage › Browse local files), rename the original `Launcher.exe` to `Launcher.original.exe` or feel free to send the file to the sun.
3. Extract everything from the zip into the game folder.

Steam's **Configure** entry now opens Transformed Launcher.

Steam's "Verify integrity of game files" will probably break things, but installing from the zip again should fix it.

`LauncherArt.pak` holds SEGA's logo and Sonic artwork. All rights to it belong to SEGA. It's distributed free of charge and non-commercially, and isn't covered by the project's licence. Without it, the launcher shows a plain text title.

### The fix without the launcher

Extract everything from the supplied zip file into the game folder. Settings are in `TransformedFix.ini`; `TransformedFix.txt` says how to remove it. On Linux, Proton needs no launch options, except for HDR.

### The fix's files

- `d3d9.dll`, the loader. Extracting a zip replaces any `d3d9.dll` already there;
- `TransformedFix.asi`, the patch, and `TransformedFix.ini`, its settings;
- `dxvk\d3d9.dll`, DXVK, used on Windows only (Proton uses its own). The zips include a copy, but you can put your own there instead.

The launcher keeps the loader and patch in step with its own copy, and never touches `dxvk\`. To remove everything: turn off the added racers in Mods, then delete `Launcher.exe`, `LauncherArt.pak`, the `TransformedPatch`, `upscalers` and `dxvk` folders and every file whose name starts with `TransformedFix`.

Online play is disabled while the patch is on, unless you switch on **Enable patched online play (no VAC)** in Mods (`Enabled=1` under `[Online]`). Then you only meet others who have the patch and the same added racers and tracks, on servers without VAC. Can't find each other? Compare the **match code** under the switch: it must be the same for everyone. It is new and little tested. The game runs at 60 fps online and goes back to your frame rate afterwards.

## HDR

Switch it on with **HDR** in Display, or in the game under **Options › Display Options**, which is in the pause menu too. The brightness levels are set there: the screen's peak, the scene and the interface.

You need an HDR screen with HDR switched on in the system. On Linux you also need GE-Proton 11-1 or newer, a Wayland desktop and these launch options:

```
PROTON_ENABLE_WAYLAND=1 PROTON_ENABLE_HDR=1 %command%
```

The game's motion blur is never drawn while HDR is on. HDR hasn't been tested on Windows yet.

## Avatar and Mii

The Xbox 360 Avatar and WiiU Mii racers can be added to the PC game! No overwriting of existing characters required, it properly expands the roster.

You need:

- Transformed Fix;
- a disc image (`.iso`) of your own Xbox 360 copy of Sonic & All Stars Racing Transformed. Yes, the Xbox version has both!

In Mods, choose **Import from disc**. If you place your disc image in the game folder you'll get a prompt to read from that; otherwise a file prompt opens. The conversion should take a moment, afterwards a switch can turn the racers off and on. While they're on, online play needs the patch's own online mode, and only finds players who have them too.

The Xbox 360 Avatar and Mii character assets aren't available, but the game has placeholder assets that are used instead. The Avatar racer uses a generic blue hologram that is supplied with the game. I had to get a bit more creative with the Mii racer, the game includes a body with a custom race suit, but no head. So I used the skull from the electrocution animation and a snazzy unused (I think? there was no material assigned to it) chauffeur hat. Spooky.

## Hatsune Miku

In Mods, choose **Download and install** next to Hatsune Miku. The launcher downloads two mods from GameBanana (251 MB), turns them into a racer of her own and switches her on. If you already have the two downloads, or want to get them yourself, choose **Install from zip files** instead and pick them: `hatsune_miku_58f4f.zip` and `hatsune_miku_voice_replacement_mod_v11_1512f.rar`, left as they are. A switch turns her off and on afterwards. Needs Transformed Fix; as with Avatar and Mii, online play then needs the patch's own online mode.

All credit goes to the people who made the mods:

- Model: [Aucratic](https://gamebanana.com/mods/533965)
- Audio: [TheLightning](https://gamebanana.com/sounds/82550)

The mods replace Danica Patrick. Here Miku gets a slot of her own instead, with her own car, voice, announcer lines, All-Star music and menu pictures, and Danica keeps hers. None of the mods' files are in the launcher.

## Build

Needs mingw-w64 for i686, CMake 3.25 or later, Ninja, Python 3, and Wine to compile the fix's shaders.

```sh
cmake --preset release
cmake --build --preset release
```

`build/release/` then holds:

- `Launcher.exe`, with the fix built in, and `LauncherArt.pak` (copied from the repository);
- `fix/`: the fix's loader and patch;
- the release zips, `Recommended-TransformedPatch-<version>.zip` and `TransformedFix-<version>.zip`.

The `debug` preset builds with symbols, and `--target release_zip` zips a debug build too.

The first configure downloads SDL3, Dear ImGui, FreeType, libwebp and DXVK into `build/_downloads`, pinned by SHA-256 in `cmake/deps.cmake`.

## Layout

- `src/core/`: the game's config files, the first-run profile and the controller binder. No UI, no Win32.
- `src/platform/`: Win32: paths, displays, controllers (DirectInput, WMI), the log, starting the game.
- `src/app/`, `src/launch/`: `Launcher.exe`'s commands, the profile, installing the fix, the launch.
- `src/ui/`: the window: SDL3, Dear ImGui's draw lists, the screens.
- `src/fix/`: Transformed Fix: the loader, the patch and its shaders.
- `src/racers/`: the added racers. The Avatar and Mii import (disc and archive readers, the converter), Hatsune Miku's download and conversion (`miku.cpp`, `unpack.cpp`), and the install.
- `src/gridext/`: `gridext.asi`, the wider character grid, built into the exe.
- `assets/`: fonts, the controller database, and the fix's settings file and readme.
- `third_party/`: vendored libraries, unmodified.
- `licenses/`: licence texts, built into the exe (`Launcher.exe --licenses`).
- `tools/`: build steps: the asset packer and the shader compiler.
- `LauncherArt.pak`: SEGA's art, ready-made (see above).

## Licence

BSD 3-Clause: see [LICENSE](LICENSE). It covers the project's own code only. SEGA's art, DXVK and the third-party material listed in [THIRD_PARTY.md](THIRD_PARTY.md) keep their own terms.

## AI notice

AI was used in development of this project.
