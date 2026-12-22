# GEMINI.md

Guidance for working in a standalone Xbox static-recompilation title repository backed by `recompose/` (internally `xboxrecomp`).

---

## 1. Project Architecture

### Separation of Responsibilities

This project splits generic Xbox tooling/runtime (`recompose/`) from title-specific source, configuration, and local game artifacts (this repository):

```text
<title-repo>/                          # This repository (title-specific)
├── CMakeLists.txt                     # Derived from recompose/templates/new-game/CMakeLists.txt
├── src/
│   ├── main.c                         # Boot glue (entry point VA, XBE path, game dir)
│   ├── recomp_manual.c                # Hand-written overrides & wrappers (sub_XXXXXXXX / sub_X_gen)
│   └── recomp/gen/                    # [GITIGNORED] Generated C, dispatch, HLE thunks, runtime headers
├── config/
│   ├── seeds/<TITLEID>.json           # Observed/verified indirect-call & thread entry seeds
│   ├── sections/<TITLEID>.json        # Executable-marked data sections to skip (fnmatch globs)
│   ├── xbe_patches/<TITLEID>.json     # Optional XBE byte patches (applied to a copy, never the disc XBE)
│   └── extra_symbols/<TITLEID>.json   # Hand-supplied XDK symbols missed by XbSymbolDatabase
├── rom/                               # [GITIGNORED] User-supplied disc image (e.g. rom/game.iso)
├── game/                              # [GITIGNORED] Extracted disc files (default.xbe + assets)
├── build/                             # [GITIGNORED] CMake build trees & pipeline work dir (build/pipeline/)
└── recompose/                         # Upstream toolkit (submodule or sibling checkout; generic only)
    ├── scripts/                       # Pipeline driver (recompile.py) and utilities
    ├── tools/                         # Python toolchain (xiso, xbe_parser, disasm, func_id, recomp, ...)
    ├── src/                           # C/C++ runtime static libraries (builds libs only, no main())
    │   ├── platform/                  # Win32/NT types & POSIX shims
    │   ├── config/                    # Player/title settings (xbox_config; always built per title)
    │   ├── kernel/                    # Xbox kernel ordinals, memory layout, files, threads, bridge
    │   ├── hle/                       # Name-keyed XDK replacements (D3D8, DirectSound, XMV, XAPI)
    │   ├── d3d/                       # Renderer frontend + RHI (D3D11, Vulkan, macOS Metal)
    │   ├── audio/                     # DirectSound software mixer
    │   ├── apu/ & nv2a/               # MCPX APU & NV2A hardware models (xemu-derived)
    │   ├── usb/ & input/              # OHCI USB controllers & gamepad/keyboard bindings (SDL3/XInput)
    │   ├── video/, net/, host/        # FMV playback, System Link/UPnP, POSIX/Android SDL3 host shell
    │   └── launcher/, replay/         # Optional settings launcher & offline D3D8 capture replayer
    ├── cmake/                         # Deferred lifted-code flags, prebuilt engine, icons, MinGW/Android
    ├── templates/                     # templates/new-game/ starter & templates/runtime/ register headers
    └── third_party/                   # XbSymbolDatabase, SDL3, Vulkan-Headers, volk, VMA, libsamplerate, ...
```

`recompose/CMakeLists.txt` builds **static libraries only** and exposes the `xboxrecomp` umbrella `INTERFACE` target. This repository's `CMakeLists.txt` pulls `recompose/` in via `add_subdirectory(${XBOXRECOMP_DIR} ...)`, globs `src/recomp/gen/*.c` with `CONFIGURE_DEPENDS`, and links `xboxrecomp` with `src/main.c` and `src/recomp_manual.c` to produce the native executable.

### `recompose/` Conventions That Expect Files Inside `recompose/` — and How We Avoid Them

Several `recompose/` scripts assume an in-tree layout (`recompose/titles/<name>/`, `recompose/games/`, `recompose/config/`). Keep all title data in **this** repository by overriding their defaults:

| `recompose/` Convention / Default | What It Expects Inside `recompose/` | How We Keep It in This Repository Instead |
|---|---|---|
| `scripts/new_title.py` & `scripts/regen_title_main.py` | Hardcodes `recompose/titles/<name>/` and `recompose/games/<folder>/`. | **Do not run them.** Copy `recompose/templates/new-game/` into this repo once and maintain `CMakeLists.txt`, `src/main.c`, and `src/recomp_manual.c` here. |
| `config/seeds/<TITLEID>.json`, `config/sections/<TITLEID>.json`, `config/xbe_patches/<TITLEID>.json` | Falls back to `recompose/config/<kind>/<TITLEID>.json`. | Pass `--project .` to `scripts/recompile.py`: its `config_file()` helper checks `<project>/config/<kind>/<TITLEID>.json` **first**, before falling back to `recompose/config/`. |
| `tools.seed_from_log` (`--seeds`) | Defaults to writing `recompose/config/seeds/<TITLEID>.json`. | Always pass `--seeds config/seeds/<TITLEID>.json`. |
| `tools.xdk_symbols` (`--extra`) | Checks only `--extra` and then `recompose/config/extra_symbols/<TITLEID>.json` (does **not** check `<project>/config/`). | Always pass `--extra config/extra_symbols/<TITLEID>.json` when extra symbols exist. |
| `tools.xdk_port_symbols` | **Hardcodes** output to `recompose/config/extra_symbols/<TITLEID>.json` (no `--out` flag exists in source). | Always run with `--dry-run`, transcribe the matches into this repo's `config/extra_symbols/<TITLEID>.json` (see schema mismatch note in Section 2). |
| Stage outputs (`tools/disasm/output/`, `tools/func_id/output/`, `tools/recomp/output/`) and `src/game/recomp/gen/` | Shared in-tree directories inside `recompose/`; mixing two `default.xbe` titles silently corrupts outputs. | Always pass `--work-dir build/pipeline --project .` to `scripts/recompile.py` (writes stage outputs to `build/pipeline/{disasm,func_id,recomp}` and lifted C to `src/recomp/gen/`). |
| `tools.recomp.icall_feedback` | Defaults to `recompose/tools/recomp/output/icall_targets.json` and `icall_sites.json`. | Pass `--db build/pipeline/recomp/icall_targets.json --sites-db build/pipeline/recomp/icall_sites.json` (which matches what `recompile.py --work-dir build/pipeline` passes to `tools.recomp`). |
| `game/default_analysis.json` & `game/default_xdk_symbols.json` | Written beside `game/default.xbe` by default. | Keep `game/` gitignored (or pass `--json build/pipeline/default_analysis.json` and `--out build/pipeline/default_xdk_symbols.json` + `--hle-symbols`). |

---

## 2. Exact Pipeline & Commands

All Python module commands below assume you run from the **root of this repository** with `recompose` on `PYTHONPATH` (e.g. `PYTHONPATH=recompose python3 -m ...` on POSIX, or `$env:PYTHONPATH="recompose"; py -3 -m ...` in PowerShell on Windows). On Windows, use `py -3` (or `python` for Microsoft Store installs) in place of `python3`.

### 2.1 Extract `rom/game.iso` into `game/` (`tools.xiso`)

Verified against `recompose/tools/xiso/__main__.py`:

```bash
# List contents of the disc image
PYTHONPATH=recompose python3 -m tools.xiso ls rom/game.iso

# Extract a single file (e.g. default.xbe)
PYTHONPATH=recompose python3 -m tools.xiso get rom/game.iso default.xbe -o game/

# Extract the entire disc image into game/
PYTHONPATH=recompose python3 -m tools.xiso unpack rom/game.iso -o game
```

### 2.2 Read Title ID, XDK Library Versions, and Entry Point (`tools.xbe_parser`)

Verified against `recompose/tools/xbe_parser/xbe_parser.py`:

```bash
# Print full human-readable report (Title ID, Entry Point, Sections, Libraries/XDK versions, Kernel Imports)
PYTHONPATH=recompose python3 -m tools.xbe_parser game/default.xbe

# Also write analysis JSON (default path expected by disasm & kernel_audit)
PYTHONPATH=recompose python3 -m tools.xbe_parser game/default.xbe \
    --json game/default_analysis.json
```

Supported flags: `--json FILE`, `--extract-sections DIR`, `--quiet`.
Key values from the report (and JSON):
- `Title ID: 0xXXXXXXXX` (`title_id`) — use the 8 uppercase hex digits (without `0x`) as `<TITLEID>` for `config/*/<TITLEID>.json`.
- `Entry Point: 0xXXXXXXXX` (`entry_point`) — XOR-decoded retail/debug entry VA for `YOUR_GAME_ENTRY_POINT` in `src/main.c`.
- `Libraries` (`libraries` / `xdk_version`) — statically linked XDK library build numbers (e.g. `D3D8`, `D3D8LTCG`, `DSOUND`, `XAPILIB`, `XMV`).

### 2.3 Name Statically Linked XDK Functions (`tools.xdk_symbols` & `tools.xdk_port_symbols`)

#### Initialize and build `XbSymbolDatabase` (once)

Verified against `recompose/.gitmodules`, `recompose/README.md`, and `recompose/tools/xdk_symbols/__main__.py`:

```bash
# Initialize submodule recursively (XbSymbolDatabase has its own nested submodules)
git -C recompose submodule update --init --recursive third_party/XbSymbolDatabase

# Build XbSymbolDatabaseCLI
cmake -S recompose/third_party/XbSymbolDatabase \
      -B recompose/third_party/XbSymbolDatabase/build
cmake --build recompose/third_party/XbSymbolDatabase/build --config Release
```

`tools.xdk_symbols` finds `XbSymbolDatabaseCLI` (or `.exe`) in order: `--cli PATH`, then `$XBSDB_CLI`, then recursively under `recompose/third_party/XbSymbolDatabase/build/` (preferring `Release`).

#### Scan the XBE with `tools.xdk_symbols`

Verified against `recompose/tools/xdk_symbols/__main__.py`:

```bash
PYTHONPATH=recompose python3 -m tools.xdk_symbols game/default.xbe \
    --extra config/extra_symbols/<TITLEID>.json
```

Supported flags:
- `--cli PATH` — explicit path to `XbSymbolDatabaseCLI`.
- `--out FILE` — output path (default: `game/default_xdk_symbols.json`, beside the XBE, where `scripts/recompile.py` auto-discovers it).
- `--extra FILE` — JSON of hand-supplied symbols to merge (defaults only to `recompose/config/extra_symbols/<TITLEID>.json`; omit `--extra` if you have no extra symbols yet).

Expected schema for `config/extra_symbols/<TITLEID>.json` (verified against `tools/xdk_symbols/__main__.py` and `recompose/config/extra_symbols/41430014.json`):

```json
{
  "symbols": [
    {
      "library": "XMV",
      "kind": "function",
      "address": 890157,
      "name": "XMVPlaybackCreate",
      "call": "stdcall",
      "stack_bytes": 12
    }
  ]
}
```
*(Note: `address` is a decimal integer VA in existing `config/extra_symbols/*.json` files and in `tools.xdk_symbols`'s parser.)*

#### Port missing XDK symbols from a same-XDK donor title (`tools.xdk_port_symbols`)

When `XbSymbolDatabase` misses a library (commonly `XMV`, `XNET`, etc.) that is identified in another title built against the **same XDK version**:

```bash
PYTHONPATH=recompose python3 -m tools.xdk_port_symbols \
    --from /path/to/donor/default.xbe \
    --to   game/default.xbe \
    --library XMV \
    --dry-run
```

Supported flags: `--from XBE` (required; must already have `<stem>_xdk_symbols.json` beside it), `--to XBE` (required), `--library LIB` (repeatable; default all), `--bytes N` (signature length, default `48`), `--dry-run`.

> **Known code bugs/contradictions in `tools/xdk_port_symbols/__main__.py`:**
> 1. **No `--out` flag:** Without `--dry-run`, it hardcodes writing directly to `recompose/config/extra_symbols/<TITLEID>.json` (violating our guardrail against modifying `recompose/`). Always pass `--dry-run`.
> 2. **Incompatible JSON schema:** `tools/xdk_port_symbols/__main__.py` (lines 188–193) writes a bare JSON array `[{...}, ...]`, whereas `tools/xdk_symbols/__main__.py` (lines 158–159) calls `data.get("symbols", [])` expecting `{"symbols": [...]}` and crashes with `AttributeError` on a bare list. Manually wrap ported entries in `{"symbols": [...]}` inside this repository's `config/extra_symbols/<TITLEID>.json`, then re-run `tools.xdk_symbols --extra ...`.

### 2.4 Run the Pipeline: `parse → disasm → identify → lift` (`scripts/recompile.py`)

Verified against `recompose/scripts/recompile.py` and `recompose/tools/recomp/__main__.py`:

```bash
# Full 4-stage run (default scope: --game-only, compile-cost split 14000)
python3 recompose/scripts/recompile.py game/default.xbe \
    --work-dir build/pipeline \
    --project .

# Lift everything (including CRT, XDK, middleware) instead of --game-only
python3 recompose/scripts/recompile.py game/default.xbe \
    --work-dir build/pipeline \
    --project . \
    --all

# Re-run from a later stage (parse | disasm | identify | lift)
python3 recompose/scripts/recompile.py game/default.xbe \
    --work-dir build/pipeline \
    --project . \
    --from lift

# Re-run only one stage
python3 recompose/scripts/recompile.py game/default.xbe \
    --work-dir build/pipeline \
    --project . \
    --only lift
```

Key `scripts/recompile.py` flags:
- `--work-dir DIR` — per-title staging directory (`DIR/disasm/`, `DIR/func_id/`, `DIR/recomp/`, `DIR/xbe_patched/`). Always set this.
- `--project DIR` — sets `--gen-dir DIR/src/recomp/gen`, auto-passes `--exclude-manual DIR/src/recomp_manual.c` (if present), and resolves `DIR/config/{seeds,sections,xbe_patches}/<TITLEID>.json` first.
- `--all` — lift all functions (default is `--game-only`, which in `tools/recomp/__main__.py` includes every `game_*` category plus `unknown`, `crt`, and `data_init`).
- `--from STAGE` / `--only STAGE` — choose from `parse`, `disasm`, `identify`, `lift`. Note: `recompile.py` checks `disasm/image.json`'s `xbe_sha1`; if the XBE or patch file changed, `--from` restarts at `parse` and `--only` exits with an error.
- `--seeds FILE` (repeatable) / `--no-seeds` — overrides auto-detected `config/seeds/<TITLEID>.json`.
- `--xbe-patches FILE` / `--no-xbe-patches` — overrides auto-detected `config/xbe_patches/<TITLEID>.json`.
- `--hle-symbols FILE` — overrides default `game/default_xdk_symbols.json`.
- `--split-cost UNITS` (default `14000`), `--split N`, `--split-lines LINES` — mutually exclusive chunk-splitting strategies.
- `--jobs N` (`-j N`) — parallel worker processes for lifting (default: CPU count; output is deterministic).
- `--json FILE` — override stage-1 analysis JSON path (default: `<xbe stem>_analysis.json` beside the XBE, or beside the patched XBE).
- `--manual FILE`, `--gen-dir DIR`, `--game-name NAME`, `--trace-all-entries`, `--text-only` (discouraged: truncates statically linked library functions), `--dry-run`, `-v`.

Fast HLE thunk refresh without re-lifting (direct `tools.recomp` flag; **not** forwarded by `scripts/recompile.py`):
```bash
PYTHONPATH=recompose python3 -m tools.recomp game/default.xbe \
    --disasm-dir build/pipeline/disasm \
    --func-id-dir build/pipeline/func_id \
    --gen-dir src/recomp/gen \
    --exclude-manual src/recomp_manual.c \
    --hle-symbols game/default_xdk_symbols.json \
    --split-cost 14000 \
    --only-hle-thunks
```

Feeding runtime-discovered indirect calls / thread starts back into seeds:
```bash
PYTHONPATH=recompose python3 -m tools.seed_from_log run.log game/default.xbe \
    --functions build/pipeline/disasm/functions.json \
    --seeds config/seeds/<TITLEID>.json
```

> **Doc-vs-code discrepancies verified in `recompose/`:**
> - **`tools.abi_analysis`:** `docs/GETTING_STARTED.md` warns not to skip `tools.abi_analysis` ("Step 4.5"), claiming function signatures will be wrong. In actual code, `scripts/recompile.py` **never runs** `tools.abi_analysis`, all lifted functions have signature `void sub_XXXXXXXX(void)`, and `tools/recomp/translator.py` (line 1570) uses `abi_db` only for generated comments (plus `--header` mode).
> - **`recomp_types.h` overwriting:** `docs/GETTING_STARTED.md` states the lifter never overwrites an existing `recomp_types.h`. In actual code, `tools/recomp/runtime_headers.py` (`refresh_runtime_headers`) **does** overwrite `recomp_types.h`, `recomp_types_simd.h`, `recomp_cpu.h`, and `recomp_cxx.h` inside `src/recomp/gen/` whenever they differ from `recompose/templates/runtime/`. Never hand-edit files in `src/recomp/gen/`.
> - **`--text-only` and `--split 1000`:** `docs/GETTING_STARTED.md` and `tools/README.md` still show `--text-only` and `--split 1000`; `scripts/recompile.py` deliberately omits `--text-only` (preventing truncated library functions) and defaults to `--split-cost 14000`.

### 2.5 Audit Kernel Coverage (`tools.kernel_audit.coverage`)

Verified against `recompose/tools/kernel_audit/coverage.py`:

```bash
PYTHONPATH=recompose python3 -m tools.kernel_audit.coverage game/default_analysis.json
# Add --list to also print every already-routed ordinal:
PYTHONPATH=recompose python3 -m tools.kernel_audit.coverage game/default_analysis.json --list
```

Outputs a breakdown of the XBE's imported kernel ordinals against `recompose/src/kernel/kernel_bridge.c` and `src/kernel/*.c`:
- **handled (bridge or thunk)** — routed in `kernel_bridge.c` or resolved as a kernel data export (`kernel_data_va_for_ordinal`).
- **unhandled with no argument-size entry** — **highest-risk items**: the generic stub defaults to popping 0 bytes, leaking `4 * argc` bytes off guest `esp` per call.
- **Category A** (`xbox_*` exists, needs `bridge_` wrapper — verify host vs. guest memory ownership before wrapping), **Category B** (unrouted data exports), **Category C** (no implementation).

### 2.6 Configure and Build the Native Executable

#### Common Prerequisites & Submodules

- **Python 3.10+** with `capstone` (`pip install capstone`).
- **CMake 3.20+**.
- **Required `recompose/` submodules** (see `recompose/.gitmodules`):
  ```bash
  # Core runtime (all platforms)
  git -C recompose submodule update --init --depth 1 \
      third_party/SDL third_party/libsamplerate third_party/miniupnp

  # Additional submodules required for Vulkan (Linux, macOS, optional Windows) and macOS Metal
  git -C recompose submodule update --init --depth 1 \
      third_party/Vulkan-Headers third_party/volk third_party/VulkanMemoryAllocator
  ```
  *(If `third_party/SDL` is not initialized, CMake falls back to `find_package(SDL3 CONFIG REQUIRED)`. `third_party/miniupnp` is optional—omitting it disables UPnP port forwarding for System Link.)*

#### Common CMake Cache Options

Verified against `recompose/CMakeLists.txt`, `cmake/lifted_code.cmake`, `cmake/prebuilt_engine.cmake`, `src/d3d/CMakeLists.txt`, and `templates/new-game/CMakeLists.txt`:

| Option | Default | Effect |
|---|---|---|
| `-DXBOXRECOMP_DIR=<path>` | `../xboxrecomp` in template | Path to the `recompose/` directory (set to `${CMAKE_CURRENT_SOURCE_DIR}/recompose` if embedded). |
| `-DCMAKE_BUILD_TYPE=<type>` | `Release` (single-config generators) | `Release`, `Debug`, or `RelWithDebInfo`. Multi-config generators (Visual Studio) use `--config <type>` at build time. |
| `-DRECOMP_ABI_CHECK=ON` | `OFF` | Verifies callee-saved registers (`ebx`, `esi`, `edi`) and `esp` across every direct/indirect call during bring-up. |
| `-DXBOXRECOMP_VULKAN=ON/OFF` | Auto (`ON` if Vulkan submodules + DXC headers found) | Build the Vulkan RHI backend (`rhi_vulkan.c`, `volk`, VMA, DXC). |
| `-DXBOXRECOMP_DXC_INCLUDE=<dir>` | Auto-searched | Explicit directory containing `dxcapi.h` (searched first on all platforms). |
| `-DXBOXRECOMP_METAL=ON/OFF` | Auto on macOS (`ON` if `XBOXRECOMP_VULKAN=ON` and SPIRV-Cross static libs found in SDK) | Build the native Metal RHI backend (`rhi_metal.m`). |
| `-DXBOXRECOMP_LIFTED_OPT=<level>` | Empty (uses build type) | Non-MSVC optimization override for `src/recomp/gen/*.c` outside Debug (`0`, `1`, `2`, `3`, `s`; `1` speeds up iteration). |
| `-DXBOXRECOMP_GENERATED_WARNINGS=ON` | `OFF` | Re-enable compiler warnings on `src/recomp/gen/*.c` (implicit declarations remain fatal errors either way). |
| `-DXBOXRECOMP_PREBUILT=<dir>` | Empty | Import a prebuilt engine (`cmake --build <dir> --target xboxrecomp_engine`) instead of recompiling runtime libs. Must match compiler, build type, `RECOMP_ABI_CHECK`, and toolkit tree. |
| `-DXBOXRECOMP_MACOS_APP=ON` | `OFF` | macOS only: bundle executable + runtime dylibs into `<Name>.app` (set `-DXBOXRECOMP_APP_NAME="..."`; incompatible with `XBOXRECOMP_PREBUILT`). |

#### Renderer Backend Selection (Build-Time vs. Runtime)

Verified against `recompose/src/d3d/CMakeLists.txt` and `recompose/src/d3d/rhi.c`:

- **Runtime selector:** `RECOMP_D3D8_BACKEND` environment variable (or `renderer = <name>` in the title's settings file). Values: `auto`, `d3d11`, `vulkan`, `metal`, `moltenvk`.
- **Windows:** D3D11 is always built and is the default. Vulkan is built if the Vulkan submodules and DXC headers exist in `recompose/third_party/dxc/inc` (or via `-DXBOXRECOMP_DXC_INCLUDE=...`); note that `src/d3d/CMakeLists.txt` line 71 explicitly does **not** search `$VULKAN_SDK` on Windows. Select Vulkan at runtime with `RECOMP_D3D8_BACKEND=vulkan`.
- **Linux:** Vulkan is the only backend (requires Mesa/system Vulkan loader at runtime + DXC headers/library).
- **macOS (doc-vs-code contradiction):** `README.md` and `docs/GETTING_STARTED.md` state macOS uses Vulkan on MoltenVK. However, in the actual source (`src/d3d/CMakeLists.txt` lines 154–187 and `src/d3d/rhi.c` lines 22–47, 81–100), when the Vulkan SDK contains SPIRV-Cross static libraries (`libspirv-cross-*.a`), `XBOXRECOMP_METAL` defaults to `ON` and `rhi.c` compiles with `RHI_METAL_ONLY`, making **native Metal the default renderer on macOS**. In that build, `RECOMP_D3D8_BACKEND=vulkan` still selects Metal; you must pass `RECOMP_D3D8_BACKEND=moltenvk` to use Vulkan/MoltenVK (or configure with `-DXBOXRECOMP_METAL=OFF`).

#### Platform Build Commands

**Windows (MSVC, x64)** — Requires Visual Studio 2022 or 2019 Build Tools (C/C++ desktop workload):
```powershell
cmake -S . -B build -A x64 -DXBOXRECOMP_DIR=recompose
cmake --build build --config Release --parallel
# Executable: build\Release\<project_name>.exe
```
*(To also enable Vulkan on Windows, place Microsoft's DXC Windows drop in `recompose/third_party/dxc/` with `inc/dxcapi.h` and `bin/x64/dxcompiler.dll`, or pass `-DXBOXRECOMP_DXC_INCLUDE=<dir>`.)*

**macOS (Apple Silicon, Clang + Ninja)** — Requires Xcode Command Line Tools, Ninja (`brew install ninja`), and the LunarG Vulkan SDK (installed system-wide under `/usr/local`, or set `VULKAN_SDK`, or fetch headless via `bash recompose/tools/macos/fetch_vulkan_sdk.sh <dir>`):
```bash
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release -DXBOXRECOMP_DIR=recompose
cmake --build build --parallel
# Executable: build/<project_name>
```

**Linux (x86_64, Clang + Ninja)** — Clang builds lifted C ~3× faster than GCC (`recompose/cmake/lifted_code.cmake` warns if GCC is selected). Install system X11/Wayland/PulseAudio/ALSA headers and clang, plus DXC (x86_64 Linux only; non-x86_64 requires building DXC from source):
```bash
bash recompose/tools/linux/install_deps.sh
bash recompose/tools/linux/fetch_dxc.sh

CC=clang CXX=clang++ cmake -S . -B build -G Ninja \
    -DCMAKE_BUILD_TYPE=Release \
    -DXBOXRECOMP_DIR=recompose
cmake --build build --parallel
# Executable: build/<project_name>
```

#### Running Safely
- **Never** launch the game executable from a CMake target, post-build step, or CTest (it opens a window, plays audio, and writes saves).
- For automated/scripted diagnostic runs, always isolate saves and suppress UI/audio:
  ```bash
  RECOMP_SAVE_DIR=/tmp/recomp_save RECOMP_MUTE=1 RECOMP_WINDOW_BACKGROUND=1 ./build/<project_name>
  ```

---

## 3. Strict Guardrails

1. **Keep `recompose/` completely title-agnostic.**
   - Never hardcode title-specific addresses, seeds, extra symbols, section globs, XBE patches, or C hooks inside `recompose/`.
   - If a crash or lift bug reveals a genuinely generic defect in `recompose/` (e.g. an x86 lifter bug, missing generic kernel ordinal, or RHI bug), treat it as a separate change and **ask before modifying `recompose/`**.

2. **Keep all title-specific steering files and C hooks in this repository.**
   - Store seeds in `config/seeds/<TITLEID>.json`, data-section globs in `config/sections/<TITLEID>.json`, XBE patches in `config/xbe_patches/<TITLEID>.json`, extra XDK symbols in `config/extra_symbols/<TITLEID>.json`, and hand-written C hooks/overrides in `src/recomp_manual.c` (or adjacent title C files listed in this repo's `CMakeLists.txt`).

3. **Never commit, distribute, or read copyrighted game data or derived outputs into context.**
   - Keep `rom/`, `game/`, `*_analysis.json`, `*_xdk_symbols.json`, `src/recomp/gen/`, `build/`, and `*.log` out of git (verified in `.gitignore`).
   - Do **not** read disc images, extracted assets, full analysis/disassembly JSONs, or generated `src/recomp/gen/*.c` files wholesale into context. Inspect them only through `recompose/`'s tools (`tools.xiso`, `tools.xbe_parser`, `tools.kernel_audit.coverage`, `tools.seed_from_log`, `tools.recomp -f <ADDR>`, targeted grep/line reads), and quote only the minimal addresses or lines needed.

4. **Keep C edits minimal and prefer recompose's steering mechanisms.**
   - When resolving runtime crashes, unresolved indirect calls/jumps, or missing kernel/XDK behavior, prefer data-driven mechanisms first in this order:
     1. Per-title config files (`config/seeds/<TITLEID>.json` via `tools.seed_from_log`, `config/sections/<TITLEID>.json`, `config/extra_symbols/<TITLEID>.json`, `config/xbe_patches/<TITLEID>.json`).
     2. Indirect-call feedback (`tools.recomp.icall_feedback`) and XDK HLE symbol binding (`tools.xdk_symbols`).
     3. Minimal, targeted overrides or `sub_XXXXXXXX_gen` wrappers in `src/recomp_manual.c` only when config/seeding cannot resolve the issue.
   - Never hand-edit generated files in `src/recomp/gen/` (they are gitignored and overwritten on regeneration, including the runtime headers).
