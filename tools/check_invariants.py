#!/usr/bin/env python3
"""Mechanically enforces PufferUI repository invariants that used to live only in prose.

Checks:
  1. No smart pointers (unique_ptr / shared_ptr / weak_ptr) in library, examples, or tests.
  2. Tiny, SDK-free declaration section in include/pufferui/pufferui.h (before PUFFERUI_IMPLEMENTATION).
  3. No `using namespace` directives in public headers (include/**/*.h).
  4. Every impl/*.inl slice included by pufferui.h begins with a 4-line comment banner
     (required by tools/amalgamate.ps1).
  5. Angle-bracket public includes (<pufferui/pufferui.h>) in src/, examples/, tests/.
  6. Every examples/atomic/*.cpp file is registered in CMakeLists.txt and handles --selftest.
  7. No mutable file-scope statics in include/pufferui/impl/components.inl.
  8. Interactive pui::comp *_props structs declare an explicit `uiid id` field (no label-derived IDs).
  9. No stale personal roadmap paths (~/.opencode/) in tracked documentation.
 10. Example/tutorial sources read frame state through `ui` accessors rather than mutable `context` fields.
 11. Every `*_style` slot member on `struct theme` in include/pufferui/pufferui.h is interpolated
     in `theme_lerp(...)` and exercised in `test_theme_lerp_slots` (tests/test_components.cpp).

Exit code 0 on pass, 1 on any invariant violation.
"""
from __future__ import annotations

import argparse
import os
import re
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent

FORBIDDEN_SMART_PTR = re.compile(
    r"\b(?:std::)?(?:unique_ptr|shared_ptr|weak_ptr|make_unique|make_shared)\b"
)
FORBIDDEN_DECL_INCLUDES = (
    "<vector>",
    "<map>",
    "<unordered_map>",
    "<cmath>",
    "<charconv>",
    "<SDL3/",
    "<vulkan/",
    "<slang-rhi.h>",
    "<hb.h>",
    "<windows.h>",
)
USING_NS_RE = re.compile(r"^\s*using\s+namespace\b")
RELATIVE_PUI_INC_RE = re.compile(r'^\s*#\s*include\s+"(?:pufferui/)?(?:pufferui|vulkan)\.h"')
IMPL_INCLUDE_RE = re.compile(r'^#include\s+"impl/([A-Za-z0-9_]+\.inl)"')
MUTABLE_STATIC_RE = re.compile(r"^\s*static\s+(?!constexpr\b|const\b|inline\b)[A-Za-z_]")
CTX_MUTABLE_FIELD_RE = re.compile(
    r"->(?:mouse_x|mouse_y|mouse_down|mouse_pressed|mouse_released|wheel_x|wheel_y|"
    r"now|dt|focused_id|active_id|hot_id|clip_depth|dl|st|ts)\b"
)
NON_INTERACTIVE_PROPS = {"section_props", "form_props"}


def strip_line_comment(line: str) -> str:
    idx = line.find("//")
    return line[:idx] if idx >= 0 else line


def iter_cpp_files(root: Path, dirs: tuple[str, ...]) -> list[Path]:
    out: list[Path] = []
    for d in dirs:
        base = root / d
        if not base.is_dir():
            continue
        for p in sorted(base.rglob("*")):
            if p.is_file() and p.suffix in {".h", ".hpp", ".cpp", ".inl"}:
                out.append(p)
    return out


def check_repo(root: Path) -> list[str]:
    errors: list[str] = []

    # 1. No smart pointers anywhere in first-party C++ sources.
    for path in iter_cpp_files(root, ("include", "src", "examples", "tests")):
        rel = path.relative_to(root).as_posix()
        text = path.read_text(encoding="utf-8", errors="replace")
        for lineno, line in enumerate(text.splitlines(), 1):
            code = strip_line_comment(line)
            if FORBIDDEN_SMART_PTR.search(code):
                errors.append(f"[smart-ptr] {rel}:{lineno}: smart pointer forbidden: {line.strip()}")

    # 2. Tiny, SDK-free declaration section in include/pufferui/pufferui.h.
    header = root / "include" / "pufferui" / "pufferui.h"
    if header.is_file():
        lines = header.read_text(encoding="utf-8", errors="replace").splitlines()
        impl_line = None
        for idx, line in enumerate(lines):
            if re.match(r"^\s*#\s*(?:ifdef\s+PUFFERUI_IMPLEMENTATION\b|if\s+defined\s*\(\s*PUFFERUI_IMPLEMENTATION\s*\))", line):
                impl_line = idx
                break
        if impl_line is None:
            errors.append("[decl-header] include/pufferui/pufferui.h missing #ifdef PUFFERUI_IMPLEMENTATION")
        else:
            for lineno, line in enumerate(lines[:impl_line], 1):
                if re.match(r"^\s*#\s*include\b", line):
                    for bad in FORBIDDEN_DECL_INCLUDES:
                        if bad in line:
                            errors.append(
                                f"[decl-header] include/pufferui/pufferui.h:{lineno}: "
                                f"heavy/SDK include {bad} forbidden in declaration section"
                            )
            # 4. Every impl/*.inl slice included by pufferui.h starts with a 4-line comment banner.
            for lineno, line in enumerate(lines[impl_line:], impl_line + 1):
                m = IMPL_INCLUDE_RE.match(line.strip())
                if not m:
                    continue
                slice_path = root / "include" / "pufferui" / "impl" / m.group(1)
                if not slice_path.is_file():
                    errors.append(
                        f"[impl-banner] include/pufferui/pufferui.h:{lineno}: missing slice {m.group(1)}"
                    )
                    continue
                slice_lines = slice_path.read_text(encoding="utf-8", errors="replace").splitlines()
                if len(slice_lines) < 4 or not all(
                    slice_lines[i].lstrip().startswith("//") for i in range(4)
                ):
                    errors.append(
                        f"[impl-banner] include/pufferui/impl/{m.group(1)}:1: "
                        "must begin with a 4-line '//' provenance banner for tools/amalgamate.ps1"
                    )

    # 3. No `using namespace` in public headers under include/.
    for path in iter_cpp_files(root, ("include",)):
        if path.suffix != ".h":
            continue
        rel = path.relative_to(root).as_posix()
        for lineno, line in enumerate(path.read_text(encoding="utf-8", errors="replace").splitlines(), 1):
            if USING_NS_RE.match(strip_line_comment(line)):
                errors.append(f"[header-using] {rel}:{lineno}: 'using namespace' forbidden in public header")

    # 5. Angle-bracket public includes in src/, examples/, tests/.
    for path in iter_cpp_files(root, ("src", "examples", "tests")):
        rel = path.relative_to(root).as_posix()
        for lineno, line in enumerate(path.read_text(encoding="utf-8", errors="replace").splitlines(), 1):
            if RELATIVE_PUI_INC_RE.match(line):
                errors.append(
                    f"[include-style] {rel}:{lineno}: use angle brackets <pufferui/pufferui.h>"
                )

    # 6. Every examples/atomic/*.cpp is registered in CMakeLists.txt and supports --selftest.
    cmake_path = root / "CMakeLists.txt"
    atomic_dir = root / "examples" / "atomic"
    if cmake_path.is_file() and atomic_dir.is_dir():
        cmake_text = cmake_path.read_text(encoding="utf-8", errors="replace")
        for cpp in sorted(atomic_dir.glob("*.cpp")):
            stem = cpp.stem
            rel = cpp.relative_to(root).as_posix()
            # Registered either by stem in PUFFERUI_*EXAMPLES or by explicit path.
            if not re.search(rf"\b{re.escape(stem)}\b", cmake_text):
                errors.append(f"[atomic-cmake] {rel}: not registered in CMakeLists.txt")
            src_text = cpp.read_text(encoding="utf-8", errors="replace")
            is_headless = bool(re.search(rf"PUFFERUI_HEADLESS_EXAMPLES[^)]*\b{re.escape(stem)}\b", cmake_text))
            if (
                not is_headless
                and "--selftest" not in src_text
                and "example_common.h" not in src_text
                and "vector_gallery.h" not in src_text
            ):
                errors.append(f"[atomic-selftest] {rel}: missing --selftest support (or shared harness)")

    # 7. No mutable file-scope statics in include/pufferui/impl/components.inl.
    comp_inl = root / "include" / "pufferui" / "impl" / "components.inl"
    if comp_inl.is_file():
        brace_depth = 0
        for lineno, line in enumerate(comp_inl.read_text(encoding="utf-8", errors="replace").splitlines(), 1):
            code = strip_line_comment(line)
            if brace_depth <= 1 and MUTABLE_STATIC_RE.match(code):
                errors.append(
                    f"[comp-static] include/pufferui/impl/components.inl:{lineno}: "
                    f"mutable file-scope static forbidden: {line.strip()}"
                )
            brace_depth += code.count("{") - code.count("}")

    # 8. Interactive pui::comp *_props structs declare explicit `uiid id`.
    if header.is_file():
        htext = header.read_text(encoding="utf-8", errors="replace")
        comp_start = htext.find("namespace comp")
        comp_end = htext.find("} // namespace comp", comp_start) if comp_start >= 0 else -1
        if comp_start >= 0 and comp_end > comp_start:
            comp_block = htext[comp_start:comp_end]
            for m in re.finditer(r"struct\s+([a-z0-9_]+_props)\s*\{([^}]*)\}", comp_block, re.S):
                name, body = m.group(1), m.group(2)
                if name in NON_INTERACTIVE_PROPS:
                    continue
                if not re.search(r"\buiid\s+id\b", body):
                    errors.append(
                        f"[comp-props-id] include/pufferui/pufferui.h: comp::{name} "
                        "must declare an explicit `uiid id` field"
                    )

    # 9. No stale personal roadmap paths (~/.opencode/) in tracked docs.
    for doc_root in (root, root / "docs"):
        if not doc_root.is_dir():
            continue
        glob_iter = doc_root.glob("*.md") if doc_root == root else doc_root.rglob("*.md")
        for md in sorted(glob_iter):
            rel = md.relative_to(root).as_posix()
            for lineno, line in enumerate(md.read_text(encoding="utf-8", errors="replace").splitlines(), 1):
                if "~/.opencode/" in line:
                    errors.append(f"[stale-doc-path] {rel}:{lineno}: dead local path '~/.opencode/'")

    # 10. Examples avoid reading mutable internal `context` fields directly.
    for path in iter_cpp_files(root, ("examples",)):
        rel = path.relative_to(root).as_posix()
        for lineno, line in enumerate(path.read_text(encoding="utf-8", errors="replace").splitlines(), 1):
            code = strip_line_comment(line)
            if CTX_MUTABLE_FIELD_RE.search(code):
                errors.append(
                    f"[ctx-field] {rel}:{lineno}: read frame state via `ui` accessors instead of "
                    f"context fields: {line.strip()}"
                )

    # 11. Every *_style slot on `struct theme` is interpolated in `theme_lerp` and tested in
    # `test_theme_lerp_slots` (prevents forgotten theme_lerp slots seen in agent ablations).
    if header.is_file():
        htext = header.read_text(encoding="utf-8", errors="replace")
        tm = re.search(r"\bstruct\s+theme\s*\{(.*?)\n\};", htext, re.S)
        lm = re.search(r"\binline\s+theme\s+theme_lerp\s*\([^)]*\)\s*\{(.*?)\n\}", htext, re.S)
        if tm and lm:
            theme_body, lerp_body = tm.group(1), lm.group(1)
            slots = re.findall(r"\b[a-z0-9_]+_style\s+([a-z0-9_]+)\s*(?:\{\}|=[^;]+)?\s*;", theme_body)
            comp_test = root / "tests" / "test_components.cpp"
            lerp_test_body = ""
            if comp_test.is_file():
                ct = comp_test.read_text(encoding="utf-8", errors="replace")
                ltm = re.search(r"PUI_TEST\s*\(\s*test_theme_lerp_slots\s*\)\s*\{(.*?)\n\}", ct, re.S)
                if ltm:
                    lerp_test_body = ltm.group(1)
            for slot in slots:
                if not re.search(rf"\b{re.escape(slot)}\.", lerp_body):
                    errors.append(
                        f"[theme-lerp] include/pufferui/pufferui.h: theme::{slot} is not interpolated in theme_lerp()"
                    )
                if lerp_test_body and not re.search(rf"\b{re.escape(slot)}\.", lerp_test_body):
                    errors.append(
                        f"[theme-lerp-test] tests/test_components.cpp: theme::{slot} missing from test_theme_lerp_slots"
                    )

    return errors


def main() -> int:
    ap = argparse.ArgumentParser(description="Check mechanically enforceable PufferUI invariants.")
    ap.add_argument("--root", type=Path, default=ROOT, help="Repository root to check")
    args = ap.parse_args()
    errors = check_repo(args.root.resolve())
    if errors:
        for err in errors:
            print(err, file=sys.stderr)
        print(f"invariant check FAILED: {len(errors)} violation(s)", file=sys.stderr)
        return 1
    print("all PufferUI invariants passed (11 checks)")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
