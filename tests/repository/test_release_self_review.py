"""Release decisions must not survive changed files or missing update evidence."""
import json
import pathlib
import sys
import tempfile
import unittest

ROOT = pathlib.Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / "tools"))

from release import cli, common, crypto, self_review  # noqa: E402


class SelfReview(unittest.TestCase):
    def test_production_key_trust_and_release_evidence_are_separate(self):
        policy = cli._policy()
        gate = json.loads((ROOT / "config/release-evidence.json").read_text())
        self.assertFalse(gate["releasePassEnabled"])
        self.assertEqual([crypto.public_key_id(ROOT / "config/release-manifest.pub")],
                         policy["manifestSigning"]["trustedKeyIds"])
        base = "https://ahoibrowser.vossmedien.de/updates/nightly/"
        disabled = {"feedUrl": "", "artifactBaseUrl": "", "publicEdKey": ""}
        self.assertEqual(policy["updates"]["channels"], {
            "nightly": {"feedUrl": base + "appcast.xml", "artifactBaseUrl": base,
                        "publicEdKey": "A5EV2FlgrWpoXjyscKE1+4rbM/WRGBggJL0iVUXkQBI="},
            "beta": disabled,
            "stable": {"feedUrl": base.replace("nightly", "stable") + "appcast.xml",
                       "artifactBaseUrl": base.replace("nightly", "stable"),
                       "publicEdKey": "Rc4/PO2G/fI4ZCkZbQGbFCnVvhPi8jd7jsuMGyhPRIw="},
        })

    def test_owner_decisions_bind_exact_candidate(self):
        subject = {"sourceSha256": "a" * 64}
        review = self_review.review_template(subject)
        with self.assertRaises(common.ReleaseError):
            self_review.validate_review(review, subject)
        review.update(reviewer="test", reviewedAt="2026-12-16T08:00:00Z", openFindings=[], approved=True)
        for group in review["checks"].values():
            for key in group:
                group[key] = "Recorded decision for " + key
        self.assertEqual(len(self_review.validate_review(review, subject)), 64)
        with self.assertRaisesRegex(common.ReleaseError, "different candidate"):
            self_review.validate_review(review, {"sourceSha256": "b" * 64})
        review["checks"]["trademark-and-branding"]["artwork"] = "TODO"
        with self.assertRaisesRegex(common.ReleaseError, "unresolved"):
            self_review.validate_review(review, subject)

    def test_missing_predecessor_or_changed_artifact_blocks_promotion(self):
        with tempfile.TemporaryDirectory() as temp:
            path = pathlib.Path(temp)
            subject = {"release": {"buildNumber": "7"}, "manifestSha256": "c" * 64}
            feed = path / "appcast.xml"
            feed.write_bytes(b"fixture")
            record = {"manifestSha256": subject["manifestSha256"],
                      "appcastSha256": common.sha256_file(feed), "journeys": {}}
            for case in ("installed", "interrupted", "diskFull", "tampered", "downgrade", "fromBuild6",
                         "foreignChannel", "offline", "relaunch", "fullFallback"):
                evidence = path / case
                common.atomic_write_json(evidence, {
                    "case": case, "status": "PASS", "environment": "installed-macos",
                    "targetBuild": 7, "manifestSha256": subject["manifestSha256"],
                    "appcastSha256": record["appcastSha256"]})
                record["journeys"][case] = {
                    "status": "PASS", "environment": "installed-macos",
                    "file": case, "sha256": common.sha256_file(evidence)}
            common.atomic_write_json(path / "update-journeys.json", record)
            with self.assertRaisesRegex(common.ReleaseError, "fromBuild5"):
                self_review.validate_update_record(path, subject, feed)
            predecessor = path / "fromBuild5"
            report = common.load_json(path / "fromBuild6")
            report.update(case="fromBuild5")
            common.atomic_write_json(predecessor, report)
            record["journeys"]["fromBuild5"] = {
                "file": "fromBuild5", "sha256": common.sha256_file(predecessor),
                "environment": "installed-macos", "status": "PASS"}
            common.atomic_write_json(path / "update-journeys.json", record)
            self_review.validate_update_record(path, subject, feed)
            record["manifestSha256"] = "d" * 64
            common.atomic_write_json(path / "update-journeys.json", record)
            with self.assertRaisesRegex(common.ReleaseError, "wrong candidate"):
                self_review.validate_update_record(path, {**subject, "manifestSha256": "d" * 64}, feed)
            record["manifestSha256"] = subject["manifestSha256"]
            common.atomic_write_json(path / "update-journeys.json", record)
            feed.write_bytes(b"different")
            with self.assertRaisesRegex(common.ReleaseError, "different release"):
                self_review.validate_update_record(path, subject, feed)
