#!/usr/bin/env python3
"""Build and install vendored SDL3 once into out/deps/sdl3/<Config>.

Subsequent PufferUI CMake configures automatically reuse this prebuilt SDL3
package (including the Windows D3D11 upload overlay) instead of recompiling SDL.

Usage:
    python tools/build_sdl3.py            # build + install Release
    python tools/build_sdl3.py --debug    # build + install Debug
    python tools/build_sdl3.py --all      # build + install Release and Debug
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
    for base in filter(None, roots):
        vs = os.path.join(base, "Microsoft Visual Studio")
        if not os.path.isdir(vs):
            continue
        for dirpath, _dirs, files in os.walk(vs):
            if "vcvars64.bat" in files:
                bat = os.path.join(dirpath, "vcvars64.bat")
                print(f"MSVC environment: {bat}")
                out = subprocess.run(
                    f'"{bat}" >nul && set', shell=True, capture_output=True, text=True
                ).stdout
                for line in out.splitlines():
                    key, sep, value = line.partition("=")
                    if sep:
                        os.environ[key] = value
                return
    sys.exit("cl.exe not found and no vcvars64.bat under Program Files.")


def build_config(config: str, clean: bool) -> None:
    src_dir = os.path.join(ROOT, "cmake", "prebuilt_sdl3")
    build_dir = os.path.join(ROOT, "out", "deps", "sdl3-build", config)
    install_dir = os.path.join(ROOT, "out", "deps", "sdl3", config)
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
    ]
    if IS_WINDOWS:
        cmd += ["-DCMAKE_C_COMPILER=cl.exe", "-DCMAKE_CXX_COMPILER=cl.exe"]
    print(f"\n==== Configure prebuilt SDL3 ({config})")
    subprocess.check_call(cmd, cwd=ROOT)
    print(f"\n==== Build prebuilt SDL3 ({config})")
    subprocess.check_call(["cmake", "--build", build_dir], cwd=ROOT)
    print(f"\n==== Install prebuilt SDL3 ({config}) -> {install_dir}")
    subprocess.check_call(["cmake", "--install", build_dir], cwd=ROOT)
    print(f"\nPrebuilt SDL3 ({config}) ready at: {install_dir}")


def main() -> int:
    ap = argparse.ArgumentParser(description="Build prebuilt SDL3 for PufferUI.")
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
