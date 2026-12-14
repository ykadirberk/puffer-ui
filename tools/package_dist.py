#!/usr/bin/env python3
"""Package a self-contained, distributable PufferUI folder (and optional .zip).

Collects built executables + required runtime DLLs + bundled fonts under bin/,
headers + single-file amalgamated header under include/ & single_header/,
static/import libraries under lib/, single TU under src/, and licenses/.

Usage:
    python tools/package_dist.py                         # auto-detect build dir
    python tools/package_dist.py --build-dir out/build/x64-rhi --config Release
    python tools/package_dist.py --zip                   # also write .zip archive
"""
from __future__ import annotations

import argparse
import os
import platform
import shutil
import subprocess
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent

# User-facing executables to ship in bin/ (skip test/bench binaries).
SKIP_EXE_PREFIXES = ("pui_core_", "pui_pump_", "pui_golden_", "pui_perf_", "pui_memory_",
                     "pui_preparation_", "pui_showcase_tests", "pui_vulkan_", "pui_harfbuzz_",
                     "pui_slang_rhi_tests", "pui_tut_todo_test", "pui_bench")


def is_dist_executable(path: Path) -> bool:
    name = path.name.lower()
    if platform.system() == "Windows":
        if not name.endswith(".exe"):
            return False
    else:
        if not os.access(path, os.X_OK) or path.is_dir():
            return False
    stem = path.stem.lower()
    if stem.endswith("_tests") or stem.endswith("_test") or stem.endswith("_bench"):
        return False
    return not any(stem.startswith(p) for p in SKIP_EXE_PREFIXES)


def copy_tree_clean(src: Path, dst: Path) -> None:
    if dst.exists():
        shutil.rmtree(dst)
    shutil.copytree(src, dst)


def find_default_build_dir() -> Path:
    candidates = [
        ROOT / "out" / "build" / "x64-rhi",
        ROOT / "out" / "build" / "x64-release",
        ROOT / "out" / "build" / "x64-debug",
        ROOT / "build",
    ]
    for c in candidates:
        if c.is_dir():
            return c
    return ROOT / "out" / "build" / "x64-rhi"


def run_amalgamate(out_header: Path) -> bool:
    script = ROOT / "tools" / "amalgamate.ps1"
    if not script.is_file():
        return False
    shell = shutil.which("pwsh") or shutil.which("powershell")
    if not shell:
        return False
    out_header.parent.mkdir(parents=True, exist_ok=True)
    rc = subprocess.run(
        [shell, "-NoProfile", "-ExecutionPolicy", "Bypass", "-File", str(script), "-Out", str(out_header)],
        cwd=str(ROOT),
        capture_output=True,
        text=True,
    )
    return rc.returncode == 0 and out_header.is_file()


def main() -> int:
    ap = argparse.ArgumentParser(description="Create a distributable PufferUI package folder.")
    ap.add_argument("--build-dir", type=Path, default=None, help="CMake build directory")
    ap.add_argument("--config", default="Release", help="Build configuration (Release or Debug)")
    ap.add_argument("--out", type=Path, default=None, help="Output folder (default: out/dist/pufferui-...)")
    ap.add_argument("--zip", action="store_true", help="Also create a .zip archive next to the folder")
    args = ap.parse_args()

    build_dir = (args.build_dir or find_default_build_dir()).resolve()
    if not build_dir.is_dir():
        print(f"ERROR: build directory not found: {build_dir}", file=sys.stderr)
        return 1

    plat = platform.system().lower()
    arch = platform.machine().lower() or "x64"
    if arch in ("amd64", "x86_64"):
        arch = "x64"
    dist_dir = (args.out or (ROOT / "out" / "dist" / f"pufferui-{plat}-{arch}-{args.config}")).resolve()
    if dist_dir.exists():
        shutil.rmtree(dist_dir)

    bin_dir = dist_dir / "bin"
    inc_dir = dist_dir / "include"
    lib_dir = dist_dir / "lib"
    src_dir = dist_dir / "src"
    lic_dir = dist_dir / "licenses"
    for d in (bin_dir, inc_dir, lib_dir, src_dir, lic_dir):
        d.mkdir(parents=True, exist_ok=True)

    # 1. Copy public headers + implementation slices + stb_truetype + single-file header.
    copy_tree_clean(ROOT / "include" / "pufferui", inc_dir / "pufferui")
    stb = ROOT / "vendored" / "stb" / "stb_truetype.h"
    if stb.is_file():
        shutil.copy2(stb, inc_dir / "stb_truetype.h")
    shutil.copy2(ROOT / "src" / "pufferui_impl.cpp", src_dir / "pufferui_impl.cpp")
    amalgamated = run_amalgamate(dist_dir / "single_header" / "pufferui.h")

    # 2. Copy runtime executables + DLLs + bundled assets into bin/.
    cfg_bin = build_dir / args.config
    if not cfg_bin.is_dir():
        cfg_bin = build_dir
    exe_count = 0
    dll_count = 0
    for item in sorted(cfg_bin.iterdir()):
        if item.is_file() and is_dist_executable(item):
            shutil.copy2(item, bin_dir / item.name)
            exe_count += 1
        elif item.is_file() and item.suffix.lower() in {".dll", ".so", ".dylib"}:
            shutil.copy2(item, bin_dir / item.name)
            dll_count += 1
    # Copy Agility SDK D3D12 folder if present next to binaries.
    for d3d12_dir in (cfg_bin / "D3D12", build_dir / "D3D12"):
        if d3d12_dir.is_dir() and not (bin_dir / "D3D12").exists():
            copy_tree_clean(d3d12_dir, bin_dir / "D3D12")
    # Copy bundled fonts/assets so distributed binaries are portable.
    if (ROOT / "assets").is_dir():
        copy_tree_clean(ROOT / "assets", bin_dir / "assets")

    # 3. Copy built PufferUI static libraries (and prebuilt deps when available).
    lib_exts = {".lib", ".a"}
    lib_count = 0
    for lib in sorted(build_dir.glob("pufferui*")):
        if lib.is_file() and lib.suffix.lower() in lib_exts:
            shutil.copy2(lib, lib_dir / lib.name)
            lib_count += 1
    for dep_lib_dir in (
        ROOT / "out" / "deps" / "sdl3" / args.config / "lib",
        ROOT / "out" / "deps" / "harfbuzz" / args.config / "lib",
        cfg_bin,
    ):
        if dep_lib_dir.is_dir():
            for lib in sorted(dep_lib_dir.iterdir()):
                if lib.is_file() and lib.suffix.lower() in lib_exts:
                    dst = lib_dir / lib.name
                    if not dst.exists():
                        shutil.copy2(lib, dst)
                        lib_count += 1

    # 3b. Third-party headers/libs a consumer needs to compile against the shipped libraries.
    deps_inc = inc_dir / "deps"
    for src, name in (
        (ROOT / "out" / "deps" / "sdl3" / args.config / "include", "SDL3-prefix"),
        (ROOT / "out" / "deps" / "harfbuzz" / args.config / "include" / "harfbuzz", "harfbuzz"),
        (build_dir / "_deps" / "slang-src" / "include", "slang"),
        (ROOT / "out" / "deps" / "slang-rhi-src" / "include", "slang-rhi"),
    ):
        if src.is_dir():
            copy_tree_clean(src, deps_inc / name)
    for pattern_root, pattern in (
        (build_dir / "_deps" / "pufferui_slang_rhi-build", "*.lib"),
        (build_dir / "_deps" / "slang-src" / "lib", "*.lib"),
    ):
        if pattern_root.is_dir():
            for lib in sorted(pattern_root.glob(pattern)):
                dst = lib_dir / lib.name
                if not dst.exists():
                    shutil.copy2(lib, dst)
                    lib_count += 1

    # 4. Copy license files.
    for lic in (
        ROOT / "LICENSE",
        ROOT / "LICENSE.txt",
        ROOT / "vendored" / "harfbuzz" / "COPYING",
        ROOT / "assets" / "fonts" / "README.md",
    ):
        if lic.is_file():
            dst_name = "harfbuzz-COPYING.txt" if lic.name == "COPYING" else (
                "fonts-README.md" if lic.parent.name == "fonts" else lic.name
            )
            shutil.copy2(lic, lic_dir / dst_name)
    if (ROOT / "docs" / "licenses").is_dir():
        for lic in sorted((ROOT / "docs" / "licenses").iterdir()):
            if lic.is_file():
                shutil.copy2(lic, lic_dir / lic.name)

    # 5. The consumer guide shipped next to the binaries.
    guide = ROOT / "docs" / "distribution.md"
    text = guide.read_text(encoding="utf-8") if guide.is_file() else "See docs/distribution.md.\n"
    text = text.replace("{{PLATFORM}}", f"{plat}-{arch}-{args.config}")
    (dist_dir / "README.md").write_text(text, encoding="utf-8")

    zip_path = None
    if args.zip:
        zip_base = dist_dir.parent / dist_dir.name
        zip_path = Path(shutil.make_archive(str(zip_base), "zip", dist_dir.parent, dist_dir.name))

    print(f"Distributable package ready: {dist_dir}")
    print(f"  executables: {exe_count}, dlls: {dll_count}, libs: {lib_count}, single_header: {amalgamated}")
    if zip_path:
        print(f"  zip archive: {zip_path}")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
