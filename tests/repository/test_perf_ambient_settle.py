"""#94/#120: the ambient CPU journey settles past the start tail before it measures."""

import pathlib
import re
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

    def test_goal_and_thresholds_are_unchanged(self):
        self.assertIn("extra <= 5.0 and mean(\"level2\") <= 5.0", self.text)
        self.assertIn("RUNS=${RUNS:-3}; WINDOW=${WINDOW:-30}", self.text)


if __name__ == "__main__":
    unittest.main()
