import pathlib
import re
import unittest

from integration_seam_family import family_text


ROOT = pathlib.Path(__file__).resolve().parents[2]
AHOI = ROOT / "overlay/chromium/src/ahoi/browser"


def text(path: pathlib.Path) -> str:
    return path.read_text(encoding="utf-8")


class WorkspaceSwipeTransitionContractTest(unittest.TestCase):
    def test_transition_is_built_into_the_production_sidebar(self):
        build = text(AHOI / "ui/sidebar/BUILD.gn")

        self.assertIn('"workspace_transition_animator.cc"', build)
        self.assertIn('"workspace_transition_animator.h"', build)
        self.assertIn('"workspace_transition_animator_unittest.cc"', build)
        self.assertLess(
            build.index('source_set("sidebar_presentation")'),
            build.index('"workspace_transition_animator.cc"'),
        )
        self.assertLess(
            build.index('"workspace_transition_animator.cc"'),
            build.index('source_set("browser_sidebar")'),
        )

    def test_successful_relative_switch_animates_real_chrome_and_contents(self):
        host = text(
            AHOI
            / "ui/sidebar/browser_sidebar_host_workspace_transition.cc"
        )

        activation_start = host.index(
            "bool BrowserSidebarHostView::ActivateRelativeWorkspaceWithTransition"
        )
        activation_end = host.index(
            "void BrowserSidebarHostView::StartWorkspaceTransition"
        )
        activation = host[activation_start:activation_end]
        self.assertIn("CancelWorkspaceTransition();", activation)
        self.assertIn("ActivateRelativeWorkspaceForWindow", activation)
        self.assertIn("previous_workspace != activated_workspace", activation)
        # b045dbf fades page contents only when the active WebContents
        # actually changed; 84a3405 migrated to the M153 BrowserView lookup.
        start_call = (
            "StartWorkspaceTransition(delta, previous_contents != activated_contents);"
        )
        self.assertIn(start_call, activation)
        self.assertLess(
            activation.index("ActivateRelativeWorkspaceForWindow"),
            activation.index(start_call),
        )
        self.assertIn(
            "BrowserView::GetBrowserViewForBrowser(browser_.get())\n"
            "          ->contents_container()",
            host,
        )
        self.assertIn(
            "sidebar_contents->layer(), contents ? contents->layer() : nullptr",
            host,
        )

    def test_gesture_entry_point_preserves_truthful_activation_source(self):
        public_header = text(AHOI / "ui/sidebar/browser_sidebar_host.h")
        adapter = text(AHOI / "ui/sidebar/browser_sidebar_host.cc")
        host = text(
            AHOI
            / "ui/sidebar/browser_sidebar_host_workspace_transition.cc"
        )

        self.assertIn(
            "ActivateRelativeBrowserWorkspaceByGesture", public_header
        )
        self.assertIn(
            "host->ActivateRelativeWorkspaceByGesture(delta)", adapter
        )
        self.assertIn("WorkspaceActivationSource::kGesture", host)
        self.assertIn("WorkspaceActivationSource::kKeyboard", host)
        self.assertIn(
            "ActivateRelativeWorkspaceForWindow(browser_, delta,\n"
            "                                                          source)",
            host,
        )

    def test_browser_view_routes_gesture_and_keyboard_to_distinct_entries(self):
        patch = family_text()

        self.assertEqual(
            1, patch.count("ActivateRelativeBrowserWorkspaceByGesture(")
        )
        self.assertEqual(
            1, patch.count("ActivateRelativeBrowserWorkspace(")
        )
        self.assertRegex(
            patch,
            re.compile(
                r"make_unique<ahoi::WorkspaceSwipeEventHandler>"
                r"[\s\S]{0,800}ActivateRelativeBrowserWorkspaceByGesture\(",
            ),
        )
        self.assertRegex(
            patch,
            re.compile(
                r"is_ahoi_relative_workspace_shortcut"
                r"[\s\S]{0,500}ActivateRelativeBrowserWorkspace\(",
            ),
        )

    def test_animation_is_interruptible_and_reduced_motion_finishes_stable(self):
        animator_header = text(
            AHOI / "ui/sidebar/workspace_transition_animator.h"
        )
        animator = text(
            AHOI / "ui/sidebar/workspace_transition_animator.cc"
        )
        animator_test = text(
            AHOI / "ui/sidebar/workspace_transition_animator_unittest.cc"
        )
        appearance = text(
            AHOI / "ui/sidebar/browser_sidebar_host_media.cc"
        )

        self.assertIn("Cancel();", animator)
        # fe0afa4 deliberately replaced AbortAllAnimations() and the
        # identity/opaque reset: Cancel() stops only the owned property and
        # restores the captured resting state, preserving unrelated layer
        # animations. Reduce Motion is an explicit opacity-only fade.
        self.assertNotIn("AbortAllAnimations()", animator)
        for marker in (
            "StopAnimatingProperty(",
            "sidebar_layer_->SetOpacity(sidebar_resting_opacity_);",
            "sidebar_layer_->SetTransform(sidebar_resting_transform_);",
            "contents_layer_->SetOpacity(contents_resting_opacity_);",
            "sidebar_fades_ = reduced_motion;",
            "(!reduced_motion && !gfx::Animation::ShouldRenderRichAnimation())",
            "? visual_style::kModalFadeInDuration",
        ):
            self.assertIn(marker, animator)
        for test_name in (
            "CancelNormalizesBothCommittedSurfaces",
            "ReducedMotionFadesWithoutSpatialMotion",
            "CancelPreservesUnownedPropertiesAndAnimations",
        ):
            self.assertIn(test_name, animator_test)
        self.assertIn("base::WeakPtr<ui::Layer>", animator_header)
        self.assertNotIn("raw_ptr<ui::Layer>", animator_header)
        self.assertIn("sidebar_layer->AsWeakPtr()", animator)
        self.assertIn("contents_layer->AsWeakPtr()", animator)
        self.assertIn(
            "DestroyedSurfaceIsIgnoredWhenTransitionIsCancelled",
            animator_test,
        )
        self.assertIn("reduced_motion_ = policy.reduced_motion", appearance)
        self.assertIn("CancelWorkspaceTransition();", appearance)


if __name__ == "__main__":
    unittest.main()
