import pathlib
import re
import unittest

from integration_seam_family import family_text


ROOT = pathlib.Path(__file__).resolve().parents[2]
DEVELOPER_UI = (
    ROOT / "overlay/chromium/src/ahoi/browser/ui/developer_toolkit"
)
PRIVACY_UI = ROOT / "overlay/chromium/src/ahoi/browser/ui/privacy"


def text(path: pathlib.Path) -> str:
    return path.read_text(encoding="utf-8")


def patch_section(payload: str, path: str) -> str:
    match = re.search(
        rf"^diff --git a/{re.escape(path)} b/{re.escape(path)}\n"
        r".*?(?=^diff --git |\Z)",
        payload,
        re.MULTILINE | re.DOTALL,
    )
    return "" if match is None else match.group(0)


class LocationBarBubbleToggleContractTest(unittest.TestCase):
    def test_reusable_button_keeps_required_views_metadata(self):
        header = text(DEVELOPER_UI / "location_bar_bubble_button.h")
        implementation = text(DEVELOPER_UI / "location_bar_bubble_button.cc")

        self.assertIn(
            "METADATA_HEADER(LocationBarBubbleButton, views::ImageButton)",
            header,
        )
        self.assertIn("metadata_impl_macros.h", implementation)
        self.assertIn("BEGIN_METADATA(LocationBarBubbleButton)", implementation)
        self.assertIn("END_METADATA", implementation)

    def test_reusable_button_suppresses_only_the_matching_mouse_release(self):
        implementation = text(DEVELOPER_UI / "location_bar_bubble_button.cc")
        unit_tests = text(
            DEVELOPER_UI / "location_bar_bubble_button_unittest.cc"
        )

        self.assertIn(
            "class LocationBarBubbleButtonTest : public views::ViewsTestBase",
            unit_tests,
        )
        self.assertIn("widget->SetContentsView(std::move(button))", unit_tests)
        self.assertIn(
            "suppress_button_release_ = IsSurfaceShowing();", implementation
        )
        # Non-mouse events stay triggerable; mouse events only while the
        # surface is closed and no release suppression is pending.
        self.assertRegex(
            implementation,
            r"return !event\.IsMouseEvent\(\) \|\|\s*"
            r"\(!IsSurfaceShowing\(\) && !suppress_button_release_\);",
        )
        for scenario in (
            # Renamed in d84d8e3 when the press itself became the close.
            "SecondMousePressClosesExactlyOnceWithoutReleaseReopen",
            "ClosedSurfaceOpensOnMouseRelease",
            "NextMousePressClearsAnEarlierReleaseSuppression",
            "KeyboardAndTouchRemainTriggerableWhileSurfaceIsShowing",
        ):
            self.assertIn(scenario, unit_tests)

    def test_all_location_bar_bubble_actions_use_showing_callbacks(self):
        patch = family_text()
        location_bar = patch_section(
            patch, "chrome/browser/ui/views/location_bar/location_bar_view.cc"
        )
        browser_view = patch_section(
            patch, "chrome/browser/ui/views/frame/browser_view.cc"
        )

        self.assertEqual(
            2,
            location_bar.count(
                "std::make_unique<ahoi::LocationBarBubbleButton>"
            ),
        )
        self.assertIn("IsAhoiPrivacyModeShowing", location_bar)
        self.assertIn(
            "IsAhoiDeveloperToolbarSurfaceShowing", location_bar
        )
        for surface in ("kToolkit", "kCookieManager", "kCacheClear"):
            self.assertIn(
                f"ahoi::DeveloperToolbarSurface::{surface}", location_bar
            )
        self.assertIn(
            "ahoi_developer_toolkit_controller_->IsSurfaceShowing(surface)",
            browser_view,
        )
        self.assertIn(
            "ahoi_privacy_mode_controller_->IsShowing()", browser_view
        )

    def test_controllers_expose_state_and_all_surfaces_toggle(self):
        developer_header = text(
            DEVELOPER_UI / "developer_toolkit_controller.h"
        )
        developer_source = text(
            DEVELOPER_UI / "developer_toolkit_controller.cc"
        )
        privacy_header = text(PRIVACY_UI / "privacy_mode_controller.h")

        self.assertIn(
            "bool IsSurfaceShowing(DeveloperToolbarSurface surface) const;",
            developer_header,
        )
        # A surface whose close is still pending counts as showing, so the
        # next toggle press closes instead of reopening it.
        for widget, pending in (
            ("bubble_widget_", "bubble_close_pending_"),
            ("cookie_manager_widget_", "cookie_manager_close_pending_"),
            ("cache_status_widget_", "cache_status_close_pending_"),
        ):
            self.assertRegex(
                developer_source,
                rf"return {widget} != nullptr \|\|\s*{pending};",
            )
        cache_toggle = developer_source[developer_source.index(
            "bool DeveloperToolkitController::ShowCacheClear"
        ) :]
        cache_toggle = cache_toggle[: cache_toggle.index(
            "const bool start_new_request"
        )]
        self.assertIn("cache_status_widget_->Close();", cache_toggle)
        self.assertNotIn("cache_status_widget_->Activate();", cache_toggle)
        self.assertIn("bool IsShowing() const;", privacy_header)

    def test_developer_toolkit_actions_stay_bound_to_the_opened_pane(self):
        developer_source = text(
            DEVELOPER_UI / "developer_toolkit_controller.cc"
        )

        toggle_guard = developer_source.index("if (bubble_widget_) {")
        active_target_lookup = developer_source.index(
            "content::WebContents* const contents = GetActiveWebContents();",
            toggle_guard,
        )
        self.assertLess(toggle_guard, active_target_lookup)
        self.assertIn("bubble_contents_ = contents->GetWeakPtr();", developer_source)
        self.assertGreaterEqual(
            developer_source.count("GetToolkitWebContents()"), 3
        )
        self.assertIn("ActivateToolkitWebContents();", developer_source)
        self.assertIn(
            "chrome::ExecuteCommand(browser_, IDC_DEV_TOOLS_TOGGLE);",
            developer_source,
        )
        self.assertIn("bubble_contents_.reset();", developer_source)


if __name__ == "__main__":
    unittest.main()
