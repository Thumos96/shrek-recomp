#!/usr/bin/env python3
"""Build the Shrek executable from your own disc image, in one step.

    py -3 scripts/build.py                  (Windows; or double-click build-desktop.cmd)
    python3 scripts/build.py                (Linux/macOS; or sh build-desktop.sh)

    --iso PATH        the disc image (default: rom/game.iso, else the one .iso in rom/)
    --recompose PATH  another recompose checkout (default: recompose/, or RECOMPOSE_DIR)

What it does, each step skipped when its result is already there and current:

  1. checks the tools: Python with capstone, CMake, and recompose/
  2. checks the disc: its default.xbe must be the one this project was made
     from (SHA-1 below), so a different disc or region stops here
  3. extracts the disc into game/ (recompose's tools.xiso)
  4. names the statically linked XDK functions (XbSymbolDatabase, built
     once into build/xbsdb)
  5. recompiles the XBE to C (recompose's scripts/recompile.py, using
     --work-dir build/pipeline --project .)
  6. configures and builds with CMake into build/cmake/:
     build/cmake/Release/shrek_recomp.exe (Windows) or
     build/cmake/shrek_recomp (Linux/macOS). The Vulkan renderer needs
     Microsoft's DXC in recompose/third_party/dxc; when it is not there this
     asks whether to fetch it (scripts/get_dxc.py: the official release,
     checked against its SHA-256), and without it builds Direct3D 11 only.

    --vulkan          fetch DXC if it is missing, without asking
    --no-vulkan       neither ask nor fetch; build without Vulkan if DXC is missing
    --jobs N          how many compilers to run at once. Default: half the CPU's
                      cores, so the PC stays usable. The first core, the one the
                      system uses most, is left alone either way.

recompose/ is not kept in this repository: the first build fetches it
(scripts/get_recompose.py: the public repository at a fixed commit, the
libraries it builds with, and patches/recompose-shrek.patch, Shrek's changes
to it). Nothing is written inside rom/, and nothing inside recompose/ after
that (except DXC into its git-ignored third_party/dxc). Everything derived from the disc stays in game/,
src/recomp/gen/, and build/, which git ignores.
"""

import argparse
import ctypes
import glob
import hashlib
import os
import shutil
import subprocess
import sys
import time
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
TITLE = "Shrek"
TITLE_ID = "544D0001"
# default.xbe of Shrek (North America / USA), the image this project
# (its seeds, entry point, and overrides) was made from.
XBE_SHA1 = "a185cae73715eecc9dae737ced77cc21a294cbbf"
WINDOWS = os.name == "nt"
BUILD_DIR = ROOT / "build" / "cmake"
EXE = (BUILD_DIR / "Release" / "shrek_recomp.exe" if WINDOWS
       else BUILD_DIR / "shrek_recomp")


def step(n, text):
    print(f"\n=== {n}/6  {text}", flush=True)


def fail(text):
    print(f"\nerror: {text}", file=sys.stderr, flush=True)
    sys.exit(1)


def run(argv, cwd=None):
    print("  $ " + " ".join(f'"{a}"' if " " in str(a) else str(a) for a in argv), flush=True)
    r = subprocess.run([str(a) for a in argv], cwd=str(cwd) if cwd else None)
    if r.returncode != 0:
        fail(f"{Path(str(argv[0])).name} exited with {r.returncode} (see the output above)")


def sha1(path):
    h = hashlib.sha1()
    with open(path, "rb") as f:
        for block in iter(lambda: f.read(1 << 20), b""):
            h.update(block)
    return h.hexdigest()


def first_core(cpus):
    """The logical CPUs of the first core: CPU 0 and, with two threads a core, its other one."""
    try:
        if WINDOWS:
            class Info(ctypes.Structure):    # SYSTEM_LOGICAL_PROCESSOR_INFORMATION
                _fields_ = [("mask", ctypes.c_size_t), ("relation", ctypes.c_uint32),
                            ("rest", ctypes.c_uint64 * 2)]
            get = ctypes.WinDLL("kernel32", use_last_error=True).GetLogicalProcessorInformation
            size = ctypes.c_uint32(0)
            get(None, ctypes.byref(size))
            info = (Info * (size.value // ctypes.sizeof(Info)))()
            if get(info, ctypes.byref(size)):
                for i in info:
                    if i.relation == 0 and i.mask & 1:       # RelationProcessorCore
                        return {c for c in cpus if i.mask >> c & 1}
        else:
            text = Path("/sys/devices/system/cpu/cpu0/topology/thread_siblings_list").read_text()
            found = set()
            for part in text.strip().split(","):
                a, _, b = part.partition("-")
                found.update(range(int(a), int(b or a) + 1))
            return found
    except (OSError, ValueError, AttributeError):
        pass
    return {0}


def use_cores(asked):
    """Leave the PC usable while this builds: returns how many jobs to run at once
    (half the logical CPUs unless --jobs says), and keeps this process on that many
    CPUs, the last ones, so never on the first core, which the system uses most.
    Every compiler started from here inherits that. The number of jobs alone is not
    enough: one Microsoft compiler runs several threads.
    (Ported from ddr-ultramix-recomp, 2026-12-20.)"""
    cpus = set(range(os.cpu_count() or 1))
    kernel32 = None
    me = None
    try:
        if WINDOWS:
            kernel32 = ctypes.WinDLL("kernel32", use_last_error=True)
            kernel32.GetCurrentProcess.restype = ctypes.c_void_p
            kernel32.GetProcessAffinityMask.argtypes = [ctypes.c_void_p] + [ctypes.POINTER(ctypes.c_size_t)] * 2
            kernel32.SetProcessAffinityMask.argtypes = [ctypes.c_void_p, ctypes.c_size_t]
            mine, system = ctypes.c_size_t(), ctypes.c_size_t()
            me = kernel32.GetCurrentProcess()
            # 0: a PC with more than 64 CPUs, in more than one group. Left alone.
            if kernel32.GetProcessAffinityMask(me, ctypes.byref(mine), ctypes.byref(system)) and mine.value:
                cpus = {c for c in range(64) if mine.value >> c & 1}
            else:
                kernel32 = None
        elif hasattr(os, "sched_getaffinity"):
            cpus = os.sched_getaffinity(0)
    except (OSError, AttributeError):
        kernel32 = None
    jobs = asked or max(1, len(cpus) // 2)
    rest = set(sorted(cpus - first_core(cpus))[-jobs:])
    kept_off = False
    if rest:
        try:
            if kernel32:
                kept_off = bool(kernel32.SetProcessAffinityMask(me, sum(1 << c for c in rest)))
            elif hasattr(os, "sched_setaffinity"):
                os.sched_setaffinity(0, rest)
                kept_off = True
        except OSError:
            pass
    print(f"Using {len(rest) if kept_off else min(jobs, len(cpus))} of {len(cpus)} logical CPU cores"
          + (", not core 0" if kept_off else "")
          + ("." if asked else " (--jobs N for another number)."), flush=True)
    return jobs


def parallel(jobs):
    """cmake --build's arguments for `jobs` compilers at once. Visual Studio multiplies
    projects by compilers a project, so there it is one project at a time."""
    if WINDOWS:
        return ["--", "/m:1", f"/p:CL_MPCount={jobs}", "/nodeReuse:false"]
    return ["--parallel", str(jobs)]


def find_cmake():
    """CMake on PATH, else the one Visual Studio (or its Build Tools) bundles."""
    found = shutil.which("cmake")
    if found or not WINDOWS:
        return found
    vswhere = Path(os.environ.get("ProgramFiles(x86)", r"C:\Program Files (x86)"),
                   "Microsoft Visual Studio", "Installer", "vswhere.exe")
    if vswhere.is_file():
        for extra in ([], ["-prerelease"]):
            r = subprocess.run([str(vswhere), "-latest", *extra, "-products", "*", "-requires",
                                "Microsoft.VisualStudio.Component.VC.Tools.x86.x64",
                                "-property", "installationPath"], capture_output=True, text=True)
            vs = r.stdout.strip().splitlines()[0] if r.returncode == 0 and r.stdout.strip() else ""
            bundled = Path(vs, "Common7", "IDE", "CommonExtensions", "Microsoft", "CMake",
                           "CMake", "bin", "cmake.exe") if vs else None
            if bundled and bundled.is_file():
                return str(bundled)
    for pf in (os.environ.get("ProgramFiles(x86)"), os.environ.get("ProgramFiles")):
        if not pf:
            continue
        matches = sorted(glob.glob(str(Path(pf, "Microsoft Visual Studio", "*", "*",
                                            "Common7", "IDE", "CommonExtensions",
                                            "Microsoft", "CMake", "CMake", "bin", "cmake.exe")),
                                   recursive=False), reverse=True)
        for m in matches:
            if os.path.isfile(m):
                return m
    return None


def find_iso(explicit):
    if explicit:
        p = Path(explicit)
        if not p.is_file():
            fail(f"no disc image at {p}")
        return p
    rom = ROOT / "rom"
    if (rom / "game.iso").is_file():
        return rom / "game.iso"
    isos = sorted(rom.glob("*.iso")) if rom.is_dir() else []
    if len(isos) == 1:
        return isos[0]
    if len(isos) > 1:
        fail("more than one .iso in rom/: rename yours to rom/game.iso, or pass --iso")
    return None


def check_tools(args):
    step(1, "Checking the tools")
    try:
        import capstone  # noqa: F401  (the disassembler recompose's pipeline uses)
    except ImportError:
        fail("Python's capstone package is missing. Install it with:\n"
             f'    "{sys.executable}" -m pip install capstone')
    if sys.version_info < (3, 10):
        fail(f"Python 3.10 or newer is needed (this is {sys.version.split()[0]})")

    # MSBuild's file tracker writes logs ~155 characters below build/cmake/ (the
    # deepest is under build/cmake/xboxrecomp/third_party/miniupnp/...), and a
    # path past Windows' 260-character limit fails there with error FTK1011,
    # minutes into the build.
    if WINDOWS and len(str(ROOT)) > 85:
        fail(f"this folder's path is {len(str(ROOT))} characters long:\n  {ROOT}\n"
             "  The build's deepest files would pass Windows' 260-character limit (MSBuild\n"
             "  error FTK1011). Move the folder somewhere shorter, such as C:\\shrek-recomp.")

    cmake = find_cmake()
    if not cmake:
        fail("CMake was not found. Install the Visual Studio Build Tools with "
             "\"Desktop development with C++\" (they include CMake), or CMake 3.20+.")

    explicit = args.recompose or os.environ.get("RECOMPOSE_DIR")
    recompose = Path(explicit or ROOT / "recompose").resolve()
    if not explicit:
        # recompose/ is fetched (public repository at get_recompose.BASE plus
        # patches/recompose-shrek.patch) the first time. A recompose/ that
        # get_recompose.py did not make (no .git) is used as it is.
        sys.path.insert(0, str(ROOT / "scripts"))
        import get_recompose
        try:
            get_recompose.ensure(recompose, allow_update=False)
        except get_recompose.FetchError as e:
            fail(str(e))
    if not (recompose / "scripts" / "recompile.py").is_file():
        fail(f"recompose was not found at {recompose}. Pass --recompose or set RECOMPOSE_DIR, "
             "or leave both out to have recompose fetched into recompose/.")

    print(f"  Python    {sys.version.split()[0]} with capstone")
    print(f"  CMake     {cmake}")
    print(f"  recompose {recompose}")
    return recompose, cmake


def xbe_ok(xbe):
    return xbe.is_file() and sha1(xbe) == XBE_SHA1


def extract(args, recompose):
    step(2, "Checking the disc")
    game = ROOT / "game"
    xbe = game / "default.xbe"
    if xbe_ok(xbe):
        print("  game/ already holds this disc's files (default.xbe matches); not extracting again")
        return xbe
    if xbe.is_file():
        fail(f"game/default.xbe is from a different disc (SHA-1 {sha1(xbe)}).\n"
             "  Move game/ out of the way and run this again to extract your disc.")
    iso = find_iso(args.iso)
    if not iso:
        fail("no disc image found. Put your own copy of Shrek (USA) in rom/ "
             "as rom/game.iso (see rom/README.md).")
    print(f"  disc image {iso}")
    probe = ROOT / "build" / "iso_check"
    probe.mkdir(parents=True, exist_ok=True)
    run([sys.executable, "-m", "tools.xiso", "get", iso, "default.xbe", "-o", str(probe) + os.sep],
        cwd=recompose)
    got = sha1(probe / "default.xbe")
    if got != XBE_SHA1:
        fail(f"this disc's default.xbe is not the one this project was made from:\n"
             f"  expected SHA-1 {XBE_SHA1}\n  found          {got}\n"
             "  It needs Shrek (North America / USA).")
    (probe / "default.xbe").unlink()

    step(3, "Extracting the disc into game/")
    run([sys.executable, "-m", "tools.xiso", "unpack", iso, "-o", game], cwd=recompose)
    if not xbe_ok(xbe):
        fail("extraction finished but game/default.xbe does not match; see the output above")
    return xbe


def find_xbsdb_cli(recompose):
    exe_name = "XbSymbolDatabaseCLI" + (".exe" if WINDOWS else "")
    env_cli = os.environ.get("XBSDB_CLI")
    if env_cli and os.path.isfile(env_cli):
        return env_cli
    for search_root in (ROOT / "build" / "xbsdb",
                        recompose / "third_party" / "XbSymbolDatabase" / "build"):
        found = next((p for p in glob.glob(str(search_root / "**" / exe_name), recursive=True)
                      if os.path.isfile(p)), None)
        if found:
            return found
    return None


def xdk_symbols(recompose, cmake, xbe, args):
    step(4, "Naming the XDK functions (XbSymbolDatabase)")
    cli = find_xbsdb_cli(recompose)
    if not cli:
        src = recompose / "third_party" / "XbSymbolDatabase"
        if not (src / "CMakeLists.txt").is_file():
            fail(f"{src} is missing. Run:\n"
                 "    git -C recompose submodule update --init --recursive third_party/XbSymbolDatabase")
        out = ROOT / "build" / "xbsdb"
        run([cmake, "-S", src, "-B", out] + (["-A", "x64"] if WINDOWS else []))
        run([cmake, "--build", out, "--config", "Release"] + parallel(args.jobs))
        cli = find_xbsdb_cli(recompose)
        if not cli:
            fail("XbSymbolDatabase built, but its command-line tool was not found in build/xbsdb")
    argv = [sys.executable, "-m", "tools.xdk_symbols", xbe, "--cli", cli]
    extra = ROOT / "config" / "extra_symbols" / f"{TITLE_ID}.json"
    if extra.is_file():
        argv += ["--extra", extra]
    run(argv, cwd=recompose)


def recompile(recompose, xbe, args):
    step(5, "Recompiling the XBE to C")
    run([sys.executable, recompose / "scripts" / "recompile.py", xbe,
         "--work-dir", ROOT / "build" / "pipeline", "--project", ROOT,
         "--game-name", TITLE, "--jobs", args.jobs], cwd=recompose)


def vulkan_submodules_present(recompose):
    tp = recompose / "third_party"
    return ((tp / "Vulkan-Headers" / "include" / "vulkan" / "vulkan.h").is_file()
            and (tp / "volk" / "volk.c").is_file()
            and (tp / "VulkanMemoryAllocator" / "include" / "vk_mem_alloc.h").is_file())


def want_vulkan(recompose, args):
    """DXC + Vulkan submodules present (DXC fetched if agreed): build Vulkan."""
    if not vulkan_submodules_present(recompose):
        print("  warning: Vulkan submodules (Vulkan-Headers, volk, VMA) are missing in recompose/third_party.\n"
              "  Building Direct3D 11 only.", flush=True)
        return False
    sys.path.insert(0, str(ROOT / "scripts"))
    import get_dxc
    if get_dxc.present(recompose):
        print("  DXC found: building the Vulkan renderer too", flush=True)
        return True
    if args.no_vulkan or not (WINDOWS or sys.platform.startswith("linux")):
        print("  DXC not found: Direct3D 11 only (scripts/get_dxc.py adds Vulkan)", flush=True)
        return False
    if not args.vulkan:
        if not sys.stdin.isatty():
            print("  DXC not found: Direct3D 11 only. Run scripts/get_dxc.py, or pass --vulkan, "
                  "to build the Vulkan renderer too.", flush=True)
            return False
        print("\n  The Vulkan renderer needs Microsoft's DXC shader compiler, which is not\n"
              f"  in this repository. Download it from GitHub ({get_dxc.ZIP_SIZE / 1e6:.1f} MB, "
              f"release {get_dxc.TAG})?\n"
              "  Without it the game builds with Direct3D 11 only.", flush=True)
        answer = input("  Download DXC? [Y/n] ").strip().lower()
        if answer not in ("", "y", "yes"):
            print("  Direct3D 11 only (scripts/get_dxc.py adds Vulkan later)", flush=True)
            return False
    try:
        get_dxc.install(recompose)
    except (OSError, RuntimeError) as e:
        print(f"  warning: DXC was not installed ({e}).\n  Building Direct3D 11 only.", flush=True)
        return False
    return get_dxc.present(recompose)


def build(recompose, cmake, args):
    step(6, "Building the executable")
    first = not (BUILD_DIR / "CMakeCache.txt").is_file()
    argv = [cmake, "-S", ROOT, "-B", BUILD_DIR, f"-DXBOXRECOMP_DIR={recompose.as_posix()}"]
    # Said every time: the option is cached, so DXC added after a first build
    # without it would otherwise never switch Vulkan on.
    vulkan_on = want_vulkan(recompose, args)
    if vulkan_on:
        argv += ["-DXBOXRECOMP_VULKAN=ON"]
    elif WINDOWS:
        argv += ["-DXBOXRECOMP_VULKAN=OFF"]
    if first:
        if WINDOWS:
            argv += ["-A", "x64"]            # the newest Visual Studio CMake knows
        else:
            if shutil.which("ninja"):
                argv += ["-G", "Ninja"]
            argv += ["-DCMAKE_BUILD_TYPE=Release"]
    # Configured every time: it is quick, and it picks up generated files the
    # recompile added or removed.
    run(argv)
    run([cmake, "--build", BUILD_DIR, "--config", "Release"] + parallel(args.jobs))
    if not EXE.is_file():
        fail(f"the build finished but {EXE} is not there; see the output above")
    return vulkan_on


def main():
    ap = argparse.ArgumentParser(description=__doc__.split("\n\n")[0])
    ap.add_argument("--iso", help="the disc image (default: rom/game.iso, else the one .iso in rom/)")
    ap.add_argument("--recompose", help="another recompose checkout (default: recompose/)")
    ap.add_argument("--vulkan", action="store_true",
                    help="fetch DXC for the Vulkan renderer if it is missing, without asking")
    ap.add_argument("--no-vulkan", action="store_true",
                    help="do not ask about or fetch DXC; without it, Direct3D 11 only")
    ap.add_argument("--jobs", type=int, metavar="N",
                    help="how many compilers to run at once (default: half the CPU's cores)")
    args = ap.parse_args()
    if args.jobs is not None and args.jobs < 1:
        ap.error("--jobs must be 1 or more")

    start = time.time()
    args.jobs = use_cores(args.jobs)
    recompose, cmake = check_tools(args)
    xbe = extract(args, recompose)
    xdk_symbols(recompose, cmake, xbe, args)
    recompile(recompose, xbe, args)
    vulkan_on = build(recompose, cmake, args)
    msg = (f"\nDone in {time.time() - start:.0f} s.\n  {EXE}\n"
           f"It finds the game in {ROOT / 'game'}. Start it from there, or double-click it.")
    if vulkan_on:
        msg += ("\nVulkan renderer built (select it in the in-game menu, or set "
                "RECOMP_D3D8_BACKEND=vulkan).")
    print(msg)


if __name__ == "__main__":
    main()
