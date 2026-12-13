#!/usr/bin/env python3
"""Build and install vendored HarfBuzz (with harfbuzz-gpu / Slug) once into out/deps/harfbuzz/<Config>.

Subsequent PufferUI CMake configures automatically reuse this prebuilt HarfBuzz
package instead of recompiling HarfBuzz on every build.

Usage:
    python tools/build_harfbuzz.py            # build + install Release
    python tools/build_harfbuzz.py --debug    # build + install Debug
    python tools/build_harfbuzz.py --all      # build + install Release and Debug
"""
import argparse
import os
import platform
import shutil
import subprocess
import sys

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
IS_WINDOWS = platform.system() == "Windows"


def import_msvc_env():
    if not IS_WINDOWS or shutil.which("cl"):
        return
    roots = [os.environ.get("ProgramFiles"), os.environ.get("ProgramFiles(x86)")]
    candidates = []
    for base in filter(None, roots):
        vs = os.path.join(base, "Microsoft Visual Studio")
        if not os.path.isdir(vs):
            continue
        for dirpath, _dirs, files in os.walk(vs):
            if "vcvars64.bat" in files:
                candidates.append(os.path.join(dirpath, "vcvars64.bat"))
    if not candidates:
        sys.exit("cl.exe not found and no vcvars64.bat under Program Files.")
    # Prefer the newest VS installation when multiple versions are installed.
    candidates.sort(reverse=True)
    bat = candidates[0]
    print(f"MSVC environment: {bat}")
    out = subprocess.run(
        f'"{bat}" >nul && set', shell=True, capture_output=True, text=True
    ).stdout
    for line in out.splitlines():
        key, sep, value = line.partition("=")
        if sep:
            os.environ[key] = value


def build_config(config: str, clean: bool) -> None:
    src_dir = os.path.join(ROOT, "vendored", "harfbuzz")
    build_dir = os.path.join(ROOT, "out", "deps", "harfbuzz-build", config)
    install_dir = os.path.join(ROOT, "out", "deps", "harfbuzz", config)
    if clean:
        for path in (build_dir, install_dir):
            if os.path.exists(path):
                shutil.rmtree(path)

    cmd = [
        "cmake",
        "-S",
        src_dir,
        "-B",
        build_dir,
        "-G",
        "Ninja",
        f"-DCMAKE_BUILD_TYPE={config}",
        f"-DCMAKE_INSTALL_PREFIX={install_dir}",
        "-DCMAKE_INTERPROCEDURAL_OPTIMIZATION=OFF",
        "-DBUILD_SHARED_LIBS=OFF",
        "-DHB_BUILD_UTILS=OFF",
        "-DHB_BUILD_SUBSET=OFF",
        "-DHB_BUILD_RASTER=OFF",
        "-DHB_BUILD_VECTOR=OFF",
        "-DHB_BUILD_GPU=ON",
        "-DHB_BUILD_GPU_DEMO=OFF",
    ]
    if IS_WINDOWS:
        cmd += ["-DCMAKE_C_COMPILER=cl.exe", "-DCMAKE_CXX_COMPILER=cl.exe"]
    print(f"\n==== Configure prebuilt HarfBuzz ({config})")
    subprocess.check_call(cmd, cwd=ROOT)
    print(f"\n==== Build prebuilt HarfBuzz ({config})")
    subprocess.check_call(["cmake", "--build", build_dir], cwd=ROOT)
    print(f"\n==== Install prebuilt HarfBuzz ({config}) -> {install_dir}")
    subprocess.check_call(["cmake", "--install", build_dir], cwd=ROOT)
    print(f"\nPrebuilt HarfBuzz ({config}) ready at: {install_dir}")


def main() -> int:
    ap = argparse.ArgumentParser(description="Build prebuilt HarfBuzz for PufferUI.")
    ap.add_argument("--debug", action="store_true", help="Build Debug configuration")
    ap.add_argument("--all", action="store_true", help="Build both Release and Debug")
    ap.add_argument("--clean", action="store_true", help="Wipe previous prebuilt build/install first")
    args = ap.parse_args()

    import_msvc_env()
    configs = ["Release", "Debug"] if args.all else (["Debug"] if args.debug else ["Release"])
    for cfg in configs:
        build_config(cfg, args.clean)
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
