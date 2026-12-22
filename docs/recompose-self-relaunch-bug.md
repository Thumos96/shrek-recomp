# Bug Report: `recompose` Self-Relaunch Fails When `LaunchPath` Names `default.xbe`

## Summary & Symptoms

Pressing any button during Shrek's Demo (attract mode) closes the game cleanly via `ExitProcess(0)` instead of returning to the title screen.

This is not a crash or access violation—the game intentionally performs an Xbox soft-reboot (`XLaunchNewImageA("D:\\default.xbe", ...)`) back into itself with launch data, and `recompose` fails to recognize the launch as a self-relaunch.

---

## Environment & Affected Upstream Files

- **Title:** Shrek (Title ID `0x544D0001`)
- **Host:** Windows (MSVC x64)
- **Affected `recompose/` files:**
  - `recompose/src/kernel/kernel_bridge.c`
    - `bridge_HalReturnToFirmware()` (lines 1407–1636; specifically lines 1480–1596)
    - `xbox_kernel_bridge_init()` (lines 248–273)
  - `recompose/src/kernel/xbox_title_update.c` (`xbox_launch_default()`, lines 165–203)
  - `recompose/src/kernel/kernel.h` (lines 327–334, 649)

---

## Root Cause

### 1. Primary Bug: Self-relaunch requires an empty `LaunchPath` (`page + 8 == 0`)

When exiting the Demo, Shrek calls `XLaunchNewImageA` (`sub_000BD835` via `sub_000BA550`) with `"D:\\default.xbe"` and launch data `"peach"` (`63616570 00000068 ...`). `XWriteTitleInfoNoReboot` (`sub_000BD6B2`) populates `LAUNCH_DATA_PAGE` (`LaunchDataPage`, kernel ordinal 164) with:
- `LaunchDataType = 0` (`LDT_TITLE`)
- `TitleId = 0x544D0001`
- `LaunchPath = "\Device\CdRom0;default.xbe"`
- `LaunchData = 63616570 00000068 00000000 ...`

`sub_000BD7F0` then calls `HalReturnToFirmware(2)` (quick reboot).

In `recompose/src/kernel/kernel_bridge.c`, `bridge_HalReturnToFirmware()` checks two branches for `routine == 2`:
1. **External image branch (lines 1483–1484):**
   ```c
   if (routine == 2 && page &&
       (BRIDGE_MEM8(page + 8) != 0 || BRIDGE_MEM32(page + 4) != recomp_config_title_id()))
   ```
   Because `LaunchPath` (`page + 8`) is non-empty (`"\Device\CdRom0;default.xbe"`), execution enters this branch, searches `launch_map` and `xbox_launch_default()` (neither of which matches), and logs `"has no recompiled image in launch_map"`.
2. **Self-relaunch branch (lines 1568–1570):**
   ```c
   if (routine == 2 && page && !(off && *off == '0') && count < 3
           && BRIDGE_MEM32(page + 4) == recomp_config_title_id()
           && BRIDGE_MEM8(page + 8) == 0)
   ```
   Because this requires `BRIDGE_MEM8(page + 8) == 0` (empty `LaunchPath`), `host_relaunch_self()` is skipped and `bridge_HalReturnToFirmware()` falls through to `xbox_HalReturnToFirmware(2)` -> `ExitProcess(0)`.

### 2. Secondary Bug: `RECOMP_RELAUNCH_COUNT` is never reset after interactive uptime

`bridge_HalReturnToFirmware()` caps self-relaunches at `count < 3` (`RECOMP_RELAUNCH_COUNT`) to prevent infinite boot loops. However, `RECOMP_RELAUNCH_COUNT` is never reset once the title has been running interactively. Any title that legitimately self-reboots more than 3 times in one session (for example, entering and exiting the Demo 4 times) will terminate on the 4th relaunch.

### 3. Cleanup Note: `RECOMP_LAUNCH_DATA` persists in the environment

In `xbox_kernel_bridge_init()` (`kernel_bridge.c` lines 248–273), `RECOMP_LAUNCH_DATA` is read from the environment and copied into `KDATA_LAUNCH_DATA_PAGE`, but `RECOMP_LAUNCH_DATA` is not cleared from the environment afterwards.

---

## Reproduction Steps & Log Evidence

1. Launch `shrek_recomp.exe`.
2. Wait on the title screen until the Demo (attract mode) starts, or press `Start` and wait for Demo mode.
3. Press any controller button during the Demo.
4. The game window closes immediately.

Minimal excerpt from `build/cmake/Release/shrek_recomp.log` (lines 6247–6248, 6450–6451):
```text
  [KERNEL] launch data page 0x80B1E000: type=0 titleid=0x544D0001 path='\Device\CdRom0;default.xbe'
  [KERNEL]   launch data: 63616570 00000068 00000000 00000000 00000000 00000000 00000000 00000000
  ...
  [KERNEL] HalReturnToFirmware: '\Device\CdRom0;default.xbe' (title 544D0001) has no recompiled image in launch_map
  [KERNEL] HalReturnToFirmware: routine=2 - title is exiting
```

Excerpt from `build/cmake/Release/xbox_kernel.log` (line 240):
```text
[18:01:39.073] INFO  [HAL   ] HalReturnToFirmware: routine=2 (exiting)
```

---

## Recommended Upstream Fix (Title-Agnostic)

1. **Add `xbox_launch_is_self(const char *xbox_path, uint32_t title_id)`** in `recompose/src/kernel/xbox_title_update.c` (and declare it in `recompose/src/kernel/kernel.h`):
   - Return `1` when `title_id == recomp_config_title_id()` and `xbox_path` is either empty (`""`) or refers to the disc root `default.xbe` (case-insensitive `\Device\CdRom0;default.xbe`, `\Device\CdRom0;\default.xbe`, `\Device\CdRom0\default.xbe`, or `D:\default.xbe`).
   - Continue to return `0` for other XBEs (`update.xbe`, `downloader.xbe`, `\$u\default.xbe`, subdirectory XBEs, or different title IDs).
2. **Update `bridge_HalReturnToFirmware()`** in `recompose/src/kernel/kernel_bridge.c`:
   - Keep `launch_map` and `xbox_launch_default()` checked first so explicit overrides (and title-update `$u\default.xbe` handoffs) still take precedence.
   - Trigger `host_relaunch_self()` with `RECOMP_LAUNCH_DATA` when `xbox_launch_is_self(xpath, tid)` is true, and suppress the misleading `"has no recompiled image in launch_map"` message in that case.
   - Reset `RECOMP_RELAUNCH_COUNT` when the process has been running interactively (e.g., uptime >= 5–10 seconds) before relaunching, preserving the 3-relaunch limit for rapid startup boot loops.
3. **Clear `RECOMP_LAUNCH_DATA`** in `xbox_kernel_bridge_init()` once consumed.
4. **Add unit tests** in `recompose/tests/title_update/test_title_update.c` covering empty path, `\Device\CdRom0;default.xbe`, `\Device\CdRom0\default.xbe`, `D:\default.xbe`, wrong title ID, `update.xbe`, `downloader.xbe`, and `\$u\default.xbe`.

---

## Current Title-Specific Workaround

Until `recompose` is updated upstream, `shrek-recomp/src/recomp_manual.c` wraps `sub_000BD6B2` (`XWriteTitleInfoNoReboot`) via `sub_000BD6B2_gen`:
- After `sub_000BD6B2_gen()` completes, if `TitleId == 0x544D0001` and `LaunchPath` is `\Device\CdRom0;default.xbe` (or `\Device\CdRom0;\default.xbe` / `\Device\CdRom0\default.xbe`), it clears `LaunchPath[0] = '\0'` so `bridge_HalReturnToFirmware()` takes the self-relaunch path.
- Shrek's `XGetLaunchInfo` (`sub_000BD78C`) never reads `LaunchPath` (only `LaunchDataType`, `TitleId`, and `LaunchData` at `+0x400`), so clearing `LaunchPath` is safe.
- It also tracks the first input poll in `sub_001B6556` and resets `RECOMP_RELAUNCH_COUNT` to `"0"` when >= 5 seconds have elapsed since input polling began.

This wrapper in `src/recomp_manual.c` can be removed once the upstream fix lands in `recompose`.
