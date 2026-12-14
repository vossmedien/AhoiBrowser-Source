"""Guards the moving sail background of the empty window (#89, #94 design D).

The motion is a native Core Animation scene that loops in the render server;
Views paints the identical rest picture below it. The scene's values mirror
SceneD in the design template docs/design/2026-11-17-segel-entwuerfe/.
"""

from __future__ import annotations

import re
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
UI = ROOT / "overlay/chromium/src/ahoi/browser/ui"
EMPTY_STATE = UI / "empty_state"
VIEW = EMPTY_STATE / "empty_state_view.cc"
GEOMETRY = EMPTY_STATE / "sail_scene_geometry.h"
HOST = EMPTY_STATE / "sail_scene_host_mac.mm"
LAYERS = EMPTY_STATE / "sail_scene_layers_mac.mm"
BUILD_SCENE = EMPTY_STATE / "sail_scene_build_mac.mm"
RASTER = EMPTY_STATE / "sail_scene_raster_mac.mm"
POLICY = UI / "appearance/ambient_motion_policy.cc"
POWER_MAC = UI / "appearance/ambient_motion_power_mac.mm"
APPEARANCE_BUILD = UI / "appearance/BUILD.gn"
EMPTY_STATE_BUILD = EMPTY_STATE / "BUILD.gn"
CONCEPT = ROOT / "docs/design/2026-11-17-segel-hintergrund-lebendig.md"
TEMPLATE = ROOT / "docs/design/2026-11-17-segel-entwuerfe/project/segel.js"

# What the scene may animate: geometry of finished layers, their opacity and
# the outlines of small shapes (wings, spray). Nothing that re-rasterises the
# drawing per frame.
ALLOWED_KEY_PATHS = {
    "opacity",
    "position",
    "path",
    "transform",
    "transform.scale",
    "transform.scale.x",
    "transform.translation.x",
    "transform.translation.y",
    "transform.rotation.z",
    # The camera drift: one transform on the drawing's parent (#94, 22 Nov).
    "sublayerTransform.translation.x",
    "sublayerTransform.translation.y",
}


def floats(text: str) -> list[float]:
    return [float(v) for v in re.findall(r"-?\d+(?:\.\d+)?", text)]


class EmptyStateAmbientMotionTest(unittest.TestCase):
    def setUp(self) -> None:
        self.view = VIEW.read_text(encoding="utf-8")
        self.view += (EMPTY_STATE / "sail_lit_lines.cc").read_text(encoding="utf-8")
        self.geometry = GEOMETRY.read_text(encoding="utf-8")
        self.geometry += (EMPTY_STATE / "sail_scene_sky_geometry.h").read_text(encoding="utf-8")
        self.host = HOST.read_text(encoding="utf-8")
        self.layers = LAYERS.read_text(encoding="utf-8")
        self.scene = BUILD_SCENE.read_text(encoding="utf-8")
        self.scene += (EMPTY_STATE / "sail_scene_sky_mac.mm").read_text(encoding="utf-8")
        template = TEMPLATE.read_text(encoding="utf-8")
        self.scene_d = template[template.index("const SceneD") :]
        self.template = template

    def test_motion_loops_in_the_render_server(self) -> None:
        scene = self.layers + self.scene
        self.assertIn("repeatCount = HUGE_VALF", scene)
        self.assertIn("preferredFrameRateRange", self.layers)
        # The level under Darstellung sets rate and camera (#120, 22 Nov).
        self.assertIn("appearance::MotionStyleFor(GetBackgroundMotion())", self.view)
        self.assertIn("[state_->view setFrameRate:frame_rate cameraDrift:camera_drift]", self.host)
        for per_frame in ("NSTimer", "CADisplayLink", "CVDisplayLink",
                          "dispatch_source", "setNeedsDisplay", "Timer"):
            self.assertNotIn(per_frame, scene + self.view)

    def test_animation_only_touches_layer_geometry_opacity_and_shapes(self) -> None:
        key_paths = set(re.findall(r'(?:Sampled|Events)\(\s*@"([\w.]+)"', self.scene))
        key_paths |= set(re.findall(r'animationWithKeyPath:\s*@"([\w.]+)"', self.scene))
        key_paths |= set(re.findall(r'keyPath = @"([\w.]+)"', self.scene))
        # Key-path tables ({@"…", amount, period}) feed Sampled() by name;
        # no other indirect first argument may bypass the list.
        key_paths |= set(re.findall(r'\{@"([\w.]+)",', self.scene))
        indirect = set(re.findall(r'(?:Sampled|Events)\(\s*([A-Za-z_][\w.]*)\s*,', self.scene))
        self.assertEqual(indirect, {"axis.key_path"})
        self.assertTrue(key_paths)
        self.assertLessEqual(key_paths, ALLOWED_KEY_PATHS)

    def test_relayout_does_not_restart_running_motion(self) -> None:
        # Running and allowed: the update returns before Start (#94, 22 Nov:
        # pause and stop always run, so a covered scene hides at once).
        self.assertIn("if (allowed && scene_->IsRunning()) {\n      return;", self.view)
        start = self.view.index("void UpdateSceneBounds()")
        body = self.view[start : self.view.index("\n  }\n", start)]
        for restart in ("Start(", "Stop(", "SetDrawing("):
            self.assertNotIn(restart, body)

    def test_paused_scene_leaves_an_inactive_window(self) -> None:
        # The native scene lies above everything Views draws: an own panel's
        # in-window scrim (command bar) must not find it on screen (review
        # round 2, 22 Nov). It fades back in over the still image.
        self.assertIn("scene_->Pause(/*hide=*/!drawn || !active, /*fade_back=*/drawn);", self.view)
        self.assertIn("kFadeBackDuration", self.layers)

    def test_background_motion_off_is_the_still_image(self) -> None:
        # "Aus" ends at rest like reduced motion; the level applies live.
        self.assertIn("} else if (reduced_motion || low_power || off) {", self.view)
        self.assertIn(".motion_off = off,", self.view)
        self.assertIn("motion_registrar_.Add(", self.view)

    def test_motion_stops_for_every_pause_signal(self) -> None:
        for signal in (
            "IsDrawn()",
            "widget->IsActive()",
            "widget->IsMinimized()",
            "IsWindowOccluded()",
            "ShouldRenderRichAnimation()",
            "IsLowPowerModeEnabled()",
        ):
            self.assertIn(signal, self.view)
        for hook in (
            "OnWidgetActivationChanged",
            "OnWidgetVisibilityChanged",
            "VisibilityChanged(views::View* starting_from",
            "RemovedFromWidget",
            "RegisterOsSettingsChangedCallback",
            "LowPowerModeObserver",
        ):
            self.assertIn(hook, self.view)
        self.assertIn("NSWindowDidChangeOcclusionStateNotification", self.host)
        self.assertIn("removeObserver:", self.host)
        policy = POLICY.read_text(encoding="utf-8")
        for negation in ("!signals.window_minimized", "!signals.window_occluded",
                         "!signals.reduced_motion", "!signals.low_power_mode"):
            self.assertIn(negation, policy)
        self.assertIn("signals.drawn && signals.window_active", policy)
        self.assertIn(
            "NSProcessInfoPowerStateDidChangeNotification",
            POWER_MAC.read_text(encoding="utf-8"),
        )

    def test_stop_glides_to_the_identical_rest_picture(self) -> None:
        self.assertIn('@"ahoi.glide"', self.layers)
        self.assertIn("strongSelf.hidden = YES", self.layers)
        # Views paints the rest picture of design D below the scene.
        for part in ("PaintSky(", "PaintLitLines(", "PaintGlitter("):
            self.assertIn(part, self.view)
        self.assertIn("kStarRestLevel", self.view)
        self.assertIn("kSpeckRestLevel", self.view)

    def test_scene_is_inert(self) -> None:
        self.assertRegex(self.layers, r"hitTest:\(NSPoint\)point \{\s*return nil;")
        self.assertIn("accessibilityIsIgnored", self.layers)
        self.assertIn("SetCanProcessEventsWithinSubtree(false)", self.view)

    def test_parts_have_soft_borders_instead_of_hard_cuts(self) -> None:
        self.assertIn("PartWeights(", self.geometry)
        self.assertIn("SmoothStep(", self.geometry)
        self.assertNotIn("SkClipOp::kDifference", self.view)
        self.assertNotIn("ClipRect(", self.view)

    def test_drawing_keeps_theme_colour_mask(self) -> None:
        self.assertIn("CreateColorMask", self.view)
        self.assertNotIn("SK_ColorWHITE", self.view)
        self.assertIn("visual_style::kMutedText", self.view)
        self.assertIn("visual_style::kChromeSurface", self.view)

    def test_scene_values_mirror_design_d(self) -> None:
        d, g = self.scene_d, self.geometry
        self.assertEqual(floats(re.search(r"const PERIOD = ([\d.]+)", d)[1]),
                         floats(re.search(r"kSwellPeriod = ([\d.]+)", g)[1]))
        swell = re.search(r"moving = makeSwell\(\{(.*?)\}\)", d)[1]
        self.assertEqual(floats(re.search(r"amps: \[(.*?)\]", swell)[1]),
                         floats(re.search(r"kSwellAmplitudes = \{(.*?)\}", g)[1]))
        self.assertEqual(floats(re.search(r"const ROWS = \[(.*?)\]", d)[1]),
                         floats(re.search(r"kSwellRows = \{(.*?)\}", g)[1]))
        self.assertIn(f"kSwellLength = {int(floats(re.search(r'length: ([\d.]+)', swell)[1])[0])}", g)
        self.assertIn(f"kSwellSway = {int(floats(re.search(r'sway: ([\d.]+)', swell)[1])[0])}", g)
        moon = floats(re.search(r"const MOON = \{(.*?)\}", d)[1])
        self.assertEqual(moon[:2], floats(re.search(r"kMoonCenter\{(.*?)\}", g)[1]))
        # The moon is the night palette's body (22 Nov).
        self.assertIn(f".body_radius = {moon[2]:.1f}f", g)
        sky = floats(re.search(r"SKY = (\d+)", self.template)[1])[0]
        self.assertIn(f"kStageSky = {sky:.1f}f", g)
        self.assertIn("sail::kStageSky", self.view)
        ride = dict(re.findall(r"(\w+): ([\d.]+)", re.search(r"const RIDE = \{(.*?)\}", d)[1]))
        # Design D's rhythm stays; the user asked on 22 Nov for a boat that
        # heaves, heels, rolls and drifts more, so those swings exceed it.
        for name, constant, livelier in (
                ("heave", "kBoatHeave", True), ("lean", "kBoatLean", True),
                ("wind", "kWindRoll", True), ("windPeriod", "kWindPeriod", False),
                ("drift", "kBoatDrift", True), ("driftPeriod", "kBoatDriftPeriod", False)):
            native = floats(re.search(rf"{constant} = ([\d.]+)", g)[1])[0]
            if livelier:
                self.assertGreater(native, float(ride[name]), name)
            else:
                self.assertEqual(float(ride[name]), native, name)
        for theme, palette in (("dark", "kDarkPalette"), ("light", "kLightPalette")):
            block = re.search(rf"{theme}: \{{ light: (.*?)\}},", d, re.S)[1]
            native = re.search(rf"{palette}\{{(.*?)\}};", g, re.S)[1].lower()
            for colour in re.findall(r'"#([0-9a-f]{6})"', block):
                if colour == "5b5e64":  # the ink, taken from the theme
                    continue
                self.assertIn(f"0x{colour}", native, (theme, colour))
            alpha = re.search(rf"{theme}: \{{ surface: \"#\w+\", ink: \"#\w+\", alpha: ([\d.]+)",
                              self.template)[1]
            self.assertAlmostEqual(floats(native)[0], float(alpha), msg=theme)

    def test_glints_sit_where_the_template_puts_them(self) -> None:
        template = re.findall(r"\[(\d+),(\d+),([01])\]",
                              re.search(r"const GLINTS = \[(.*?)\];", self.template, re.S)[1])
        native = re.findall(r"\{(\d+), (\d+), ([01])\}",
                            re.search(r"kGlintSpots\[\] = \{(.*?)\};", self.geometry, re.S)[1])
        self.assertEqual(len(template), 70)
        self.assertEqual(template, native)

    def test_build_and_concept_are_wired(self) -> None:
        build = APPEARANCE_BUILD.read_text(encoding="utf-8")
        self.assertIn('source_set("ambient_motion")', build)
        self.assertIn('"ambient_motion_policy_unittest.cc"', build)
        empty_state = EMPTY_STATE_BUILD.read_text(encoding="utf-8")
        self.assertIn("//ahoi/browser/ui/appearance:ambient_motion", empty_state)
        for source in sorted(EMPTY_STATE.glob("sail_scene_*")):
            self.assertIn(f'"{source.name}"', empty_state)
        self.assertTrue(CONCEPT.is_file())
        self.assertIn("CutDrawing(", RASTER.read_text(encoding="utf-8"))


if __name__ == "__main__":
    unittest.main()
