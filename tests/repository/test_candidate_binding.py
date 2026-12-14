"""The candidate binding must cover the bundled dylibs, not only the starter."""

import json
import os
import pathlib
import shutil
import subprocess
import tempfile
import unittest


ROOT = pathlib.Path(__file__).resolve().parents[2]
BINDING = ROOT / "tools/desktop_e2e/candidate_binding.mjs"
NODE = shutil.which("node")


@unittest.skipUnless(NODE, "needs node")
class CandidateBindingTest(unittest.TestCase):
    def make_bundle(self, root: pathlib.Path) -> pathlib.Path:
        app = root / "AhoiBrowser.app"
        (app / "Contents/MacOS").mkdir(parents=True)
        (app / "Contents/Frameworks").mkdir(parents=True)
        (app / "Contents/MacOS/AhoiBrowser").write_bytes(b"starter")
        (app / "Contents/Frameworks/libservices_network_network_service.dylib").write_bytes(
            b"policy v1"
        )
        return app

    def bind(self, app: pathlib.Path) -> dict:
        result = subprocess.run(
            [NODE, str(BINDING), "--app", str(app)],
            cwd=ROOT,
            check=True,
            capture_output=True,
            text=True,
        )
        return json.loads(result.stdout)

    def test_bundle_tree_hash_changes_with_a_dylib(self):
        with tempfile.TemporaryDirectory() as temporary:
            app = self.make_bundle(pathlib.Path(temporary))
            first = self.bind(app)
            self.assertEqual(len(first["bundleTreeSha256"]), 64)
            self.assertEqual(
                first["starterBinarySha256"], first["binarySha256"]
            )
            # A changed dylib must move the tree hash while the starter stays.
            (app / "Contents/Frameworks/libservices_network_network_service.dylib").write_bytes(
                b"policy v2"
            )
            second = self.bind(app)
            self.assertNotEqual(first["bundleTreeSha256"], second["bundleTreeSha256"])
            self.assertEqual(
                first["starterBinarySha256"], second["starterBinarySha256"]
            )

    def test_bundle_tree_hash_matches_the_release_algorithm(self):
        import sys

        sys.path.insert(0, str(ROOT / "tools"))
        from release.common import tree_sha256

        with tempfile.TemporaryDirectory() as temporary:
            app = self.make_bundle(pathlib.Path(temporary))
            self.assertEqual(
                self.bind(app)["bundleTreeSha256"], tree_sha256(app)
            )


if __name__ == "__main__":
    unittest.main()
