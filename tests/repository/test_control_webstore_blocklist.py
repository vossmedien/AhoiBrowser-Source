"""Contract for the blocklist gate on prompt-free Web Store installs.

Review finding of 31.10.2026: `InstallWebstoreExtensionSilently` set
`allow_silent_install(true)`, so `CrxInstaller` no longer refused a blocklisted
package. It installed the package with `kInstallFlagIsBlocklistedForMalware` and
left quarantining to the extension service, while the control surface reported
`kBlocklisted` after the package had already been unpacked and registered.

These tests pin the fix as text; a Chromium checkout and browser are not
required. The blocklist answer is asynchronous in this checkout
(`Blocklist::IsBlocklisted`), so the contract is: the installer is only created
and started from the blocklist callback, and the callback refuses anything but
`NOT_BLOCKLISTED` with `kBlocklisted` before `InstallCrxFile`.
"""

import pathlib
import unittest


ROOT = pathlib.Path(__file__).resolve().parents[2]
SOURCE = (ROOT / "overlay/chromium/src/ahoi/browser/extensions/"
                 "webstore_silent_installer.cc")
HEADER = (ROOT / "overlay/chromium/src/ahoi/browser/extensions/"
                 "webstore_silent_installer.h")


def _member_body(source, signature):
    start = source.find(signature)
    if start < 0:
        raise AssertionError(f"missing member function: {signature}")
    body = source[start:]
    end = body.find("\n  }\n")
    if end < 0:
        raise AssertionError(f"unterminated member function: {signature}")
    return body[:end]


class WebstoreBlocklistGateTest(unittest.TestCase):
    def setUp(self):
        self.source = SOURCE.read_text(encoding="utf-8")
        self.header = HEADER.read_text(encoding="utf-8")

    def test_blocklist_is_asked_before_the_installer_exists(self):
        body = _member_body(
            self.source, "void OnDownloaded(base::FilePath path) {")
        # The real Chromium API in this checkout, reached the way CrxInstaller
        # itself reaches it.
        self.assertIn(
            "::extensions::ExtensionsBrowserClient::Get()->GetBlocklist(",
            body)
        self.assertIn("blocklist->IsBlocklisted(", body)
        self.assertIn("&WebstoreSilentInstall::OnBlocklistState", body)
        # Nothing may be unpacked before the answer arrives.
        self.assertNotIn("installer_->InstallCrxFile(", body)
        self.assertNotIn("CrxInstaller::CreateSilent", body)
        self.assertLess(
            self.source.index("blocklist->IsBlocklisted("),
            self.source.index("installer_->InstallCrxFile("),
            "the blocklist must be asked before the install starts")

    def test_blocklisted_answer_refuses_before_the_install_starts(self):
        body = _member_body(self.source, "void OnBlocklistState(")
        self.assertIn("installer_->InstallCrxFile(", body)
        gate = body[:body.index("installer_->InstallCrxFile(")]
        self.assertIn("state != ::extensions::NOT_BLOCKLISTED", gate)
        self.assertIn("WebstoreSilentInstallError::kBlocklisted", gate)
        # One install start only, and it sits behind the gate.
        self.assertEqual(1, self.source.count("installer_->InstallCrxFile("))

    def test_the_headers_declare_the_used_api(self):
        for include in (
                '#include "extensions/browser/blocklist.h"',
                '#include "extensions/browser/blocklist_state.h"',
                '#include "extensions/browser/extensions_browser_client.h"'):
            self.assertIn(include, self.source)
        self.assertIn("kBlocklisted,", self.header)

    def test_post_install_quarantine_check_stays(self):
        body = _member_body(self.source, "void OnInstalled(")
        self.assertIn("blocklisted_extensions().Contains(extension_id_)", body)
        self.assertIn("WebstoreSilentInstallError::kBlocklisted", body)
        self.assertLess(
            self.source.index("installer_->InstallCrxFile("),
            self.source.index("blocklisted_extensions().Contains("),
            "the registry check stays as defence in depth after the install")


if __name__ == "__main__":
    unittest.main()
