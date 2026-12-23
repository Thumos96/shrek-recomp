# Fixes ported from the DDR Ultramix projects (2026-12-20)

The three Ultramix projects keep their generic recompose fixes in
`patches/recompose-ddr.patch` (Ultramix 1's is the fullest; Ultramix 3 adds six of its
own). Shrek's `recompose/` is a separate copy: the same upstream base (around commit
`a59f743`) plus its own changes from December 2-14, some of which already cover the same
ground. A full merge of the Ultramix patch gives 94 conflicting hunks in 20 files (31 in
`hle_menu.cpp` alone), so only the generic fixes Shrek was missing were ported, one by one.

Everything changed is listed below. The originals are in
`backup/ultramix-port-2026-12-20/`, and the diff of this port alone is
`patches/ultramix-fixes-2026-12-20.patch` (a record; do not apply it).

**Since later the same day** these fixes are part of `patches/recompose-shrek.patch`, which
holds all of Shrek's changes to recompose against upstream commit `a59f743` and is applied by
`scripts/get_recompose.py` (see CLAUDE.md, "How `recompose/` is kept"). To drop one of them,
edit a fetched `recompose/` and run `scripts/make_recompose_patch.py`.

## What was checked

- Every changed C file except `rhi_d3d11.c` passes `gcc -fsyntax-only -Wall -Wextra` against
  Shrek's own headers with no diagnostic the original file did not already have.
  `rhi_d3d11.c` is Windows-only and was reviewed by hand.
- `scripts/build.py` compiles and `--help` works; `use_cores()` was run on Linux.
- **Not done:** an MSVC build, or a run of the game. Build with `build-desktop.cmd` and play
  before relying on it.

## Ported into `recompose/`

| # | File | Fix | From |
|---|---|---|---|
| 1 | `src/d3d/rhi_vulkan.c` | `trace_on()` counted every call, wrapped after 2^31 and switched the debug trace on for good: Vulkan dropped to about 30 fps after one to two hours uncapped. Now counts only printed lines. | Ultramix 1-3 |
| 2 | `src/d3d/rhi_vulkan.c` | Pipelines were never freed. A destroyed shader or vertex layout now takes its pipelines with it, and past 512 the longest-unused quarter goes (never one used in the last 600 frames). Adapted to Shrek's cached `V.cur_p` / `V.desc_pipe` pointers, which are cleared when their pipeline goes, and to its `key_hash`; `prepare_draw` stamps `used` on the fast path too. Pipeline-cache saving now counts pipelines built, not held. | Ultramix 1-3 |
| 3 | `src/kernel/xbox_memory_layout.c` | Guest heap fragmentation: every alignment gap is now recorded (Shrek only kept gaps of 64 KB alignment and 64+ bytes), and adjacent free blocks are merged before an allocation is refused. Shrek already had the other two parts of this fix (merged entries leave the table; small heads are allowed). | Ultramix 1 |
| 4 | `src/kernel/kernel_rtl.c` | Critical-section contention reports: the counter stops at 17 instead of wrapping and reporting every wait. | Ultramix 1-3 |
| 5 | `src/hle/hle_dsound_stream.c` | Pause-mode statistics counters are 64-bit (`next` overflowed past 10^9). | Ultramix 1-3 |
| 6 | `src/d3d/d3d8_states.c` | `D3DTSS_MIPFILTER` = none samples the top mip level only, as the hardware does. | Ultramix 3 |
| 7 | `src/d3d/rhi_d3d11.c` | Leaving exclusive fullscreen restores the window's placement (it stayed screen-sized). Shrek already had the Alt+Enter half of this fix. | Ultramix 2, 3 |
| 8 | `src/hle/hle_d3d8.c` | A vertex attribute (colour etc.) set outside Begin/End is kept as the current value for the next draw, for `SetVertexDataColor`, `SetVertexData2f` and `SetVertexData4f`. | Ultramix 3 |
| 9 | `src/d3d/d3d8_shaders.c`, `src/hle/hle_d3d8_state.c` | Fixed-function vertex blending (`D3DRS_VERTEXBLEND` with an XYZB1-4 FVF) is drawn with WORLD..WORLD3 instead of WORLD alone; `VERTEXBLEND` is forwarded. Draws without blending are unchanged. | Ultramix 3 |
| 10 | `src/hle/hle_d3d8.c` | `hle_d3d8_set_model_views()` for titles that use `SetModelView` / `SetVertexBlendModelView`. Nothing calls it unless a title hooks those functions in `recomp_manual.c`; `SetTransform` behaves as before otherwise. | Ultramix 3 |
| 11 | `src/hle/hle_dsound.c` | `IDirectSoundBuffer_Play` with `DSBPLAY_SYNCHPLAYBACK` holds the buffer until `SynchPlayback` (it was refused, so the sound never played). A rate set with `SetFrequency` before the buffer has data is kept and applied when it gets some (it was dropped). | Ultramix 3 |

## Ported into the project

| # | File | Change | From |
|---|---|---|---|
| 12 | `scripts/build.py` | Builds on half the logical CPUs by default and keeps off core 0 (process affinity), so the PC stays usable; `--jobs N` for another number. Also passed to the lift (`recompile.py --jobs`). | Ultramix 1 |

## Already in Shrek (no change needed)

Infinite `oPos.w` black-screen fix, XAudio2 reverb with stereo input, float-depth shadow maps,
the NV2A ack thread waking on a GPU wait, the DirectSound clock pausing behind the menu, the
`GetBackBuffer2` half-frame-rate fix, and DXGI's own Alt+Enter turned off. Shrek's versions
were written separately and differ in detail.

## Not ported, and why

- **In-game menu, input bindings, texture dump/replace, audio-sync and latency
  work** from the Ultramix patch. These are features rather than bug fixes, and Shrek's copy
  has its own rewrites of the same files (`hle_menu.cpp`, `d3d8_device.c`, `d3d8_display.c`).
  Porting them is a merge job of its own.
- **Lifter changes** (`tools/recomp/regcache.py`, the register cache for MMX/SSE code, and
  `RECOMP_FLOAT_SUB_HOOK`). They change the generated C, so they need a re-lift and a test
  pass. The register cache is a large speed-up for SIMD-heavy code and is worth doing as a
  separate step.
- **Visual Studio's Clang (clang-cl) build** from the Ultramix CMake and `build.py`: their
  notes say the program ran about a fifth faster and shrank from 133 MB to 30 MB. It changes
  the compiler for `shrek_opt.h` and the `SHREK_LTO` / `SHREK_AVX2` options, so it was left out.
- **Precise clock and the 60 Hz gameplay hooks**: they patch DDR's own addresses.

## Added 2026-12-23: live resolution and texture filtering

The menu's Resolution and Texture filtering, and a preset that sets them, now apply at once
instead of at the next start. Ported from Ultramix 4 (first made for Ultramix 1; its
`docs/recompose-change-live-resolution.txt` describes the design):

- `d3d8_rescale.c` (new), `d3d8_device.c` (`rescale_apply`, at the top of `present_scene`),
  `d3d8_resources.c` (lists of live render targets and surfaces, remade at the new scale),
  `d3d8_display.c` (scale and anisotropy setters), `hle_menu.cpp`.
- Different from Ultramix: the device's own depth surface reports the title's size with the
  factor in `host_scale`, as Shrek's `d3d8_CreateDevice` makes it. Ultramix's reports host pixels.
- Left out: texture replacement and `console_targets`, which the Ultramix code is mixed with.

The log says `D3D8 display: resolution changed to 3x (1920x1440) while running`.
