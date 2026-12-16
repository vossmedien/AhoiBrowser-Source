import hashlib
import json
import pathlib
import sys
import tempfile
import unittest

ROOT = pathlib.Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / "tools"))

from release import chromium_inventory, common  # noqa: E402


def dump(path, value):
    path.write_bytes(common.canonical_json(value))


class ChromiumInventoryTests(unittest.TestCase):
    def fixture(self, root):
        credits = root / "about_credits.html"
        credits.write_text("credits\n")
        digest = hashlib.sha256(credits.read_bytes()).hexdigest()
        licenses = root / "licenses"
        licenses.mkdir()
        text = b"BSD\n"
        (licenses / "chromium-001.txt").write_bytes(text)
        license_digest = hashlib.sha256(text).hexdigest()
        entry = {"name": "Chromium", "sourceReference": "https://example.invalid/src", "licenseFile": "chromium-001.txt", "sha256": license_digest}
        index = root / "index.json"
        dump(index, {"sourceSha256": digest, "entries": [entry]})
        metadata = root / "metadata.json"
        dump(metadata, {"sourceSha256": digest, "entries": [{**entry, "sourceRecords": []}]})
        matches = root / "matches.json"
        dump(matches, {"ambiguous": [], "candidateSourcesSha256": hashlib.sha256(metadata.read_bytes()).hexdigest(), "combined": {}, "creditsIndexSha256": hashlib.sha256(index.read_bytes()).hexdigest(), "creditsSha256": digest, "files": {}, "matching": "normalized", "readmeEvidence": {}, "scope": "Credits, not a declaration of shipped components or supplier identity", "verifiedCredits": 1})
        return credits, index, metadata, matches, licenses

    def test_binds_credits_index_metadata_and_license_archive(self):
        with tempfile.TemporaryDirectory() as raw:
            paths = self.fixture(pathlib.Path(raw))
            result = chromium_inventory.validate_chromium_credits_inventory(
                about_credits_html=paths[0], credits_index=paths[1], chromium_metadata=paths[2],
                license_matches=paths[3], licenses_root=paths[4]
            )
            self.assertEqual("evidence-only", result["status"])
            self.assertEqual(1, result["creditsCount"])

    def test_rejects_wrong_built_credits_hash(self):
        with tempfile.TemporaryDirectory() as raw:
            paths = self.fixture(pathlib.Path(raw))
            paths[0].write_text("tampered\n")
            with self.assertRaisesRegex(common.ReleaseError, "not bound"):
                chromium_inventory.validate_chromium_credits_inventory(about_credits_html=paths[0], credits_index=paths[1], chromium_metadata=paths[2], license_matches=paths[3], licenses_root=paths[4])

    def test_dependency_file_resolves_only_one_candidate_path(self):
        with tempfile.TemporaryDirectory() as raw:
            paths = self.fixture(pathlib.Path(raw))
            matches = json.loads(paths[3].read_text())
            matches["ambiguous"] = [{"credit": "chromium-001.txt", "name": "Chromium", "paths": ["third_party/one", "third_party/two"]}]
            dump(paths[3], matches)
            matches["creditsIndexSha256"] = hashlib.sha256(paths[1].read_bytes()).hexdigest()
            matches["candidateSourcesSha256"] = hashlib.sha256(paths[2].read_bytes()).hexdigest()
            dump(paths[3], matches)
            dependency = pathlib.Path(raw) / "about_credits.d"
            dependency.write_text("out: /src/third_party/one/README.chromium\n")
            result = chromium_inventory.validate_chromium_credits_inventory(about_credits_html=paths[0], credits_index=paths[1], chromium_metadata=paths[2], license_matches=paths[3], licenses_root=paths[4], dependency_file=dependency)
            self.assertEqual(dependency.name, result["dependencyCoverage"]["file"])
            self.assertEqual([], list(result["ambiguous"]))
            self.assertEqual("third_party/one", result["resolvedAmbiguities"][0]["path"])


if __name__ == "__main__":
    unittest.main()
