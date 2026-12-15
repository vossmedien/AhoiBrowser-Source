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

    def test_prepared_import_pauses_the_mirror_and_the_hint_names_the_way_out(
        self,
    ) -> None:
        # A prepared journal keeps the mirror from rewriting rows a manual
        # recovery still has to compare, so it must stay paused (#133). The
        # Settings hint has to name the way out instead of a bare "needs recovery".
        service = (ARC / "arc_import_service.cc").read_text(encoding="utf-8")
        self.assertRegex(
            service,
            re.compile(
                r"ArcImportService::DiscoverImportForMirror\(.*?"
                r"ArcImportJournalState::kPrepared\) \{\s*"
                r"result\.status = ArcImportStatus::kRecoveryRequired;",
                re.DOTALL,
            ),
        )
        copy = (
            ROOT
            / "overlay/chromium/src/chrome/browser/resources/settings/people_page"
            / "ahoi_arc_import_copy.ts"
        ).read_text(encoding="utf-8")
        recovery = re.search(r"ahoiArcMirrorRecovery: \{(.*?)\},", copy, re.DOTALL)
        self.assertIsNotNone(recovery)
        self.assertIn("Arc-Daten suchen", recovery.group(1))
        self.assertIn("Find Arc data", recovery.group(1))


if __name__ == "__main__":
    unittest.main()
