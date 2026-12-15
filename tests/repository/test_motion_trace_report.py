import pathlib
import sys
import tempfile
import unittest

ROOT = pathlib.Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / "tools" / "desktop_e2e"))

import motion_trace_report as mtr  # noqa: E402


def progress(t_ms, name, token, p, planned_ms=180):
    return (f"t_us={int(t_ms * 1000)} transition={name} token={token} "
            f"planned_us={planned_ms * 1000} progress={p:.3f}\n")


def throughput(name, planned_ms, duration_ms, delivered=9, gap_ms=16, expected=9, token="normal"):
    return (f"transition={name} token={token} "
            f"planned_us={planned_ms * 1000} start_us=0 end_us={int(duration_ms * 1000)} "
            f"expected_frames={expected} delivered_frames={delivered} "
            f"longest_gap_us={gap_ms * 1000}\n")


def sidebar(direction, *args, **kwargs):
    return throughput(f"sidebar-presentation-{direction}", *args, **kwargs)


def report(lines):
    with tempfile.NamedTemporaryFile("w", suffix=".trace", delete=False) as f:
        f.writelines(lines)
    return mtr.main([f.name])


class MotionTraceReportTest(unittest.TestCase):
    def test_smooth_run_within_budget(self):
        lines = [progress(1000 + i * 15, "navigation-surface", "normal", i / 12) for i in range(13)]
        self.assertEqual(0, report(lines))

    def test_gap_above_two_vsync_fails(self):
        lines = [progress(0, "sidebar-presentation", "normal", 0.0),
                 progress(90, "sidebar-presentation", "normal", 0.5),
                 progress(180, "sidebar-presentation", "normal", 1.0)]
        self.assertEqual(1, report(lines))

    def test_throughput_below_95_percent_fails(self):
        line = ("transition=modal-open token=quick planned_us=120000 start_us=0 end_us=120000 "
                "expected_frames=10 delivered_frames=9 longest_gap_us=16000\n")
        self.assertEqual(1, report([line]))

    def test_empty_compositor_sample_is_not_a_measured_zero(self):
        for expected, delivered, ratio in [(0, 0, None), (9, 0, 0.0), (9, 10, 1.111)]:
            with self.subTest(expected=expected, delivered=delivered):
                line = sidebar("open", 180, 180, expected=expected, delivered=delivered)
                run, = mtr.runs(mtr.parse([line]))
                result = mtr.judge(run, 16.667, mtr.load_spec())
                self.assertFalse(result["ok"])
                self.assertEqual(result["delivered"], ratio)

    def test_opening_and_closing_are_judged_by_their_own_duration(self):
        self.assertEqual(0, report([sidebar("open", 180, 180), sidebar("close", 135, 135)]))
        # A closing as slow as the opening, and the opening cut to the closing's time.
        self.assertEqual(1, report([sidebar("close", 135, 180)]))
        self.assertEqual(1, report([sidebar("open", 180, 135)]))

    def test_planned_duration_must_be_the_specified_one(self):
        # What the app planned and ran agrees, but is not what its token says.
        self.assertEqual(1, report([sidebar("close", 600, 600, expected=36, delivered=36)]))
        self.assertEqual(1, report([sidebar("close", 180, 180)]))
        self.assertEqual(1, report([sidebar("open", 135, 135)]))
        self.assertEqual(1, report([sidebar("open", 180, 180, token="unknown")]))
        self.assertEqual(0, report([throughput("modal-open", 120, 120, token="quick"),
                                    throughput("modal-close", 90, 90, token="quick")]))

    def test_address_bar_leaves_as_slowly_as_it_comes(self):
        self.assertEqual(0, report([throughput("navigation-surface-open", 180, 180),
                                    throughput("navigation-surface-close", 180, 180)]))
        self.assertEqual(1, report([throughput("navigation-surface-close", 135, 135)]))

    def test_end_may_round_up_to_one_measured_frame(self):
        # 60 Hz: 135 ms end on the ninth frame, at 150 ms, a late start later.
        self.assertEqual(0, report([sidebar("close", 135, 151.7)]))
        self.assertEqual(0, report([sidebar("close", 135, 164)]))
        self.assertEqual(1, report([sidebar("close", 135, 167)]))
        # 120 Hz allows only its own shorter frame.
        self.assertEqual(0, report([sidebar("close", 135, 155, expected=19, delivered=19)]))
        self.assertEqual(1, report([sidebar("close", 135, 164, expected=20, delivered=20)]))
        # Few counted frames never widen it beyond one display frame.
        self.assertEqual(1, report([sidebar("close", 135, 170, expected=2, delivered=2)]))
        # It never excuses an early end.
        self.assertEqual(1, report([sidebar("close", 135, 120)]))

    def test_specification_is_read_from_the_token_header(self):
        self.assertEqual(({"quick": 120, "normal": 180, "emphasized": 240}, 0.75), mtr.load_spec())

    def test_closing_keeps_the_frame_limits(self):
        self.assertEqual(1, report([sidebar("close", 135, 135, delivered=8)]))
        self.assertEqual(1, report([sidebar("close", 135, 135, gap_ms=34)]))

    def test_closing_right_after_opening_is_its_own_progress_run(self):
        opening = [progress(i * 15, "sidebar-presentation-open", "normal", i / 12) for i in range(13)]
        closing = [progress(200 + i * 15, "sidebar-presentation-close", "normal", 1 - i / 9, 135)
                   for i in range(10)]
        self.assertEqual(0, report(opening + closing))
        self.assertEqual(1, report(opening + closing[:5]))

        nav_open = [progress(i * 15, "navigation-surface-open", "normal", i / 12, 180) for i in range(13)]
        nav_close = [progress(220 + i * 15, "navigation-surface-close", "normal", 1 - i / 12, 180)
                     for i in range(13)]
        self.assertEqual(0, report(nav_open + nav_close))

    def test_trace_without_planned_duration_is_not_accepted(self):
        line = sidebar("open", 180, 180).replace("planned_us=180000 ", "")
        self.assertEqual(1, report([line]))

    def test_empty_trace_is_unreadable_input(self):
        self.assertEqual(2, report([]))


if __name__ == "__main__":
    unittest.main()
