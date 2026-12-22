# shrek-recomp

A static recompilation of the Xbox game *Shrek* (USA, title ID `544D0001`) to native code,
built on [recompose](https://github.com/Joshspeakman/recompose). This repository holds what is
specific to this game: its steering files, its manual hook and optimization sources
(`src/main.c`, `src/recomp_manual.c`, `src/shrek_opt.h`), its notes (`docs/`), and
[patches/recompose-shrek.patch](patches/recompose-shrek.patch), the changes made to recompose
for this game. recompose itself is not in the repository: the build fetches it into
`recompose/` the first time, at a fixed version, with the libraries it uses, and applies the
patch. The repository contains no game code or data: you build the game from your own disc.

## Installation

Windows 10 or 11 (64-bit) is what this is built and tested on. Linux and macOS have build
support through `build-desktop.sh`, but are untested.

### 1. Install the tools

- **Visual Studio 2022 or newer**, or its free **Build Tools**, with the workload
  "Desktop development with C++". It includes CMake, which the build finds by itself.
- **Python 3.10 or newer** from [python.org](https://www.python.org/), then the
  disassembler the recompiler uses:

  ```
  py -3 -m pip install capstone
  ```

- **Git** ([Git for Windows](https://git-scm.com/download/win) on Windows), to get this
  repository and, during the first build, recompose.

### 2. Choose the folder

Keep the path of this project's folder short (under 85 characters, such as `C:\shrek-recomp`):
a deeper folder takes the build's own files past Windows' 260-character path limit (MSBuild
error `FTK1011`).

### 3. Add your disc image

Put your own disc image in `rom/`, as `rom/game.iso` or under any name ending in `.iso` as
long as it is the only one (see [rom/README.md](rom/README.md)). Both plain XISO images and
full disc images are supported. The build checks that its `default.xbe` matches the North
American / USA release (SHA-1 `a185cae73715eecc9dae737ced77cc21a294cbbf`) before using it.

### 4. Build

Double-click `build-desktop.cmd` (Windows), or run `sh build-desktop.sh` (Linux/macOS). Both
run `scripts/build.py`, which fetches and patches recompose, extracts the disc, builds
XbSymbolDatabase, recompiles the game to C, and compiles it. It takes a few minutes. When it
asks whether to download DXC, see step 6. It uses half of your processor's cores and stays off
the first one, so the PC stays usable meanwhile; `py -3 scripts/build.py --jobs 8` runs 8
compilers at once instead.

The first build downloads recompose (at commit `a59f743`) from its GitHub repository into
`recompose/`, with the libraries it builds with (SDL, Vulkan-Headers, volk,
VulkanMemoryAllocator, XbSymbolDatabase, libsamplerate, and miniupnp), and applies
`patches/recompose-shrek.patch` to it. That needs an internet connection once; later builds
use the copy that is there. When a newer version of this repository changes the patch, run
`py -3 scripts/get_recompose.py --update` to apply the new one. To fetch recompose without
building, run `py -3 scripts/get_recompose.py`.

The program is `build\cmake\Release\shrek_recomp.exe` (`build/cmake/shrek_recomp` on
Linux/macOS). It finds the game in `game/` beside the project.

### 5. Play

Run `build\cmake\Release\shrek_recomp.exe` directly (`./build/cmake/shrek_recomp` on
Linux/macOS).

**The first start** shows a welcome over the game with two presets, **Original Game** (1x /
480p, 4:3, no texture filtering, console post-processing, 40 FPS, and 40 Hz game logic) and
**Modern PC** (3x / 1440p, 16:9 widescreen, 16x texture filtering, sharp post-processing,
144 FPS, and 30 Hz game logic). Press **Esc** or **F1** at any time for the options menu,
where every setting—including the **Run game logic at 30 Hz** toggle—can be changed later.

If the program cannot find the game's files (when moved away from this folder, for example),
put the extracted game files in a `game` folder beside the executable (so that
`game\default.xbe` exists), or set the `RECOMP_GAME_DIR` environment variable to their folder.

### 6. The Vulkan renderer (optional): Microsoft's DXC

The game draws with **Direct3D 11** out of the box. The **Vulkan** renderer also needs
Microsoft's DXC shader compiler, which is not in this repository (it is Microsoft's, under
its own licences, and 74 MB unpacked).

**Automatically.** When DXC is missing, `build-desktop.cmd` asks:

```
Download DXC? [Y/n]
```

Answer **Y** and it downloads the official release from Microsoft's GitHub page (32.5 MB),
refuses it unless its SHA-256 checksum matches, unpacks it into `recompose/third_party/dxc`
and builds the Vulkan renderer too. To do the same on its own, then build again:

```
py -3 scripts\get_dxc.py
```

`scripts/build.py --vulkan` fetches it without asking; `--no-vulkan` never asks.

**By hand (Windows).**
1. Download `dxc_2026_11_26.zip` from DXC's release page,
   [v1.10.2611](https://github.com/microsoft/DirectXShaderCompiler/releases/tag/v1.10.2611).
2. Either let the script check and unpack it:

   ```
   py -3 scripts\get_dxc.py --zip "C:\path\to\dxc_2026_11_26.zip"
   ```

   or unzip it yourself into `recompose\third_party\dxc`, so that these two files exist:

   ```
   recompose\third_party\dxc\inc\dxcapi.h
   recompose\third_party\dxc\bin\x64\dxcompiler.dll
   ```

3. Build again (`build-desktop.cmd`). It sees DXC and builds the Vulkan renderer, and copies
   `dxcompiler.dll` beside the program.

The release this was tested with is v1.10.2611: `dxc_2026_11_26.zip`, 32,522,444 bytes,
SHA-256 `c3a3a2ae487b80907671eb2b141749a875fe316f50de228d1bf20eb96374f113`. The script accepts
only that file; a newer release unzipped by hand should also work, but is untested.

**By hand (Linux).** `python3 scripts/get_dxc.py` runs
`recompose/tools/linux/fetch_dxc.sh`, which unpacks Microsoft's Linux release
(`linux_dxc_*.tar.gz` from the same release page) into `recompose/third_party/dxc`
(`include/dxc/`, `lib/`). A Vulkan SDK with `VULKAN_SDK` set also works.

Then choose **Vulkan** as the renderer in the game's options menu (or set `renderer = vulkan`
in its settings file, `%APPDATA%/xboxrecomp/titles/544D0001.conf` on Windows, or run with
`RECOMP_D3D8_BACKEND=vulkan`). A build without the Vulkan renderer says so and uses
Direct3D 11.

## Notes and Documentation

- [docs/recompose-self-relaunch-bug.md](docs/recompose-self-relaunch-bug.md) — documents an
  upstream `recompose` self-relaunch bug triggered when exiting Demo mode (currently worked
  around in `src/recomp_manual.c`).
- [docs/ultramix-fixes-port.md](docs/ultramix-fixes-port.md) — lists generic runtime fixes
  ported from the `ddr-ultramix-recomp` projects (already included in
  `patches/recompose-shrek.patch`).
- [CLAUDE.md](CLAUDE.md) and [GEMINI.md](GEMINI.md) — technical architecture, pipeline
  commands, and contributor guidelines.

## Credits

- **Gemini** (Google) and **Claude** (Anthropic) were both used to assist with development,
  reverse engineering, debugging, optimization, and documentation on this project.
- **[recompose](https://github.com/Joshspeakman/recompose)** (and upstream
  `DirectXbox-Recomp` / `xboxrecomp` and their contributors) provides the static recompilation
  pipeline and Xbox runtime.
- Selected generic runtime fixes and build conveniences were ported from the
  `ddr-ultramix-recomp` projects; see [docs/ultramix-fixes-port.md](docs/ultramix-fixes-port.md).

## Legal

This project contains no part of the game. You need your own copy of the disc to build it.
Never commit or share game images or anything extracted from them: `rom/`, `game/`, `build/`,
and `src/recomp/gen/` are ignored by git for that reason.

## Licenses

- **This repository** is under the GNU General Public License, version 3 (GPL-3.0):
  see [LICENSE](LICENSE). That includes its patch to recompose,
  `patches/recompose-shrek.patch`.
- **recompose** is also under GPL-3.0. Once fetched, see `recompose/LICENSE` and, for
  the code and libraries it includes, `recompose/NOTICE`.
- The third-party libraries the build fetches into `recompose/third_party/` keep their own
  licences, in their folders: SDL (zlib), Vulkan-Headers (Apache-2.0 / MIT), volk (MIT),
  VulkanMemoryAllocator (MIT), XbSymbolDatabase (MIT), libsamplerate (BSD-2-Clause), miniupnp
  (BSD-3-Clause), Dear ImGui (MIT) and stb (MIT / public domain).
- **DXC** is not included. When fetched it is Microsoft's, under the licences that come with
  it (`LICENSE-MS.txt`, `LICENSE-LLVM.txt`, `LICENCE-MIT.txt` in `recompose/third_party/dxc`).
