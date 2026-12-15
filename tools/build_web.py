#!/usr/bin/env python3
"""Build PufferUI for the web (Emscripten + SlangRHI WebGPU) and package out/dist/pufferui-web-<Config>.

Automatically finds Emscripten from $EMSDK, out/deps/emsdk, or PATH (emcc).

Usage:
    python tools/build_web.py                     # Release build + package
    python tools/build_web.py --debug             # Debug build + package
    python tools/build_web.py --serve             # Build, package, and serve on localhost:8080
"""
from __future__ import annotations

import argparse
import os
import shutil
import subprocess
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent


def find_emsdk() -> Path | None:
    env = os.environ.get("EMSDK")
    if env and Path(env).is_dir():
        return Path(env)
    local = ROOT / "out" / "deps" / "emsdk"
    if local.is_dir():
        return local
    emcc = shutil.which("emcc")
    if emcc:
        # .../emsdk/upstream/emscripten/emcc -> emsdk root
        return Path(emcc).resolve().parent.parent.parent
    return None


def emsdk_env(emsdk: Path) -> dict[str, str]:
    env = os.environ.copy()
    env["EMSDK"] = str(emsdk)
    paths = [
        emsdk,
        emsdk / "upstream" / "emscripten",
        emsdk / "upstream" / "bin",
    ]
    for sub in ("node", "python"):
        d = emsdk / sub
        if d.is_dir():
            for child in sorted(d.iterdir(), reverse=True):
                if (child / "bin").is_dir():
                    paths.append(child / "bin")
                elif child.is_dir():
                    paths.append(child)
    env["PATH"] = os.pathsep.join(str(p) for p in paths if p.is_dir()) + os.pathsep + env.get("PATH", "")
    return env


def main() -> int:
    ap = argparse.ArgumentParser(description="Build PufferUI WebAssembly + SlangRHI WebGPU bundle.")
    ap.add_argument("--debug", action="store_true", help="Build Debug configuration")
    ap.add_argument("--clean", action="store_true", help="Remove previous wasm build directory first")
    ap.add_argument("--target", default="pui_tut_backends", help="CMake target to build (default: pui_tut_backends)")
    ap.add_argument("--serve", action="store_true", help="Serve out/dist/pufferui-web-<Config> on localhost:8080")
    args = ap.parse_args()

    emsdk = find_emsdk()
    if not emsdk:
        print(
            "ERROR: Emscripten SDK not found. Set $EMSDK or install into out/deps/emsdk (5.0.6).",
            file=sys.stderr,
        )
        return 1

    toolchain = emsdk / "upstream" / "emscripten" / "cmake" / "Modules" / "Platform" / "Emscripten.cmake"
    if not toolchain.is_file():
        print(f"ERROR: Emscripten toolchain not found at {toolchain}", file=sys.stderr)
        return 1

    cfg = "Debug" if args.debug else "Release"
    build_dir = ROOT / "out" / "build" / f"wasm-rhi-{cfg.lower()}"
    if args.clean and build_dir.exists():
        shutil.rmtree(build_dir)

    env = emsdk_env(emsdk)
    configure_cmd = [
        "cmake",
        "-S",
        str(ROOT),
        "-B",
        str(build_dir),
        "-G",
        "Ninja",
        f"-DCMAKE_TOOLCHAIN_FILE={toolchain}",
        f"-DCMAKE_BUILD_TYPE={cfg}",
        "-DPUFFERUI_WITH_SDL3=ON",
        "-DPUFFERUI_WITH_VULKAN=OFF",
        "-DPUFFERUI_WITH_HARFBUZZ=ON",
        "-DPUFFERUI_WITH_SLANG_RHI=ON",
        "-DPUFFERUI_SLANG_RHI_WGPU=ON",
        "-DPUFFERUI_BUILD_TESTS=OFF",
        "-DPUFFERUI_BUILD_EXAMPLES=ON",
    ]
    print(f"\n==== Configure PufferUI WebGPU ({cfg}) using {emsdk}")
    subprocess.check_call(configure_cmd, cwd=str(ROOT), env=env)

    print(f"\n==== Build {args.target} ({cfg})")
    subprocess.check_call(["cmake", "--build", str(build_dir), "--target", args.target], cwd=str(ROOT), env=env)

    out_bin = build_dir / cfg
    if not out_bin.is_dir():
        out_bin = build_dir
    dist_name = f"pufferui-web-{cfg}" if args.target == "pui_tut_backends" else f"{args.target}-web-{cfg}"
    dist_dir = ROOT / "out" / "dist" / dist_name
    dist_dir.mkdir(parents=True, exist_ok=True)

    copied = []
    for ext in (".html", ".js", ".wasm", ".data"):
        src = out_bin / f"{args.target}{ext}"
        if src.is_file():
            dst_name = "index.html" if ext == ".html" else src.name
            shutil.copy2(src, dist_dir / dst_name)
            copied.append(dst_name)
    if not copied:
        print(f"ERROR: no web artifacts found under {out_bin}", file=sys.stderr)
        return 1

    print(f"\nWebGPU bundle ready: {dist_dir}")
    print("  files:", ", ".join(copied))
    print(f"  serve: python -m http.server 8080 --directory \"{dist_dir}\"")

    if args.serve:
        subprocess.check_call([sys.executable, "-m", "http.server", "8080", "--directory", str(dist_dir)])
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
