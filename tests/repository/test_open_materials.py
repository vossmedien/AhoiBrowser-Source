import json
import pathlib
import subprocess
import sys
import tempfile
import unittest
import zipfile

ROOT = pathlib.Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / "tools"))

from release import common, open_materials  # noqa: E402


def git(root: pathlib.Path, *args: str) -> None:
    subprocess.run(["git", "-C", str(root), *args], check=True, capture_output=True)


def candidate(root: pathlib.Path) -> tuple[pathlib.Path, pathlib.Path, pathlib.Path]:
    source = root / "source"
    source.mkdir()
    git(source, "init", "-q")
    git(source, "config", "user.email", "test@example.invalid")
    git(source, "config", "user.name", "Test")
    (source / "config/build").mkdir(parents=True)
    (source / "config/build/ahoi-public-release.gn").write_text(
        'proprietary_codecs = false\nffmpeg_branding = "Chromium"\nenable_widevine = false\nenable_ahoi_ubo_classic = false\n'
    )
    (source / "LICENSE").write_text("GPL\n")
    (source / "NOTICE").write_text("Notice\n")
    (source / "app.txt").write_text("candidate\n")
    git(source, "add", ".")
    git(source, "commit", "-qm", "candidate")
    materials = root / "materials"
    (materials / "licenses").mkdir(parents=True)
    (materials / "Third-Party-Notices.txt").write_text("Notices\n")
    (materials / "licenses/Chromium.txt").write_text("BSD\n")
    source_inputs = materials / "Source-Inputs.json"
    source_inputs.write_text(json.dumps({"components": [{"name": "Chromium", "license": "BSD-3-Clause"}]}))
    return source, materials, source_inputs


class OpenMaterialsTests(unittest.TestCase):
    def test_creates_deterministic_candidate_bound_archives(self):
        with tempfile.TemporaryDirectory() as raw:
            root = pathlib.Path(raw)
            source, materials, source_inputs = candidate(root)
            output = root / "out"
            first = open_materials.create_open_release_materials(
                public_source=source, materials_root=materials, source_inputs=source_inputs,
                output_dir=output, version="1.2.3", build_number="7"
            )
            source_zip = output / first["sourceArchive"]["file"]
            notice_zip = output / first["noticesArchive"]["file"]
            source_bytes, notice_bytes = source_zip.read_bytes(), notice_zip.read_bytes()
            second = open_materials.create_open_release_materials(
                public_source=source, materials_root=materials, source_inputs=source_inputs,
                output_dir=output, version="1.2.3", build_number="7"
            )
            self.assertEqual(first, second)
            self.assertEqual(source_bytes, source_zip.read_bytes())
            self.assertEqual(notice_bytes, notice_zip.read_bytes())
            self.assertEqual(40, len(first["candidate"]["publicGitRevision"]))
            with zipfile.ZipFile(notice_zip) as archive:
                self.assertIn("SOURCE.md", archive.namelist())
                self.assertIn("licenses/Chromium.txt", archive.namelist())

    def test_rejects_dirty_candidate_missing_license_and_non_open_profile(self):
        with tempfile.TemporaryDirectory() as raw:
            root = pathlib.Path(raw)
            source, materials, source_inputs = candidate(root)
            (source / "app.txt").write_text("dirty\n")
            with self.assertRaisesRegex(common.ReleaseError, "clean Git"):
                open_materials.create_open_release_materials(
                    public_source=source, materials_root=materials, source_inputs=source_inputs,
                    output_dir=root / "out", version="1.2.3", build_number="7"
                )
            git(source, "add", ".")
            git(source, "commit", "-qm", "clean")
            (materials / "licenses/Chromium.txt").unlink()
            with self.assertRaisesRegex(common.ReleaseError, "license evidence"):
                open_materials.create_open_release_materials(
                    public_source=source, materials_root=materials, source_inputs=source_inputs,
                    output_dir=root / "out", version="1.2.3", build_number="7"
                )
            (materials / "licenses/Chromium.txt").write_text("BSD\n")
            (source / "config/build/ahoi-public-release.gn").write_text("proprietary_codecs = true\n")
            git(source, "add", ".")
            git(source, "commit", "-qm", "non-open")
            with self.assertRaisesRegex(common.ReleaseError, "proprietary_codecs"):
                open_materials.create_open_release_materials(
                    public_source=source, materials_root=materials, source_inputs=source_inputs,
                    output_dir=root / "out", version="1.2.3", build_number="7"
                )


if __name__ == "__main__":
    unittest.main()
