import json
import pathlib
import subprocess
import sys
import tempfile
import unittest


ROOT = pathlib.Path(__file__).resolve().parents[2]
TOOL = ROOT / "tools/check_overlay_layers.py"
CONFIG = ROOT / "config/overlay-layers.json"


def config(**overrides):
    payload = {
        "schemaVersion": 1,
        "root": "overlay",
        "rule": "lower ranks must not include higher ranks",
        "layers": [
            {"rank": 0, "name": "foundation", "areas": ["browser/store"]},
            {"rank": 1, "name": "session", "areas": ["browser/session"]},
            {"rank": 2, "name": "presentation", "areas": ["browser/ui"]},
        ],
        "exceptions": [],
        "baseline": [],
    }
    payload.update(overrides)
    return payload


class OverlayLayerTests(unittest.TestCase):
    def write_tree(self, root: pathlib.Path, files: dict[str, str]) -> pathlib.Path:
        overlay = root / "overlay"
        for relative, content in files.items():
            path = overlay / relative
            path.parent.mkdir(parents=True, exist_ok=True)
            path.write_text(content, encoding="utf-8")
        return overlay

    def invoke(self, root: pathlib.Path, payload: dict, *args: str):
        config_path = root / "layers.json"
        config_path.write_text(json.dumps(payload), encoding="utf-8")
        return subprocess.run(
            [
                sys.executable,
                str(TOOL),
                "--repository",
                str(root),
                "--root",
                str(root / "overlay"),
                "--config",
                str(config_path),
                *args,
            ],
            cwd=ROOT,
            check=False,
            capture_output=True,
            text=True,
        )

    def test_forbidden_include_direction_fails(self):
        with tempfile.TemporaryDirectory() as temporary:
            root = pathlib.Path(temporary)
            self.write_tree(
                root,
                {
                    "browser/store/state.cc": '#include "ahoi/browser/ui/sidebar.h"\n',
                    "browser/ui/sidebar.h": "#pragma once\n",
                },
            )
            result = self.invoke(root, config())
            self.assertEqual(result.returncode, 1, result.stdout)
            report = json.loads(result.stdout)
            self.assertEqual(
                report["unexcused"],
                [
                    {
                        "file": "browser/store/state.cc",
                        "include": "ahoi/browser/ui/sidebar.h",
                        "from": "browser/store",
                        "to": "browser/ui",
                        "ranks": "0->2",
                    }
                ],
            )
            self.assertIn("browser/store/state.cc", result.stderr)

    def test_downward_include_is_allowed(self):
        with tempfile.TemporaryDirectory() as temporary:
            root = pathlib.Path(temporary)
            self.write_tree(
                root,
                {
                    "browser/ui/sidebar.cc": '#include "ahoi/browser/store/state.h"\n',
                    "browser/store/state.h": "#pragma once\n",
                },
            )
            result = self.invoke(root, config())
            self.assertEqual(result.returncode, 0, result.stderr)
            self.assertTrue(json.loads(result.stdout)["ready"])

    def test_baseline_entry_freezes_one_exact_pair(self):
        with tempfile.TemporaryDirectory() as temporary:
            root = pathlib.Path(temporary)
            self.write_tree(
                root,
                {
                    "browser/store/state.cc": (
                        '#include "ahoi/browser/ui/sidebar.h"\n'
                        '#include "ahoi/browser/ui/dialog.h"\n'
                    ),
                    "browser/ui/sidebar.h": "#pragma once\n",
                    "browser/ui/dialog.h": "#pragma once\n",
                },
            )
            payload = config(
                baseline=[
                    {
                        "file": "browser/store/state.cc",
                        "include": "ahoi/browser/ui/sidebar.h",
                        "reason": "reviewed exception",
                    }
                ]
            )
            result = self.invoke(root, payload)
            self.assertEqual(result.returncode, 1, result.stdout)
            report = json.loads(result.stdout)
            self.assertEqual(report["counts"]["baseline"], 1)
            self.assertEqual(
                [item["include"] for item in report["unexcused"]],
                ["ahoi/browser/ui/dialog.h"],
            )

    def test_resolved_baseline_entry_must_be_removed(self):
        with tempfile.TemporaryDirectory() as temporary:
            root = pathlib.Path(temporary)
            self.write_tree(root, {"browser/store/state.cc": "// no includes\n"})
            payload = config(
                baseline=[
                    {
                        "file": "browser/store/state.cc",
                        "include": "ahoi/browser/ui/sidebar.h",
                        "reason": "already resolved",
                    }
                ]
            )
            result = self.invoke(root, payload)
            self.assertEqual(result.returncode, 1, result.stdout)
            report = json.loads(result.stdout)
            self.assertEqual(report["counts"]["staleBaseline"], 1)
            self.assertFalse(report["ready"])

    def test_exception_needs_a_reason(self):
        with tempfile.TemporaryDirectory() as temporary:
            root = pathlib.Path(temporary)
            self.write_tree(
                root,
                {
                    "browser/store/state.cc": '#include "ahoi/browser/ui/sidebar.h"\n',
                    "browser/ui/sidebar.h": "#pragma once\n",
                },
            )
            payload = config(exceptions=[{"from": "browser/store", "to": "browser/ui"}])
            result = self.invoke(root, payload)
            self.assertEqual(result.returncode, 1)
            self.assertIn("has no reason", result.stderr)

    def test_exception_with_reason_excuses_the_direction(self):
        with tempfile.TemporaryDirectory() as temporary:
            root = pathlib.Path(temporary)
            self.write_tree(
                root,
                {
                    "browser/store/state.cc": '#include "ahoi/browser/ui/sidebar.h"\n',
                    "browser/ui/sidebar.h": "#pragma once\n",
                },
            )
            payload = config(
                exceptions=[
                    {
                        "from": "browser/store",
                        "to": "browser/ui",
                        "reason": "one reviewed adapter call",
                    }
                ]
            )
            result = self.invoke(root, payload)
            self.assertEqual(result.returncode, 0, result.stderr)
            report = json.loads(result.stdout)
            self.assertEqual(report["counts"]["exceptions"], 1)

    def test_undeclared_area_fails_closed(self):
        with tempfile.TemporaryDirectory() as temporary:
            root = pathlib.Path(temporary)
            self.write_tree(root, {"browser/unknown/state.cc": "// x\n"})
            result = self.invoke(root, config())
            self.assertEqual(result.returncode, 1)
            self.assertIn("undeclared overlay areas", result.stderr)

    def test_import_counts_as_an_include(self):
        # The overlay uses #import in Objective-C++; a rule that only knows
        # #include would let a new upward dependency pass silently.
        with tempfile.TemporaryDirectory() as temporary:
            root = pathlib.Path(temporary)
            self.write_tree(
                root,
                {
                    "browser/store/state.mm": '#import "ahoi/browser/ui/sidebar.h"\n',
                    "browser/ui/sidebar.h": "#pragma once\n",
                },
            )
            result = self.invoke(root, config())
            self.assertEqual(result.returncode, 1, result.stdout)
            report = json.loads(result.stdout)
            self.assertEqual(
                [item["include"] for item in report["unexcused"]],
                ["ahoi/browser/ui/sidebar.h"],
            )

    def test_repository_overlay_is_green_with_the_frozen_baseline(self):
        result = subprocess.run(
            [sys.executable, str(TOOL), "--repository", str(ROOT)],
            cwd=ROOT,
            check=False,
            capture_output=True,
            text=True,
        )
        self.assertEqual(result.returncode, 0, result.stderr)
        report = json.loads(result.stdout)
        self.assertTrue(report["ready"])
        self.assertEqual(report["counts"]["unexcused"], 0)
        self.assertEqual(report["counts"]["staleBaseline"], 0)
        self.assertGreater(report["counts"]["baseline"], 0)

    def test_repository_suite_runs_the_linter(self):
        suite = (ROOT / "scripts/test-repository.sh").read_text(encoding="utf-8")
        self.assertIn("tools/check_overlay_layers.py", suite)
        contributing = (ROOT / "CONTRIBUTING.md").read_text(encoding="utf-8")
        self.assertIn("config/overlay-layers.json", contributing)


if __name__ == "__main__":
    unittest.main()
