"""#94/#120: the ambient CPU journey settles past the start tail before it measures."""

import pathlib
import re
import subprocess
import unittest

SCRIPT = pathlib.Path(__file__).resolve().parents[2] / "tools/desktop_e2e/ambient-motion-cpu-journey.sh"


class AmbientSettle(unittest.TestCase):
    def setUp(self):
        self.text = SCRIPT.read_text()

    def test_settle_is_configurable_and_covers_the_start_tail(self):
        default = int(re.search(r"SETTLE=\$\{SETTLE:-(\d+)\}", self.text).group(1))
        self.assertGreaterEqual(default, 120)  # the tail was still ~16 % in 30 s windows after 60 s
        self.assertIn('sleep "$SETTLE"', self.text)
        self.assertNotRegex(self.text, r"(?m)^  sleep 10$")

    def test_sample_rejects_process_churn_and_counter_resets(self):
        # Exercise only the calculation, without launching a browser.
        function = self.text[self.text.index("window_cpu()"):self.text.index("measure()")]
        for end, expected in (("4,10 22.50", "5.0"), ("4,11 22.50", None),
                              ("4 22.50", None), ("4,10 19.00", None)):
            with self.subTest(end=end):
                result = subprocess.run(
                    ["bash", "-c", function + 'WINDOW=30; window_cpu "4,10 21.00" "$1"',
                     "cpu-window", end], text=True, capture_output=True)
                self.assertEqual(0 if expected else 1, result.returncode, result.stderr)
                self.assertEqual(expected or "", result.stdout)

    def test_goal_and_thresholds_are_unchanged(self):
        self.assertIn("extra <= 5.0 and mean(\"level2\") <= 5.0", self.text)
        self.assertIn("RUNS=${RUNS:-3}; WINDOW=${WINDOW:-30}", self.text)


if __name__ == "__main__":
    unittest.main()
