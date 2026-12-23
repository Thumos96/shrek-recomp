# CLAUDE.md

Shrek (USA, title ID `544D0001`) statically recompiled from its Xbox XBE to a native
executable with **recompose**. This repository holds only the title-specific parts. The
lifter and the runtime are recompose's.

Every command and flag below was checked against recompose's source. Where its docs and
code disagree, the code wins and the difference is noted under "Known gaps and contradictions".

## 1. Project architecture

### Two trees, and which one is ours

| Tree | Owner | What it is |
|---|---|---|
| `recompose/` (or `RECOMPOSE_DIR`) | upstream + our patch | The toolkit, fetched at a fixed commit and patched (below). Builds static libraries only, never an `.exe`. |
| everything else in this repo | us | The Shrek project, made from `recompose/templates/new-game`. Builds `shrek_recomp`. |

### How `recompose/` is kept: base commit plus `patches/recompose-shrek.patch`

Same scheme as the DDR Ultramix projects. `recompose/` is **not** part of this repository
(`.gitignore` has `/recompose/`). It is made by `scripts/get_recompose.py`, which
`scripts/build.py` runs when neither `--recompose` nor `RECOMPOSE_DIR` is given:

1. fetches `https://github.com/Joshspeakman/recompose` at `BASE` =
   `a59f74329133c95f7e465415f6054743eb4fe746` ("RECOMP_PRESENT_DUMP: say that a dump skews
   timing", 2026-11-28; the same base as Ultramix 1 and 2), depth 1, with
   `core.autocrlf=false`;
2. fetches the submodules the build uses (SDL, Vulkan-Headers, volk, VulkanMemoryAllocator,
   XbSymbolDatabase, libsamplerate, miniupnp) at recompose's pinned versions;
3. `git apply`s `patches/recompose-shrek.patch` and writes `recompose/.shrek-patch` (the
   patch's SHA-256). `get_recompose.py --update` resets to `BASE` and re-applies after the
   patch changed (edits inside `recompose/` are lost; ignored files such as DXC stay).

The patch (59 files, about 700 KB) holds everything Shrek's recompose has that upstream
`a59f743` lacks: Shrek's own runtime changes (December 2-14), the generic fixes ported from
the Ultramix projects on 2026-12-20 (`docs/ultramix-fixes-port.md`) and their live resolution
switching, ported on 2026-12-23 (same document). It was checked: a fresh
GitHub checkout of `BASE` plus the patch gives the same git tree as the hand-kept copy, and
`make_recompose_patch.py` regenerates the patch byte for byte.

**Changing recompose:** edit inside a `recompose/` made by `get_recompose.py`, then run
`scripts/make_recompose_patch.py` (rewrites the patch from the checkout's difference to `BASE`,
using a temporary index, submodules and `.shrek-patch` left out) and keep the patch with the
change. Never ship edits that are only in `recompose/`.

A `recompose/` without `.git` (the old hand-kept copy) is used as it is, with a notice. To
switch, move it away (for example to `recompose.old`) and run `py -3 scripts/get_recompose.py`.

A separate, newer upstream `recompose` checkout can be passed via `--recompose`,
`RECOMPOSE_DIR`, or `-DXBOXRECOMP_DIR` for reference only, but builds without Shrek's patch.

### Inside recompose

- **Lifting pipeline (Python, needs only `capstone`):**
  - `scripts/recompile.py` drives the four stages: `parse` (`tools.xbe_parser`), `disasm`
    (`tools.disasm`), `identify` (`tools.func_id`), `lift` (`tools.recomp`).
  - Other `tools/`: `xiso` (disc extraction), `xdk_symbols` (XbSymbolDatabase wrapper),
    `xdk_port_symbols`, `kernel_audit`, `seed_from_log`, `abi_analysis`, `ghidra_naming`,
    `xbe_patch`, `conformance`, `input_ui`.
  - Other `scripts/`: `survey_xbe_library.py`, `run_and_report.py`, `stall_report.py`,
    `section_calls.py`, `regen_title_main.py`, `new_title.py`.
- **C runtime (`src/`):** `kernel/` (kernel ordinals, `kernel_bridge.c`), `d3d/` (D3D8 HLE
  over `rhi.h` with backends `rhi_d3d11.c`, `rhi_vulkan.c`, `rhi_metal.m`), `audio/` and
  `apu/` (DirectSound HLE), `input/`, `usb/`, `nv2a/`, `hle/`, `video/`, `net/`, `platform/`,
  `host/`, `launcher/`, `config/`, `replay/`.
- `templates/new-game/` (what this repo was copied from), `templates/runtime/`
  (`recomp_types.h` and friends, copied into the gen dir by the lift).
- `third_party/` submodules: XbSymbolDatabase, Vulkan-Headers, volk, VulkanMemoryAllocator,
  SDL, libsamplerate, miniupnp (plus reference-only Cxbx-Reloaded, xemu, nxdk). `third_party/dxc`
  is a download, not a submodule.

### Our files

| Path | What | In git? |
|---|---|---|
| `CMakeLists.txt` | `project(shrek_recomp C CXX)`, `add_subdirectory(${XBOXRECOMP_DIR})`, globs `src/recomp/gen/*.c`; options `RECOMP_ABI_CHECK`, `SHREK_LTO`, `SHREK_AVX2` | yes |
| `src/main.c` | host entry (template's, with Shrek's entry point / XBE path / game dir defines) | yes |
| `src/recomp_manual.c` | hand-written overrides, the only place for them | yes |
| `src/shrek_opt.h` | native optimised replacements used by `recomp_manual.c` | yes |
| `config/seeds/544D0001.json` | seed function starts | yes |
| `config/sections/`, `config/xbe_patches/`, `config/extra_symbols/` | per-title steering, `<TITLEID>.json` (currently empty) | yes |
| `scripts/build.py`, `build-desktop.cmd`, `build-desktop.sh` | one-step build | yes |
| `scripts/get_dxc.py` | fetches DXC into `<recompose>/third_party/dxc` | yes |
| `docs/` | our bug reports and notes about recompose, incl. `ultramix-fixes-port.md` | yes |
| `patches/recompose-shrek.patch` | **all** of Shrek's changes to recompose, against `BASE` | yes |
| `scripts/get_recompose.py`, `scripts/make_recompose_patch.py` | fetch + patch recompose; rewrite the patch | yes |
| `recompose/` | made by `get_recompose.py` | **no** |
| `patches/ultramix-fixes-2026-12-20.patch` | record of the 2026-12-20 Ultramix port alone (already inside `recompose-shrek.patch`; do not apply it) | yes |
| `backup/ultramix-port-2026-12-20/` | the files that port replaced | **no** (ignored) |
| `rom/` | the disc image (`rom/game.iso`); only `rom/README.md` is tracked | **no** |
| `game/` | extracted disc, plus `default_analysis.json`, `default_xdk_symbols.json` beside the XBE | **no** |
| `src/recomp/gen/` | generated C | **no** |
| `build/` (`pipeline/`, `xbsdb/`, `cmake/`, `iso_check/`) | stage outputs, XbSymbolDatabase build, CMake build | **no** |

Note: on GitHub since 2026-12-22 (Thumos96/shrek-recomp).

### recompose conventions that put title data inside recompose, and what we do instead

| recompose default | Where it would write or read | What we do |
|---|---|---|
| Seeds | `recompile.py` reads `<recompose>/config/seeds/<TITLEID>.json`; `tools.seed_from_log` **writes** there by default | Pass `--project <repo>` to `recompile.py`: its `config_file()` uses `<project>/config/seeds/544D0001.json` first. Always pass `--seeds config/seeds/544D0001.json` (absolute path) to `tools.seed_from_log`. |
| Data sections | `<recompose>/config/sections/<TITLEID>.json` | Same `--project` lookup: `config/sections/544D0001.json` here. |
| XBE patches | `<recompose>/config/xbe_patches/<TITLEID>.json` | Same `--project` lookup, or `--xbe-patches FILE`. |
| Extra XDK symbols | `tools.xdk_symbols` reads `<recompose>/config/extra_symbols/<TITLEID>.json` only. `--project` does **not** apply. | Pass `--extra config/extra_symbols/544D0001.json` explicitly (`scripts/build.py` does). |
| Ported XDK symbols | `tools.xdk_port_symbols` always **writes** `<recompose>/config/extra_symbols/<TITLEID>.json`; it has no output option | Run it with `--dry-run` only, then copy the `+ name 0xADDR` lines into our own `config/extra_symbols/544D0001.json` by hand (format below). |
| Title project | `<recompose>/titles/<name>/` (`README`, `regen_title_main.py`, `run_and_report.py`) | The project is this repo. Never run `scripts/regen_title_main.py` or `new_title.py`: both write into `<recompose>/titles/`. Edit the three defines in `src/main.c` by hand. |
| Stage outputs | `<recompose>/tools/*/output/` (and `tools/xbe_patch/output/`) | Always pass `--work-dir build/pipeline`. |
| Generated C | `<recompose>/src/game/recomp/gen/` | `--project <repo>` sends it to `src/recomp/gen/` (or `--gen-dir`). |
| Disc and analysis JSON | `games/<title>/` in recompose | `game/` in this repo. The analysis JSON and `_xdk_symbols.json` land beside `game/default.xbe`. |

## 2. Pipeline and commands

`python -m tools.<x>` must run with the current directory at the recompose root (that is where
the `tools` package is). `scripts/recompile.py` sets its own working directory to recompose,
so give it absolute paths. Below, `R` is the recompose tree and `P` this repo, both absolute;
`py -3` on Windows, `python3` on Linux/macOS.

```sh
P="/path/to/shrek-recomp"   # adjust per shell
R="$P/recompose"
```

The one-step path is `build-desktop.cmd` / `sh build-desktop.sh` (`scripts/build.py`
`[--iso PATH] [--recompose PATH] [--vulkan|--no-vulkan] [--jobs N]`; by default it builds
on half the logical CPUs and keeps off core 0). It does every step below, checks
the XBE SHA-1 (`a185cae7...`) before and after extraction, and skips steps already done.
The manual steps follow.

### 2.1 Extract `rom/game.iso` into `game/` (`tools.xiso`)

Subcommands, from `tools/xiso/__main__.py`:

```sh
cd "$R"
python3 -m tools.xiso ls     "$P/rom/game.iso"                                # list (prints every file: avoid in agent context)
python3 -m tools.xiso get    "$P/rom/game.iso" default.xbe -o "$P/build/iso_check/"   # one file
python3 -m tools.xiso unpack "$P/rom/game.iso" -o "$P/game"                    # everything; -o is required
```

### 2.2 Title ID, XDK library versions, entry point (`tools.xbe_parser`)

Arguments: `xbe_path`, `--json FILE`, `--extract-sections DIR`, `--quiet`. The full report also
lists sections and every kernel import, so filter it:

```sh
cd "$R"
python3 -m tools.xbe_parser "$P/game/default.xbe" | grep -E "Title ID|Entry Point"
python3 -m tools.xbe_parser "$P/game/default.xbe" | sed -n '/--- Libraries/,/--- Kernel/p'   # XDK libs: NAME major.minor.build
python3 -m tools.xbe_parser "$P/game/default.xbe" --quiet --json "$P/game/default_analysis.json"
```

Stage `parse` of `recompile.py` writes the same JSON (default `<xbe stem>_analysis.json` beside
the XBE, override with `--json`). Do not open that JSON; query it with tools or `grep` for one
key (`"entry_point"`, `"title_id"`).

### 2.3 Name the statically linked XDK functions (`tools.xdk_symbols`)

XbSymbolDatabase covers XDK 3911 to 5849, D3D8 / DirectSound / XAPI; not XMV, networking and
some others.

Initialise and build the CLI once:

```sh
git -C "$R" submodule update --init --depth 1 third_party/XbSymbolDatabase   # get_recompose.py already does this
cmake -S "$R/third_party/XbSymbolDatabase" -B "$P/build/xbsdb" [-A x64 on Windows]
cmake --build "$P/build/xbsdb" --config Release --parallel
```

(recompose's own docs build into `third_party/XbSymbolDatabase/build`, which writes inside
recompose. We build into `build/xbsdb` and pass `--cli`.)

Run it (`xbe`, `--cli PATH`, `--out FILE`, `--extra FILE`; CLI lookup order is `--cli`, then
`XBSDB_CLI`, then `<R>/third_party/XbSymbolDatabase/build/**`):

```sh
cd "$R"
python3 -m tools.xdk_symbols "$P/game/default.xbe" \
    --cli "$P/build/xbsdb/<...>/XbSymbolDatabaseCLI[.exe]" \
    --extra "$P/config/extra_symbols/544D0001.json"
```

Output: `game/default_xdk_symbols.json`. `recompile.py` picks it up automatically from beside
the XBE (or `--hle-symbols FILE`) and passes it to the lift.

Where the database misses a library, `tools.xdk_port_symbols` copies names from another title
built on the same XDK by matching bytes inside the section named after the library:

```sh
cd "$R"
python3 -m tools.xdk_port_symbols --from "<other title>/default.xbe" --to "$P/game/default.xbe" \
    --library XMV [--bytes 48] --dry-run
```

The `--from` XBE needs its own `_xdk_symbols.json` beside it. Only unique matches count. Copy the
`+` lines into `config/extra_symbols/544D0001.json` in the shape `tools.xdk_symbols` reads:

```json
{"_why": ["how each was found"],
 "symbols": [{"name": "XMVDecoder_...", "address": 1234567, "library": "XMV", "kind": "function"}]}
```

`address` is an integer. Then re-run `tools.xdk_symbols` and re-lift.

### 2.4 parse, disasm, identify, lift (`scripts/recompile.py`)

```sh
python3 "$R/scripts/recompile.py" "$P/game/default.xbe" \
    --work-dir "$P/build/pipeline" --project "$P" --game-name Shrek
```

That is what `scripts/build.py` runs. Flags (from the script):

| Flag | Meaning |
|---|---|
| `--from STAGE` | start at `parse`, `disasm`, `identify` or `lift` (default `parse`) |
| `--only STAGE` | run one stage |
| `--all` | lift CRT and XDK code too; default is `--game-only` |
| `--project DIR` | gen dir `DIR/src/recomp/gen`, excludes functions defined in `DIR/src/recomp_manual.c`, and per-title config from `DIR/config/` |
| `--work-dir DIR` | stage outputs in `DIR/disasm`, `DIR/func_id`, `DIR/recomp` (incl. `icall_sites.json`), `DIR/xbe_patched` |
| `--gen-dir DIR` / `--manual FILE` | override the two `--project` defaults |
| `--seeds FILE` (repeatable) / `--no-seeds` | default: the title's seed file found as above |
| `--xbe-patches FILE` / `--no-xbe-patches` | stages read a patched copy; the original XBE is never written |
| `--hle-symbols FILE` | XDK symbols JSON when none is beside the XBE |
| `--split N` / `--split-lines N` / `--split-cost N` | how to cut generated files (default cost 14000) |
| `--jobs N` | lift processes |
| `--text-only` | disasm `.text` only. Faster and wrong for titles that call into library sections. Do not use. |
| `--trace-all-entries` | hook every function entry, for frontier counting with `RECOMP_TRACE_PROFILE` |
| `--json FILE`, `--dry-run`, `-v` | |

If the XBE or its patches changed since the last `parse`, `--from` silently restarts at
`parse` and `--only` refuses. Use `--dry-run` to see the exact stage commands.

Seed loop after a run (writes our seed file, never recompose's):

```sh
cd "$R"
python3 -m tools.seed_from_log "$P/run.log" "$P/game/default.xbe" \
    --functions "$P/build/pipeline/disasm/functions.json" \
    --seeds "$P/config/seeds/544D0001.json" --dry-run      # then without --dry-run
python3 "$R/scripts/recompile.py" "$P/game/default.xbe" --work-dir "$P/build/pipeline" \
    --project "$P" --game-name Shrek --from disasm
```

Seeds need `--from disasm` (or `parse`): the disassembler is the stage that reads them.

Calling conventions (`tools.abi_analysis`) are **not** one of `recompile.py`'s stages, and
`recompile.py` never passes `--abi-dir`/`--abi` to the lift. So the lift looks for
`<R>/tools/abi_analysis/output/abi_functions.json`; in both trees that file does not exist
today, so the lift warns `abi not found` and treats every function as cdecl with default
signatures. `tools.abi_analysis` takes `--disasm-dir`, `--func-id-dir`, `--output-dir`, so it
can write to `build/pipeline/abi/`, but there is no way to hand that to `recompile.py`. Using
it would mean running `tools.recomp` directly with `--abi`. Treat this as an open question
before relying on ABI data; do not write it into recompose's `tools/abi_analysis/output`
(that path has no check that it belongs to this XBE). `tools/ghidra_naming` likewise defaults
to paths inside recompose.

### 2.5 Kernel coverage (`tools.kernel_audit.coverage`)

```sh
cd "$R"
python3 -m tools.kernel_audit.coverage "$P/game/default_analysis.json" [--list]
```

Arguments: `analysis` and `--list` (also list ordinals already routed). It reads
`<R>/src/kernel/kernel_bridge.c` and `<R>/src/kernel/*.c` of the tree it runs from, so run it
from the tree you build with. Buckets: handled; `xbox_*` exists but needs a bridge wrapper
(check who owns the memory first); data exports; no implementation.

### 2.6 Configure and build

`project()` is `shrek_recomp`; the executable is `build/cmake/Release/shrek_recomp.exe`
(Windows, multi-config) or `build/cmake/shrek_recomp` (Ninja/Make). `scripts/build.py` uses:

```sh
# Windows (Visual Studio generator)
cmake -S "$P" -B "$P/build/cmake" -A x64 -DXBOXRECOMP_DIR="$R" -DXBOXRECOMP_VULKAN=ON|OFF
cmake --build "$P/build/cmake" --config Release --parallel

# Linux / macOS
CC=clang CXX=clang++ cmake -S "$P" -B "$P/build/cmake" -G Ninja -DCMAKE_BUILD_TYPE=Release -DXBOXRECOMP_DIR="$R"
cmake --build "$P/build/cmake" --parallel
```

CMake cache variables that matter:

| Variable | Where defined | Effect |
|---|---|---|
| `XBOXRECOMP_DIR` | our `CMakeLists.txt` | recompose tree; default `${CMAKE_CURRENT_SOURCE_DIR}/recompose` |
| `XBOXRECOMP_VULKAN` | `src/d3d/CMakeLists.txt` | Vulkan backend. Defaults ON only if Vulkan-Headers, volk, VMA and DXC's `dxcapi.h` are all found. ON without DXC is a fatal error. |
| `XBOXRECOMP_DXC_INCLUDE` | same | dir containing `dxcapi.h`, searched first |
| `XBOXRECOMP_METAL` | same, Apple only | native Metal backend; needs Vulkan ON and SPIRV-Cross static libs from the Vulkan SDK |
| `XBOXRECOMP_PREBUILT` | recompose `CMakeLists.txt` | link a prebuilt engine (same tree, compiler, build type, `RECOMP_ABI_CHECK`) |
| `XBOXRECOMP_LIFTED_OPT` | `cmake/lifted_code.cmake` | optimisation of lifted code off MSVC (e.g. `1` for `-O1`) |
| `RECOMP_ABI_CHECK` | ours | verify ebx/esi/edi/esp across every call (bring-up) |
| `SHREK_LTO`, `SHREK_AVX2` | ours | Release LTO and AVX2, both ON |
| `CMAKE_BUILD_TYPE` | | single-config generators; recompose defaults an empty one to Release |

Renderer selection:

- **Windows:** D3D11 (`rhi_d3d11.c`) is always built. Vulkan is added when
  `<R>/third_party/dxc/inc/dxcapi.h` exists. On Windows CMake looks **only** there (or at
  `XBOXRECOMP_DXC_INCLUDE`), not at `VULKAN_SDK`. `scripts/get_dxc.py` puts the official DXC
  release there; recompose itself only ships a Linux fetcher. `dxcompiler.dll` is copied next to
  the exe by our `CMakeLists.txt`. A Vulkan SDK is not needed to build on Windows (headers and volk
  are vendored); the GPU driver's Vulkan loader is used at run time.
- **Linux:** Vulkan is the only renderer. `bash "$R/tools/linux/install_deps.sh"` (system libs and
  clang, sudo) and `bash "$R/tools/linux/fetch_dxc.sh"` (DXC into `third_party/dxc`). CMake also
  finds DXC under `$VULKAN_SDK/include/dxc` or `/usr/local/include/dxc`. Without Vulkan the
  build warns that it has no renderer.
- **macOS (Apple Silicon):** install the LunarG Vulkan SDK (MoltenVK, loader, DXC); set
  `VULKAN_SDK` if it is not installed system-wide. Metal backend builds when the SDK's
  SPIRV-Cross libs are present. Clang + Ninja.
- **At run time:** `RECOMP_D3D8_BACKEND=d3d11|vulkan|metal|moltenvk|auto`, or `renderer = ...`
  in the title's settings file.

Common requirements: Python 3.10+ with `capstone` (`pip install capstone`), CMake 3.20+,
Visual Studio 2022 C/C++ workload (README also accepts 2019 Build Tools) or clang. Keep the repo
path under 85 characters on Windows (`scripts/build.py` refuses longer: MSBuild FTK1011).

Never start the game from a CMake target, custom command or test.

## 3. Guardrails

1. **recompose changes only through the patch, and only generic ones.** Never put
   title-specific addresses, seeds, symbols, patches, hooks or `#ifdef SHREK` code into
   recompose. If a bug is generic (it names an instruction, ordinal or API, not Shrek), write
   it up in `docs/` and ask before changing recompose; when approved, edit a
   `get_recompose.py` checkout and regenerate `patches/recompose-shrek.patch` with
   `make_recompose_patch.py`. Never edit a separate upstream `recompose` checkout directly.
2. **Title data lives here:** `config/seeds/`, `config/sections/`, `config/xbe_patches/`,
   `config/extra_symbols/` (all `544D0001.json`), C overrides in `src/recomp_manual.c` and
   helpers like `src/shrek_opt.h`. Watch the tools in the table in section 1 that default to
   writing into recompose, and pass our paths.
3. **Never commit, open or print the disc or anything derived from it:** `rom/`, `game/`,
   `*_analysis.json`, `*_xdk_symbols.json`, `build/` (incl. `build/pipeline/*/functions.json`,
   `xrefs.json`, `strings.json`), `src/recomp/gen/`, logs. Inspect them only through
   recompose's tools or a narrow `grep`, and quote only the addresses or lines needed.
   Never `xiso ls` or print a whole parser report into context.
4. **Never hand-edit generated C.** Fix the cause (seed, section, patch, symbol, runtime) and
   regenerate.
5. **Minimal, targeted C fixes.** For a crash, an unresolved `[ICALL] unknown target`, an
   unresolved jump or a missing kernel export, try in order: seed from the log and re-run from
   `disasm`; a section, patch or extra-symbol entry; only then an override in
   `src/recomp_manual.c` with a comment saying what recompose gets wrong and when it can be
   deleted. Missing kernel exports are runtime work in recompose: report them, do not stub them
   from here without asking.
6. Do not commit unless asked.

## Known gaps and contradictions in recompose

- `tools.xdk_port_symbols` writes a bare JSON **list** to
  `config/extra_symbols/<TITLEID>.json`, but `tools.xdk_symbols.load_extra` calls
  `data.get("symbols")`, which needs an object. Every shipped file there is an object. A file
  written by `xdk_port_symbols` would therefore crash `xdk_symbols`, and running it over an
  existing object file discards its `symbols`. Hence the `--dry-run` and copy-by-hand route.
- `tools.xdk_symbols --extra` and `load_extra` take the first file that exists from
  `[--extra, <R>/config/extra_symbols/<TID>.json]`; there is no `--project` lookup.
- `INSTRUCTIONS.md` part II still shows `--seeds config/seed_functions.json` and
  `tools.disasm ... --text-only`. `recompile.py` ignores `config/seed_functions.json` (warns) and
  argues against `--text-only`. Use the per-title file and the full disasm.
- `INSTRUCTIONS.md` says generated sources land in `src/game/recomp/gen/`; that is only without
  `--project`/`--gen-dir`.
- `docs/GETTING_STARTED.md` calls stages directly (`tools.disasm --text-only`, `tools.recomp
  --all --split 1000`) and the repo `xboxrecomp`; `recompile.py` defaults are now `--game-only`
  and `--split-cost 14000`.
- `INSTRUCTIONS.md` step 7 uses `-DXBOXRECOMP_DIR=../xboxrecomp` and no generator; our build
  needs `-A x64` on Windows.
- README says the Vulkan SDK provides DXC; on Windows CMake never looks at `VULKAN_SDK`. Its
  fatal-error text suggests setting it anyway.
- README says GCC on Linux; GETTING_STARTED says clang (GCC about 3x slower on lifted code).
- GETTING_STARTED calls `tools.abi_analysis` "do not skip", but `recompile.py` neither runs
  it nor forwards an ABI path, even with `--work-dir` (see 2.4). The lift's binary-mismatch
  guard checks only the disassembly summary, and only by file name.
