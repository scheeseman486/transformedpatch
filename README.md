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
- **Shadows hitting water are now filtered properly**
- **Seriously, shadows look so much better now** oh my god.
- **Full LOD at all distances**
- **Application native supersampling** FXAA remains, but if you have the GPU horsepower this results in the best image quality.
- **DLSS and FSR** antialiasing and upscaling, with motion vectors taken from the game itself. Cheaper than supersampling and visually great to my eye. DLSS needs an Nvidia RTX card; FSR works on any graphics card the patch runs on.
- **Real HDR output** using the game's own internal 16-bit HDR rendering. In-game HDR menu for separate brightness for the scene and the interface. Off by default.
- **WiiU Mii and Xbox 360 Avatar racers added to the roster** requires a copy of the Xbox 360 version. Doesn't overwrite existing racers.
- **Hatsune Miku as an extra racer**, with integrated downloader and installer in the launcher utilizing the mods on GameBanana.
- **Skippable logos, intro and credits** with the press of a button, or automatically, straight to the main menu.
- **A few other smaller fixes here and there** like explicit support for anisotropic filtering and full detail split-screen.

You need a legally owned copy of the game on Steam. Transformed Patch contains no game code or game data. This project isn't a recompilation but a code injection patch, so don't expect ports to other platformsm, though running it through Proton (specifically ProtonGE) is tested and supported.

It has two parts, in one download:

- **Transformed Launcher** replaces the game's rather busted `Launcher.exe` (which isn't actually a launcher lol). The new launcher replicates the functionality of the original configuration utility, but with a new, more controller friendly fullscreen UI. It also sets up Transformed Fix.
- **Transformed Fix** is a patch that fixes bugs and enhances the game as it runs, without changing the game's files: unlocked frame rate, DLSS and FSR, HDR, supersampling, anisotropic filtering, arbitrary aspect ratio, *much* better shadows and ambient occlusion, full-detail LODs.

# Downloads

Currently the patch is still in pre-release testing.

For Nvidia users, [v0.7.5](https://github.com/doitsujin/dxvk/releases/tag/v2.5.1) is recommended for now.
AMD GPUs are considerably less tested and FSR support on those cards is still a work in progress. Try [v0.7.5 upscaling fix test](https://github.com/scheeseman486/transformedpatch/releases/tag/v0.7.5-upscaling-fix-test) and report your findings in the ["Crashes and freezes" issue](https://github.com/scheeseman486/transformedpatch/issues/6).

# Transformed Patch

## The new launcher

The original game's launcher was pretty broken. Controller support was "handled" using mouse emulation and it's been known to crash on some setups. The new launcher is entirely new, runs at desktop resolution in fullscreen by default and has more traditional controller input. It also contains the patch, the Avatar/Mii racer importer and the Hatsune Miku installer.

- **Display:** Resolution, frame rate, V-Sync, HDR and split-screen, plus anti-aliasing (FXAA, FSR or DLSS), upscaling and supersampling.
- **Quality:** The game's detail options together with high LOD fixes, shadows and ambient occlusion.
- **Fixes:** A switch for each bug fix.
- **Mods:** Imports the Avatar and Mii racers from your own Xbox 360 copy of the game, adds Hatsune Miku (see below), and an option for patched online play.
- **Controls:** Controllers are detected and bound automatically, with button prompts for Xbox, PlayStation and Nintendo layouts. Race controls can be rebound on each controller and the keyboard; menu buttons cannot be rebound for the moment.
- **Settings:** allows you to configure the game's language, set an auto launch countdown and change the launcher's own window config (fullscreen or windowed).

The menu button next to **Launch** has **Launch unpatched**, which starts the game exactly as shipped, for official online play. Running it this way avoids hooking into the game executable entirely, and since 0.7 any mods/patches that are supplied through Transformed Launcher are located separately from the main game's datafiles.

Mouse cursor, keyboard or a controller works fine. Touch is untested, but *should* work. Let me know!

## Requirements

You need the Steam version of the game, on 64-bit Windows 10 or 11, or on Linux with **GE-Proton 11-1 or newer** (required for HDR, Valve's Proton doesn't work).

**On Windows** you also need a graphics card and driver that DXVK 2.7 supports:

- **Nvidia:** GTX 750 Ti, GTX 900 series or newer, with driver 546.09 or newer.
- **AMD:** RX 5000 series or newer, with driver 23.12.1 or newer. RX 400, RX 500 and Vega only work with some of AMD's last drivers for them, so try the newest one.
- **Intel:** Arc, or the graphics in an 11th generation Core or newer, with a driver from mid-2024 or newer.

With anything older, the patched game closes while it starts. You can put the `d3d9.dll` from the `x32` folder of [DXVK 2.5.1](https://github.com/doitsujin/dxvk/releases/tag/v2.5.1) into the game's `dxvk` folder instead, again after each update of the patch.

## Install

1. Download the latest version of Transformed Patch.
2. In the game folder (in Steam: right-click the game › Manage › Browse local files), rename the original `Launcher.exe` to `Launcher.original.exe` or feel free to send the file to the sun.
3. Extract everything from the zip into the game folder.
4. On Linux, choose GE-Proton in Steam: right-click the game › Properties › Compatibility.

Steam's **Configure** entry now opens Transformed Launcher. Start the game from there.

**Updating:** extract the new zip over the old version and start the launcher. It keeps your settings, moves added racers to their new place and removes files the new version doesn't need.

Steam's "Verify integrity of game files" puts the original `Launcher.exe` back. Extract the zip again to fix it.

`LauncherArt.pak` holds SEGA's logo and Sonic artwork. All rights to it belong to SEGA. It's distributed free of charge and non-commercially, and isn't covered by the project's licence. Without it, the launcher shows a plain text title.

### What goes where

The game's own files are never changed. Beside the game:

- `Launcher.exe` and `LauncherArt.pak`;
- `TransformedPatch\`: the patch and the added racers. The launcher makes this folder and keeps it up to date;
- `TransformedFix.ini`, the patch's settings, `TransformedFix.txt` and `TransformedFix.log`;
- `upscalers\`: AMD's FSR files, the program that runs FSR and DLSS, and Nvidia's DLSS file once you have downloaded it;
- `dxvk\d3d9.dll`: DXVK, used on Windows only (Proton uses its own). You can put your own there instead. The launcher never touches it, but extracting an update replaces it.

To remove everything, delete `Launcher.exe`, `LauncherArt.pak`, the `TransformedPatch`, `upscalers` and `dxvk` folders and every file whose name starts with `TransformedFix`. If you renamed the original launcher, give it its name back.

### Online play

Online play is disabled while the patch is on, unless you switch on **Enable patched online play (no VAC)** in Mods (`Enabled=1` under `[Online]`). Then you only meet others who have the patch and the same added racers and tracks, on servers without VAC. Can't find each other? Compare the **match code** under the switch: it must be the same for everyone. It is new and little tested. The game runs at 60 fps online and goes back to your frame rate afterwards.

When playing the game unpatched, online should work as normal.

## DLSS and FSR

Choose one under **Anti-aliasing** in Display. With **Upscaling** off they only smooth edges. Quality, Balanced and Performance also draw the scene smaller, for a higher frame rate. The interface always stays at full resolution.

- **FSR** comes with the patch and works on any graphics card the patch runs on.
- **DLSS** needs an Nvidia RTX card and a file of Nvidia's that isn't in the zip. Choose **Download and install** in Display, and the launcher gets it from Nvidia's GitHub page (59 MB).

The game's motion blur is never drawn while DLSS or FSR is on. They have only been tested on Linux with an Nvidia card so far. Reports from Windows, AMD and Intel are welcome!

## HDR

Switch it on with **HDR** in Display, or in the game under **Options › Display Options**, which is in the pause menu too. The brightness levels are set there: the screen's peak, the scene and the interface.

**HDR output** in Display is picked for your system: scRGB on Windows, HDR10 on Linux. You can switch, but HDR10 can look washed out on Windows, and scRGB is untested on Linux.

You need an HDR screen with HDR switched on in the system. On Linux you also need a Wayland desktop and these launch options:

```
PROTON_ENABLE_WAYLAND=1 PROTON_ENABLE_HDR=1 %command%
```

The game's motion blur is never drawn while HDR is on. On Windows, HDR has only been tested on one Nvidia laptop so far.

## Avatar and Mii

The Xbox 360 Avatar and WiiU Mii racers can be added to the PC game! No overwriting of existing characters required, it properly expands the roster.

You need a disc image (`.iso`) of your own Xbox 360 copy of Sonic & All Stars Racing Transformed. Yes, the Xbox version has both!

In Mods, choose **Import from disc**. If you place your disc image in the game folder you'll get a prompt to read from that; otherwise a file prompt opens. The conversion should take a moment, afterwards a switch can turn the racers off and on. While they're on, online play needs the patch's own online mode, and only finds players who have them too.

The Xbox 360 Avatar and Mii character assets aren't available, but the game has placeholder assets that are used instead. The Avatar racer uses a generic blue hologram that is supplied with the game. I had to get a bit more creative with the Mii racer, the game includes a body with a custom race suit, but no head. So I used the skull from the electrocution animation and a snazzy unused (I think? there was no material assigned to it) chauffeur hat. Spooky.

## Hatsune Miku

In Mods, choose **Download and install** next to Hatsune Miku. The launcher downloads two mods from GameBanana (251 MB), turns them into a racer of her own and switches her on. If you already have the two downloads, or want to get them yourself, choose **Install from zip files** instead and pick them: `hatsune_miku_58f4f.zip` and `hatsune_miku_voice_replacement_mod_v11_1512f.rar`, left as they are. A switch turns her off and on afterwards. As with Avatar and Mii, online play then needs the patch's own online mode.

All credit goes to the people who made the mods:

- Model: [Aucratic](https://gamebanana.com/mods/533965)
- Audio: [TheLightning](https://gamebanana.com/sounds/82550)

The mods replace Danica Patrick. Here Miku gets a slot of her own instead, with her own car, voice, announcer lines, All-Star music and menu pictures, and Danica keeps hers. None of the mods' files are in the launcher.

## Build

Needs mingw-w64 for i686, CMake 3.25 or later, Ninja, Python 3, and Wine to compile the fix's shaders.

The program that runs FSR and DLSS is only built if `TL_UPSCALER_SDKS` names a folder with the vendors' SDKs. It also needs mingw-w64 for x86_64 and LLVM's `ld.lld`. Without it, everything else still builds.

```sh
cmake --preset release
cmake --build --preset release
```

`build/release/` then holds:

- `Launcher.exe`, with the fix built in, and `LauncherArt.pak` (copied from the repository);
- `fix/`: the fix's loader and patch;
- `upscaler/`: the FSR and DLSS program, if it was built;
- the release zip, `TransformedPatch-<version>.zip`.

The `debug` preset builds with symbols, and `--target release_zip` zips a debug build too.

The first configure downloads SDL3, Dear ImGui, FreeType, libwebp and DXVK into `build/_downloads`, pinned by SHA-256 in `cmake/deps.cmake`.

## Layout

- `src/core/`: the game's config files, the first-run profile and the controller binder. No UI, no Win32.
- `src/platform/`: Win32: paths, displays, controllers (DirectInput, WMI), the log, starting the game.
- `src/app/`, `src/launch/`: `Launcher.exe`'s commands, the profile, setting up and updating the game folder, the DLSS download, the launch.
- `src/ui/`: the window: SDL3, Dear ImGui's draw lists, the screens.
- `src/fix/`: Transformed Fix: the loader, the patch and its shaders.
- `src/upscaler/`: the 64-bit program that runs FSR and DLSS for the game.
- `src/racers/`: the added racers. The Avatar and Mii import (disc and archive readers, the converter), Hatsune Miku's download and conversion (`miku.cpp`, `unpack.cpp`), and the install.
- `src/gridext/`: `gridext.asi`, the wider character grid, built into the exe.
- `assets/`: fonts, the controller database, and the fix's settings file and readme.
- `third_party/`: vendored libraries, unmodified.
- `licenses/`: licence texts, built into the exe (`Launcher.exe --licenses`).
- `tools/`: build steps: the asset packer and the shader compiler.
- `LauncherArt.pak`: SEGA's art, ready-made (see above).

## Licence

BSD 3-Clause: see [LICENSE](LICENSE). It covers the project's own code only. SEGA's art, DXVK, AMD's and Nvidia's files and the third-party material listed in [THIRD_PARTY.md](THIRD_PARTY.md) keep their own terms.

This software uses NVIDIA DLSS. © NVIDIA Corporation. FSR is AMD's FidelityFX Super Resolution.

## AI notice

AI was used in development of this project.
