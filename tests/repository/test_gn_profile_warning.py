import subprocess
import sys
import tempfile
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]


class GnProfileWarningTest(unittest.TestCase):
    def test_only_expensive_changes_warn_and_no_values_leak(self):
        wrapper = (ROOT / 'scripts/build-chromium-with-dependency-workarounds.sh').read_text()
        self.assertLess(wrapper.index('gn_profile_warning.py'), wrapper.index('gn gen "${out_dir}"'))
        with tempfile.TemporaryDirectory() as tmp:
            old, new = Path(tmp) / 'args.gn', Path(tmp) / 'release.gn'

            def warning():
                return subprocess.check_output(
                    [sys.executable, ROOT / 'tools/gn_profile_warning.py', old, new],
                    stderr=subprocess.STDOUT, text=True)

            new.write_text('symbol_level = 1\nffmpeg_branding = "internal"\n')
            self.assertEqual(warning(), '')
            old.write_text('ffmpeg_branding="internal"\nsymbol_level=1 # same\nother=true\n')
            self.assertEqual(warning(), '')
            old.write_text('symbol_level = 0\nffmpeg_branding = "public"\n')
            message = warning()
            self.assertIn('ffmpeg_branding, symbol_level', message)
            self.assertNotIn('public', message)
            self.assertNotIn('internal', message)
