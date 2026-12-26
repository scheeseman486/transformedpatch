# Third-party material

Transformed Patch's own code, the launcher and the fix, is under the BSD 3-Clause licence (`LICENSE`). That licence doesn't extend to anything listed here.

Transformed Patch is free and non-commercial. It is meant to be used alongside a legally owned copy of *Sonic & All-Stars Racing Transformed*. It contains no game code or game data, and the fix patches the game in memory only.

## SEGA artwork (`LauncherArt.pak`)

**All rights to the material inside `LauncherArt.pak` belong to SEGA.** The pack is distributed free of charge and non-commercially, for use with Transformed Patch only.

- The ready-made pack is in this repository and in the patch's release zip, beside `Launcher.exe`. The project owner added it and is responsible for it.
- It is not covered by the project's BSD licence.
- The artwork is never compiled into `Launcher.exe`. The pack carries this notice in its own `NOTICE.txt`.
- Without the pack, the launcher still works and shows a plain text title instead.

| In the pack | What it is | Rights | Origin |
|---|---|---|---|
| `logo.webp` (1000 × 476) | *Sonic & All-Stars Racing Transformed* logo | SEGA | Supplied by the project owner on 2026-12-22. Source URL not yet recorded. |
| `racer.webp` (1000 × 575) | Sonic in his car, promotional render | SEGA | Supplied by the project owner on 2026-12-22. Source URL not yet recorded. |

**Basis for use**

On 11 May 2021, Katie Chrzanowski (@KatieChrz), then SEGA's Sonic community manager, posted a thread about fan projects:
- [first post](https://x.com/KatieChrz/status/1391900579966844930)
- [follow-up](https://x.com/KatieChrz/status/1391900580847620099)

Her position was that non-profit fan use of Sonic material is usually fine: "So long as no profit is involved, there is usually* no issue". She added three things:
- she cannot promise that every piece of content is OK;
- SEGA handles outliers case by case;
- SEGA does not aim to shut down fan work.

This is an informal statement, not a licence.

**Conditions this project keeps:**
- The patch is free, with no donations, ads or paid tiers tied to it.
- The art stays in its own pack, separate from the program and its licence.
- The README says the patch needs a legal copy of the game.
- Nothing from the game's own files is redistributed.
- If SEGA asks, the art pack comes down and the launcher falls back to text.

**Avatar and Mii racers (not redistributed):** the launcher converts them on the user's own machine, from the user's own Xbox 360 disc image. The keys for the game's archives are read from the user's own copy of the game. Neither the disc's contents nor the keys are in the launcher or this repository.

**Hatsune Miku (not redistributed):** the launcher downloads two mods from GameBanana to the user's own machine when they ask for it, or takes copies they downloaded themselves, and converts them there. Both are under CC BY-NC-ND 4.0, so no part of them, changed or not, is in the launcher or this repository. The install pop-up names the authors and links to both pages.

| Mod | Author | Source |
|---|---|---|
| Model, menu pictures | Aucratic | https://gamebanana.com/mods/533965 (file 1254068) |
| Voice, announcer lines, music | TheLightning | https://gamebanana.com/sounds/82550 (file 1543309) |

Hatsune Miku is a character of Crypton Future Media.

**Old launcher images (not redistributed):** colours were sampled from the old launcher's `Images\*.png` and `ASN Logo.bmp` for the palette. No pixels from those files are copied.

## Controller data (embedded in the exe)

| Data | Licence | Source |
|---|---|---|
| `gamecontrollerdb.txt` (SDL_GameControllerDB), Windows entries only | zlib | https://github.com/mdqinc/SDL_GameControllerDB, revision 3fcd764d7663 |
| SDL's built-in gamepad mappings (part of SDL3) | zlib | https://github.com/libsdl-org/SDL |

`assets/gamecontrollerdb-windows.txt` holds the Windows lines of that revision. A newer `gamecontrollerdb.txt` placed beside `Launcher.exe` overrides the built-in copy.

## Fonts (embedded in the exe)

| Font | Version | Licence |
|---|---|---|
| Inter Medium, SemiBold, Bold (Rasmus Andersson) | 4.1 | SIL Open Font License 1.1 |
| Barlow Semi Condensed SemiBold, Bold Italic (Jeremy Tribby) | 1.408 | SIL Open Font License 1.1 |

The copies in `assets/fonts/` are subsets: Latin (Basic Latin, Latin-1, Œ œ Ÿ, typographic punctuation, €, arrows) with hinting and layout tables removed. Neither family has a Reserved Font Name.

## In the release zip, beside the launcher

| Program | Version | Licence | Source |
|---|---|---|---|
| DXVK, its 32-bit `d3d9.dll` only, unmodified, as `dxvk\d3d9.dll` | 2.5.1 | zlib | https://github.com/doitsujin/dxvk, release v2.5.1 |
| AMD FidelityFX SDK: `amd_fidelityfx_loader_vk.dll` and `amd_fidelityfx_upscaler_vk.dll` (FSR), unmodified, in `upscalers\` | 2.4.0 | AMD's own: binaries may be passed on with its notice, no reverse engineering | https://github.com/GPUOpen-LibrariesAndSDKs/FidelityFX-SDK, release v2.4.0 |

The build downloads DXVK's official release archive, checked by SHA-256 (`cmake/deps.cmake`). The fix's loader uses it on Windows only; under Proton the game uses Proton's own DXVK. AMD's files come from its release archive too, with AMD's full licence text beside them in the zip. The launcher never writes or removes any of these, so users can supply their own.

## NVIDIA DLSS

This software uses NVIDIA DLSS. © NVIDIA Corporation.

| Part | Version | Licence | Source |
|---|---|---|---|
| The DLSS SDK's static library, linked into `TransformedUpscaler.exe` | 310.9.16 | NVIDIA RTX SDKs License | https://github.com/NVIDIA/DLSS, tag v310.9.16 |
| `nvngx_dlss.dll` (**not redistributed**) | 310.9.16 | NVIDIA RTX SDKs License | The same. The launcher downloads it to the user's own machine when they ask for it, unmodified and checked by SHA-256. |

It isn't covered by the project's BSD licence, and runs on Nvidia graphics cards only.

## Libraries (linked statically)

| Library | Version | Licence |
|---|---|---|
| SDL3 (with its bundled HIDAPI) | 3.4.22 | zlib (HIDAPI: BSD-style option) |
| Dear ImGui | 1.93.1 | MIT |
| FreeType (Dear ImGui's font loader) | 2.15.0 | FreeType License (FTL) |
| zlib, as bundled in FreeType | 1.3.1 | zlib |
| libwebp (decoder only) | 1.6.0 | BSD-3-Clause, with its patent grant |
| tinyxml2 | 11.0.0 | zlib |
| Vulkan headers (in `TransformedUpscaler.exe`, built from the headers only) | 1.4.370 | Apache-2.0 or MIT; used under MIT |
| mingw-w64 runtime | as shipped with the toolchain | ZPL / MIT-style, as listed in its `COPYING` |

Each licence text, also those of DXVK, FSR and DLSS, is in `licenses/` and is built into `Launcher.exe`: Settings › Licences shows it, and `Launcher.exe --licenses` prints it.
