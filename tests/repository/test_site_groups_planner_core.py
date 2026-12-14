import pathlib
import shutil
import subprocess
import sys
import unittest


ROOT = pathlib.Path(__file__).resolve().parents[2]
FIXTURES = ROOT / "fixtures/site-groups"
TESTDATA = ROOT / "overlay/chromium/src/ahoi/browser/ui/site_groups/testdata"
SMOKE = ROOT / "tools/site_groups/planner_smoke/run.py"


class SiteGroupsPlannerCoreTests(unittest.TestCase):
    def test_chromium_testdata_mirrors_shared_fixture(self):
        # Chromium tests read DIR_SRC_TEST_DATA_ROOT, which cannot reach the
        # repository fixture; the copy must never drift from it.
        for name in ("base-set.json", "matching-cases.json"):
            with self.subTest(name):
                self.assertEqual((FIXTURES / name).read_bytes(),
                                 (TESTDATA / name).read_bytes())

    @unittest.skipUnless(shutil.which("clang++"), "clang++ not available")
    def test_chromium_free_core_passes_fixture(self):
        result = subprocess.run([sys.executable, str(SMOKE)], cwd=ROOT,
                                check=False, capture_output=True, text=True)
        self.assertEqual(0, result.returncode, result.stdout + result.stderr)
        self.assertIn("C++ site-groups core smoke:", result.stdout)


if __name__ == "__main__":
    unittest.main()
