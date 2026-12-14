"""The Arc sidebar mirror has to start with the profile, not with Settings."""

from __future__ import annotations

import re
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
ARC = ROOT / "overlay/chromium/src/ahoi/browser/importer/arc"


class ArcSidebarMirrorStartContractTests(unittest.TestCase):
    def test_service_exists_without_a_settings_visit(self) -> None:
        # The constructor starts the mirror timer, so a lazily created service
        # leaves an enabled mirror idle until someone opens the Arc page.
        service = (ARC / "arc_import_service.cc").read_text(encoding="utf-8")
        self.assertRegex(
            service,
            re.compile(
                r"ArcImportService::ArcImportService\(.*?kArcSidebarMirrorEnabledPref"
                r"\)\) \{\s*StartSidebarMirror\(\);",
                re.DOTALL,
            ),
        )
        factory = (ARC / "arc_import_service_factory.cc").read_text(encoding="utf-8")
        self.assertRegex(
            factory,
            re.compile(
                r"ArcImportServiceFactory::ServiceIsCreatedWithBrowserContext\(\) "
                r"const \{\s*return true;\s*\}"
            ),
        )


    def test_failed_discovery_waits_before_the_next_one(self) -> None:
        # With the service running from startup, a failing discovery would
        # otherwise repeat the signature check on every two-second tick.
        mirror = (ARC / "arc_import_service_mirror.cc").read_text(encoding="utf-8")
        self.assertRegex(
            mirror,
            re.compile(
                r"status != ArcImportStatus::kOk\) \{\s*"
                r"sidebar_mirror_retry_at_ =\s*base::TimeTicks::Now\(\) \+ "
                r"kSidebarMirrorRetryInterval;"
            ),
        )
        self.assertRegex(
            mirror,
            re.compile(
                r"if \(base::TimeTicks::Now\(\) >= sidebar_mirror_retry_at_\) \{\s*"
                r"BeginSidebarMirrorDiscovery"
            ),
        )
        self.assertIn("TaskShutdownBehavior::CONTINUE_ON_SHUTDOWN", mirror)


if __name__ == "__main__":
    unittest.main()
