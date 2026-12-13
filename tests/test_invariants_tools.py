"""Unit tests for tools/check_invariants.py."""
import importlib.util
from pathlib import Path
import tempfile
import unittest

ROOT = Path(__file__).resolve().parent.parent
SPEC = importlib.util.spec_from_file_location("check_invariants", ROOT / "tools" / "check_invariants.py")
MOD = importlib.util.module_from_spec(SPEC)
SPEC.loader.exec_module(MOD)


def make_minimal_valid_repo(root: Path) -> None:
    (root / "include" / "pufferui" / "impl").mkdir(parents=True)
    (root / "src").mkdir(parents=True)
    (root / "examples" / "atomic").mkdir(parents=True)
    (root / "tests").mkdir(parents=True)
    (root / "docs").mkdir(parents=True)
    (root / "include" / "pufferui" / "impl" / "core.inl").write_text(
        "// line 1\n// line 2\n// line 3\n// line 4\nint core_ok() { return 0; }\n",
        encoding="utf-8",
    )
    (root / "include" / "pufferui" / "pufferui.h").write_text(
        "#pragma once\n#include <cstdint>\nnamespace pui {\nnamespace comp {\n"
        "struct demo_props { uiid id = 0; };\n} // namespace comp\n}\n"
        "#if defined(PUFFERUI_IMPLEMENTATION)\n#include \"impl/core.inl\"\n#endif\n",
        encoding="utf-8",
    )
    (root / "CMakeLists.txt").write_text(
        "set(PUFFERUI_EXAMPLE_NAMES demo)\n", encoding="utf-8"
    )
    (root / "examples" / "atomic" / "demo.cpp").write_text(
        '#include <pufferui/pufferui.h>\n#include "../example_common.h"\nint main(){return 0;}\n',
        encoding="utf-8",
    )


class InvariantsTests(unittest.TestCase):
    def test_real_repository_passes_all_invariants(self):
        self.assertEqual(MOD.check_repo(ROOT), [])

    def test_catches_smart_pointers(self):
        with tempfile.TemporaryDirectory() as td:
            r = Path(td)
            make_minimal_valid_repo(r)
            (r / "src" / "bad.cpp").write_text(
                "#include <pufferui/pufferui.h>\nstd::unique_ptr<int> p;\n", encoding="utf-8"
            )
            errs = MOD.check_repo(r)
            self.assertTrue(any("[smart-ptr]" in e for e in errs), errs)

    def test_catches_heavy_decl_include_and_using_namespace(self):
        with tempfile.TemporaryDirectory() as td:
            r = Path(td)
            make_minimal_valid_repo(r)
            (r / "include" / "pufferui" / "pufferui.h").write_text(
                "#pragma once\n#include <vector>\nusing namespace pui;\n"
                "#if defined(PUFFERUI_IMPLEMENTATION)\n#include \"impl/core.inl\"\n#endif\n",
                encoding="utf-8",
            )
            errs = MOD.check_repo(r)
            self.assertTrue(any("[decl-header]" in e for e in errs), errs)
            self.assertTrue(any("[header-using]" in e for e in errs), errs)

    def test_catches_missing_banner_and_missing_props_id(self):
        with tempfile.TemporaryDirectory() as td:
            r = Path(td)
            make_minimal_valid_repo(r)
            (r / "include" / "pufferui" / "impl" / "core.inl").write_text(
                "// only one line\nint x = 1;\n", encoding="utf-8"
            )
            (r / "include" / "pufferui" / "pufferui.h").write_text(
                "#pragma once\nnamespace pui {\nnamespace comp {\n"
                "struct bad_props { bool enabled = true; };\n} // namespace comp\n}\n"
                "#if defined(PUFFERUI_IMPLEMENTATION)\n#include \"impl/core.inl\"\n#endif\n",
                encoding="utf-8",
            )
            errs = MOD.check_repo(r)
            self.assertTrue(any("[impl-banner]" in e for e in errs), errs)
            self.assertTrue(any("[comp-props-id]" in e for e in errs), errs)

    def test_catches_component_mutable_static_and_ctx_field_in_example(self):
        with tempfile.TemporaryDirectory() as td:
            r = Path(td)
            make_minimal_valid_repo(r)
            (r / "include" / "pufferui" / "impl" / "components.inl").write_text(
                "// 1\n// 2\n// 3\n// 4\nstatic int bad_global = 0;\n", encoding="utf-8"
            )
            (r / "examples" / "atomic" / "demo.cpp").write_text(
                '#include "pufferui/pufferui.h"\n// --selftest\nint f(context *c){return c->focused_id;}\n',
                encoding="utf-8",
            )
            errs = MOD.check_repo(r)
            self.assertTrue(any("[comp-static]" in e for e in errs), errs)
            self.assertTrue(any("[include-style]" in e for e in errs), errs)
            self.assertTrue(any("[ctx-field]" in e for e in errs), errs)

    def test_catches_unregistered_atomic_and_stale_doc_path(self):
        with tempfile.TemporaryDirectory() as td:
            r = Path(td)
            make_minimal_valid_repo(r)
            (r / "examples" / "atomic" / "orphan.cpp").write_text(
                "#include <pufferui/pufferui.h>\nint main(){return 0;}\n", encoding="utf-8"
            )
            (r / "docs" / "note.md").write_text("see ~/.opencode/plan/foo.md\n", encoding="utf-8")
            errs = MOD.check_repo(r)
            self.assertTrue(any("[atomic-cmake]" in e for e in errs), errs)
            self.assertTrue(any("[atomic-selftest]" in e for e in errs), errs)
            self.assertTrue(any("[stale-doc-path]" in e for e in errs), errs)

    def test_catches_missing_theme_lerp_slot_and_test(self):
        with tempfile.TemporaryDirectory() as td:
            r = Path(td)
            make_minimal_valid_repo(r)
            (r / "include" / "pufferui" / "pufferui.h").write_text(
                "#pragma once\nnamespace pui {\n"
                "struct foo_style { float x = 1.0f; };\n"
                "struct theme {\n    foo_style foo{};\n};\n"
                "inline theme theme_lerp(const theme &a, const theme &b, float t)\n{\n    return a;\n}\n"
                "namespace comp {\nstruct demo_props { uiid id = 0; };\n} // namespace comp\n}\n"
                "#if defined(PUFFERUI_IMPLEMENTATION)\n#include \"impl/core.inl\"\n#endif\n",
                encoding="utf-8",
            )
            (r / "tests" / "test_components.cpp").write_text(
                "#include <pufferui/pufferui.h>\nPUI_TEST(test_theme_lerp_slots)\n{\n    int ok = 1;\n}\n",
                encoding="utf-8",
            )
            errs = MOD.check_repo(r)
            self.assertTrue(any("[theme-lerp]" in e for e in errs), errs)
            self.assertTrue(any("[theme-lerp-test]" in e for e in errs), errs)


if __name__ == "__main__":
    unittest.main()
