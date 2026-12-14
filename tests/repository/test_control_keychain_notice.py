"""The settings page tells the person when the keychain refuses a token (N-11)."""

import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
SRC = ROOT / "overlay/chromium/src"
HANDLER = SRC / "ahoi/browser/ui/settings/ahoi_settings_control.cc"
PAGE = SRC / "chrome/browser/resources/settings/ahoi_page"


class ControlKeychainNoticeTest(unittest.TestCase):
    def setUp(self):
        self.handler = HANDLER.read_text()

    def test_every_token_of_the_page_reports_its_keychain_write(self):
        self.assertEqual(2, self.handler.count("control::CreateControlToken("))
        self.assertEqual(2, self.handler.count(
            "base::BindOnce(&AhoiSettingsHandler::OnControlTokenStored,"))

    def test_the_token_is_minted_before_the_switch_starts_the_endpoint(self):
        body = self.handler[
            self.handler.index("void AhoiSettingsHandler::HandleSetControlEnabled"):
        ]
        self.assertLess(body.index("control::CreateControlToken("),
                        body.index("control::SetControlEnabled(*prefs, true)"))

    def test_the_page_shows_the_failure_next_to_the_token(self):
        self.assertIn('status.Set("error", KeychainFailureText());', self.handler)
        self.assertIn("this.controlTokenError_ = status.error;",
                      (PAGE / "ahoi_control.ts").read_text())
        self.assertIn('id="ahoiControlTokenError"',
                      (PAGE / "ahoi_control.html.ts").read_text())


if __name__ == "__main__":
    unittest.main()
