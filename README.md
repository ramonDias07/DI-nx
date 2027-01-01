# DI-nx — Dead Island for Nintendo Switch

Unofficial homebrew port of **Dead Island** for Nintendo Switch, made from the Xbox 360 edition (GOTY). ReXGlue recompiles the
game's PowerPC code to ARM64, and drawing uses **reNut**, a Direct3D-level renderer on deko3d, in the version from
[renut_nx_ultimate_base](https://github.com/ChanseyIsTheBest/renut_nx_ultimate_base).

> [!NOTE]
> **Current release: [v1.0.2](https://github.com/ramonDias07/DI-nx/releases/tag/v1.0.2)** (System Link over the internet, automatic update). PGO + LTO build, 30 FPS
> in handheld. Needs the release's installer and your own Xbox 360 disc (Dead Island GOTY).

[Install](#install) · [Status](#status) · [Credits](#credits-and-references) · [Legal notice](#legal-notice)

## Credits and references

**How I work:** honestly, I'm more of a Dr. Frankenstein. I take techniques and pieces from many ports, fit them together, and create whatever is still missing for each game to run. The biggest gains come from people who build things from scratch: **ChanseyIsTheBest** (the renut_nx base behind almost all the new 360 ports) and **StevensND** (NFSMW-NX, LM-NX, Gears-NX, and years of Switch mods and 60 fps patches). Without them, almost nothing here would run as well as it does, or get here so fast. Thank you! This port is built on ChanseyIsTheBest's renut_nx_ultimate_base, with the Horizon SDK layer from StevensND's NFSMW-NX.

### Original game

- **Dead Island** was developed by **Techland** and published by **Deep Silver** (2011).

The game, characters, art, music, voices and design belong to their owners and the teams who made them. If you like this
port, please support the official versions.

### Port and tools

- **ChanseyIsTheBest** for [renut_nx_ultimate_base](https://github.com/ChanseyIsTheBest/renut_nx_ultimate_base), the base
  of this port, and for [renut-nx](https://github.com/ChanseyIsTheBest/renut-nx).
- **masterspike52** for [reNut](https://github.com/masterspike52/reNut), the Direct3D-level renderer.
- **StevensND** for [nfsmw-nx](https://github.com/StevensND/nfsmw-nx), the source of the SDK's Horizon layer used by the
  base.
- **Tom Clay and the Xenia contributors** for the [ReXGlue SDK](https://github.com/rexglue/rexglue-sdk) (with kernel, XAM and
  GPU code inherited from [Xenia](https://xenia.jp)), and **hedge-dev** for
  [XenosRecomp](https://github.com/hedge-dev/XenosRecomp).
- **NebadasSwifty** for [masseffect-nx](https://github.com/nebadasSwifty/masseffect-nx) (`app/` structure).
- **madelrandel-blip** for [NFSMW Recompiled](https://github.com/madelrandel-blip/NFSMW-Recompiled), the recompilation
  project the ports above started from.
- **BanhMi93P** for the fixes from [sleeping-dogs-nx](https://github.com/BanhMi93P/sleeping-dogs-nx) and
  [dmc_devil-nx](https://github.com/BanhMi93P/dmc_devil-nx) that are in the base.
- **spacemeowx2** for [switch-lan-play](https://github.com/spacemeowx2/switch-lan-play), the relay protocol behind the internet SYSTEM LINK.
- **devkitPro** for the Switch toolchain (devkitA64, libnx, deko3d) and **fincs** for
  [uam](https://github.com/devkitPro/uam).
- Installer tools: [SPIRV-Cross](https://github.com/KhronosGroup/SPIRV-Cross),
  [DirectX Shader Compiler](https://github.com/microsoft/DirectXShaderCompiler), [zstd](https://github.com/facebook/zstd),
  [xxHash](https://github.com/Cyan4973/xxHash), [libmspack](https://github.com/kyz/libmspack),
  [LLVM-MinGW](https://github.com/mstorsjo/llvm-mingw).
- The port menu and several fixes come from my other ports: [LP3-nx](https://github.com/ramonDias07/LP3-nx), LP2-nx and
  [TD-nx](https://github.com/ramonDias07/TD-nx).

All source projects and their licenses are listed in [THIRD_PARTY_NOTICES.md](THIRD_PARTY_NOTICES.md).

## Install

Download the [v1.0.2 release](https://github.com/ramonDias07/DI-nx/releases/tag/v1.0.2). If you already have v1.0.0, you don't
need to redo everything: the steps are in the release text.

| File | What it is for |
| --- | --- |
| `di-nx-v1.0.2.zip` | `switch/di-nx/di-nx.nro`, `di.toml` (recommended settings, logs off), `di_padrao.toml` (what the menu's **RESTORE DEFAULTS** loads), `README.txt` |
| `di-nx.nro` | The same NRO on its own, for the automatic update. You do not need to download it. |
| `di-nx-installer-v1.0.1.zip` | Windows installer: builds `game_root/`, `deko3d_glsl.bin` and the already compiled shaders (`deko3d_shaders_f77247.bin` and `.idx`) from your own disc dump. |

1. Copy the `switch` folder from `di-nx-v1.0.2.zip` to the root of the SD card.
2. On a Windows PC, run the installer with your Xbox 360 disc dump of **Dead Island Game of the Year Edition** (Title ID
   `4B4D07DF`, `default.xex` 0.0.0.4, no title update). The steps are in the installer's `README.txt`.
3. Copy the `switch` folder it creates to the SD card, merging it with the one from step 1.
4. Start `di-nx.nro` with full RAM access (forwarder or title takeover).

Nothing from the game is included in the repository or the releases.

**Port menu:** press `+` and `−` together: resolution, FPS cap, motion blur, view distance, SHADOWS, OBJECT SHADOWS, shader
notice (SHADER HOLD), controls, clocks (CPU/GPU boost), FPS counter, RESTORE DEFAULTS and FACTORY SETTINGS.

### ⚡ Want more performance? Use the auto boost

Press `+` and `−` together to open the port menu. The boosts only turn on when the game is heavy, then turn off by themselves.

| Option | Default | Up to |
| --- | --- | --- |
| CPU BOOST | 1428 MHz | 1785 MHz |
| GPU BOOST | 614 MHz | 768 MHz |

Higher values use more battery and make the console warmer.

## Status

| Area | Status (v1.0.2) |
| --- | --- |
| Progress | Playable. Single player from the start to gameplay. |
| Performance | 30 FPS (default cap) in handheld. PGO + LTO build. Faster loading (native decompression and memory copy). |
| Resolution | Dynamic in handheld: 720 → 675 → 630 → 585 → 540 depending on load; 720p output with an upscaler (adjustable sharpness). The GPU boost only turns on at the lowest resolution. |
| Shaders | The installer already compiles the known shaders on the PC. New ones compile slowly in the background, and the game pauses for it with "COMPILING NEW SHADERS" only when more than 100 are waiting (can be turned off in the menu, SHADER HOLD). |
| Achievements | Writes `achievements/names.toml` (PortZone). |
| Online | SYSTEM LINK over the internet: press `+` and `−` together, open **Profile**, choose your gamertag and a server, then use SYSTEM LINK in the game. **Not yet tested between two real consoles:** reports are welcome. Xbox Live is not supported. |
| Automatic update | From v1.0.2 on, the port looks for a new release here when it starts, if the console is online, and installs it. `di_update_check = false` in `di.toml` turns it off. |
| Known issues | Light stripes on the car glass below 720p. Rarely, the game freezes before the title screen: close it and start it again. Some computer screens in the game can flash blue, and a breaker box on a wall can flicker between red and green as the camera moves. A shader the installer does not know yet pauses the game once. |

## Building from source

Not needed to play. To build: Windows with the renut_nx_ultimate_base toolchain (Python, CMake, Ninja, LLVM, devkitPro), with
the portable toolchain folder in the `DI_TOOLCHAIN` environment variable (see `tools/di_env.bat`), and your own disc dump
(`default.xex` SHA-256 `6BF8AE2860FCEBAD12D6AB2B3ADC7625DD2FAEDC5D7AD9E0648D1298657B05CD`, Title ID `4B4D07DF`, version
0.0.0.4). See [docs/building.md](docs/building.md) (the base's documentation) and
[docs/renut_base_README.md](docs/renut_base_README.md).

## What's in the code

| Folder | Contents |
| --- | --- |
| `app/` | App and game layer: codegen manifest, hooks, reNut adjustments for the game, port menu and settings. |
| `sdk/` | ReXGlue SDK with the base's Horizon (Switch) layer. |
| `shaders/` | The base's shader translator (XenosRecomp). |
| `tools/` | Codegen and passes over the generated code, build and diagnostic censuses. |
| `dist/switch/` | What goes to the SD card besides the NRO. |
| `docs/` | The base's documentation and the screenshots (`screenshots/`). |

## Screenshots on the Switch

Screenshots and videos of v1.0.0 on a physical Switch (FPS counter turned on in the menu).

![Resort beach](docs/screenshots/di-gameplay-1.jpg)
![Resort pier](docs/screenshots/di-gameplay-2.jpg)

- [Gameplay 1](docs/videos/di-gameplay-1.mp4)
- [Gameplay 2](docs/videos/di-gameplay-2.mp4)

## Contributing

Tests, suggestions and pull requests are welcome. [Issues](https://github.com/ramonDias07/DI-nx/issues)

If you find the project useful, leave a star on GitHub to follow the repository.

## Support

If you enjoy my work and want to support me:

[![ko-fi](https://ko-fi.com/img/githubbutton_sm.svg)](https://ko-fi.com/houndbrramon)

## Legal notice

This is an unofficial, non-commercial fan project. It is **not affiliated with, sponsored or endorsed by** Techland, Deep
Silver, Microsoft or Nintendo.

- *Dead Island* is a trademark of its respective owners.
- *Xbox 360* is a trademark of Microsoft Corporation and *Nintendo Switch* is a trademark of Nintendo. The names appear here
  only to indicate compatibility.
- This repository **does not distribute** the game, its executables, data files, audio, video, textures, shaders, recompiled
  code or keys. The game files and shaders are generated on your PC from your own disc. You need a legally acquired original
  disc and a dump you made yourself. Do not ask for or share files or NROs that contain game data.
- Rights holders with a concern can open an [issue](https://github.com/ramonDias07/DI-nx/issues), and the material will be
  reviewed or removed promptly.

## Licenses

This port's code is under GPL-3.0, the same as renut_nx_ultimate_base. Third-party components keep their licenses (see
[THIRD_PARTY_NOTICES.md](THIRD_PARTY_NOTICES.md)). GPL-3.0 applies only to the code in this repository and does not cover the
original game or data extracted from it. The dump, game executables, generated recompilation, derived shaders and caches,
saves and generated NROs stay on the PC of whoever builds it.
