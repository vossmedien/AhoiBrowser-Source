"""Release lines, backlog and deadline of tools/upstream_watch.py on a fixed feed.

Run: python3 -m unittest discover -s tools/tests -p 'test_*.py'
"""

import datetime as dt
import pathlib
import sys
import unittest

sys.path.insert(0, str(pathlib.Path(__file__).resolve().parents[1]))

import upstream_watch  # noqa: E402


def record(version, fraction, start, pinnable=False):
    return {
        "version": version,
        "fraction": fraction,
        "pinnable": pinnable,
        "serving": {"startTime": start},
    }


# Shape of the mac_arm64 Stable feed observed on 22 November 2026.
FEED_2026_11_22 = [
    record("159.0.8154.13", 0.005, "2026-11-18T18:53:47.121342Z"),
    record("158.0.8127.37", 1, "2026-11-17T19:07:20.796603Z", pinnable=True),
    record("158.0.8127.37", 0, "2026-11-12T21:05:47.579499Z"),
    record("158.0.8127.36", 0.2475, "2026-11-19T20:04:45.275222Z"),
    record("157.0.8103.81", 0.005, "2026-11-18T18:53:47.121342Z"),
    record("157.0.8103.80", 0.2475, "2026-11-19T20:04:45.275222Z"),
    record("157.0.8103.79", 0.495, "2026-11-19T20:04:45.275222Z"),
    record("156.0.8078.82", 0, "2026-11-12T20:28:55.532909Z"),
]
PIN = {"version": "157.0.8103.79", "commit": "a" * 40}
BEFORE = dt.datetime(2026, 11, 22, 9, 22, tzinfo=dt.timezone.utc)
AFTER = dt.datetime(2026, 11, 25, 0, 0, tzinfo=dt.timezone.utc)


class ReleaseLinesTests(unittest.TestCase):
    def lines(self, now):
        return upstream_watch.release_lines(
            pin_version=PIN["version"], records=FEED_2026_11_22, checked_at=now
        )

    def test_both_lines_and_backlog(self):
        lines = self.lines(BEFORE)
        self.assertEqual(lines["fullyRolled"]["version"], "158.0.8127.37")
        self.assertEqual(lines["fullyRolled"]["fraction"], 1.0)
        self.assertEqual(lines["staged"]["version"], "159.0.8154.13")
        self.assertEqual(lines["staged"]["fraction"], 0.005)
        self.assertEqual(lines["backlog"]["pinMilestone"], 157)
        self.assertEqual(lines["backlog"]["milestonesBehindFullyRolled"], 1)
        self.assertEqual(lines["backlog"]["milestonesBehindStaged"], 2)

    def test_seven_day_deadline_from_first_newer_release(self):
        deadline = self.lines(BEFORE)["deadline"]
        self.assertEqual(deadline["sinceVersion"], "158.0.8127.37")
        self.assertEqual(deadline["since"], "2026-11-17T19:07:20Z")
        self.assertEqual(deadline["due"], "2026-11-24T19:07:20Z")
        self.assertFalse(deadline["overdue"])
        self.assertTrue(self.lines(AFTER)["deadline"]["overdue"])

    def test_staged_deadline_counts_the_earliest_visible_start(self):
        staged = self.lines(BEFORE)["stagedDeadline"]
        # The halted 158.0.8127.37 record still proves serving since 12 Nov.
        self.assertEqual(staged["since"], "2026-11-12T21:05:47Z")
        self.assertEqual(staged["due"], "2026-11-19T21:05:47Z")
        self.assertTrue(staged["overdue"])

    def test_withdrawn_milestone_starts_no_deadline(self):
        lines = upstream_watch.release_lines(
            pin_version=PIN["version"],
            records=[record("158.0.8127.37", 0, "2026-11-12T21:05:47Z")],
            checked_at=BEFORE,
        )
        self.assertIsNone(lines["stagedDeadline"])
        self.assertIsNone(lines["deadline"])

    def test_security_data_is_reported_as_absent_not_invented(self):
        lines = self.lines(BEFORE)
        self.assertIsNone(lines["security"]["cveData"])
        self.assertEqual(lines["deadline"]["criticalDue"], "2026-11-19T19:07:20Z")
        self.assertTrue(lines["deadline"]["criticalOverdue"])

    def test_fully_rolled_patch_stays_a_candidate_beside_a_staged_milestone(self):
        feed = [
            record("158.0.8127.18", 0.005, "2026-11-04T18:20:00Z"),
            record("157.0.8103.80", 1, "2026-11-16T18:00:00Z", pinnable=True),
        ]
        patch = upstream_watch.decide(
            pin=PIN, records=feed, allow_major=False, allow_staged=False
        )
        self.assertEqual(patch["disposition"], "candidate")
        self.assertEqual(patch["release"]["version"], "157.0.8103.80")
        major = upstream_watch.decide(
            pin=PIN, records=feed, allow_major=True, allow_staged=False
        )
        self.assertEqual(major["release"]["version"], "158.0.8127.18")

    def test_staged_line_is_never_at_or_below_the_pin(self):
        lines = upstream_watch.release_lines(
            pin_version="160.0.8200.1", records=FEED_2026_11_22, checked_at=BEFORE
        )
        self.assertIsNone(lines["staged"])
        own = upstream_watch.release_lines(
            pin_version=PIN["version"],
            records=[record("157.0.8103.81", 0.005, "2026-11-18T18:53:47Z"),
                     record("156.0.8078.82", 1, "2026-11-12T20:28:55Z")],
            checked_at=BEFORE,
        )
        self.assertIsNone(own["staged"])

    def test_malformed_records_fail_closed(self):
        for bad in (
            {"version": "158.0.8127.37", "fraction": None},
            {"version": "158.0.8127.37", "fraction": 1, "serving": "x"},
            {"version": "158.0.8127.37", "fraction": 1,
             "serving": {"startTime": "2026-11-17T19:07:20"}},
        ):
            with self.subTest(bad=bad), self.assertRaises(upstream_watch.WatchError):
                upstream_watch.release_lines(
                    pin_version=PIN["version"], records=[bad], checked_at=BEFORE
                )

    def test_staged_milestone_is_the_roll_target(self):
        blocked = upstream_watch.decide(
            pin=PIN, records=FEED_2026_11_22, allow_major=False, allow_staged=False
        )
        self.assertEqual(blocked["disposition"], "major-blocked")
        self.assertEqual(blocked["release"]["version"], "159.0.8154.13")
        allowed = upstream_watch.decide(
            pin=PIN, records=FEED_2026_11_22, allow_major=True, allow_staged=False
        )
        self.assertEqual(allowed["disposition"], "candidate")
        self.assertEqual(allowed["release"]["version"], "159.0.8154.13")

    def test_pin_on_newest_line_has_no_deadline(self):
        lines = upstream_watch.release_lines(
            pin_version="159.0.8154.13", records=FEED_2026_11_22, checked_at=BEFORE
        )
        self.assertIsNone(lines["deadline"])
        self.assertEqual(lines["backlog"]["milestonesBehindStaged"], 0)


if __name__ == "__main__":
    unittest.main()
