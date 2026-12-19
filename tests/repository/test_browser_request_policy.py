"""The Google request policy must be fail-closed and never touch page traffic.

The policy lives in the network service, so a request is refused before a
socket is opened. This test binds the parts that must agree: the exception
table (pairs of purpose and host) and family list in the policy source, the
gate, the redirect check and the WebSocket check in the service, and the
series entries that put them into a build. Behaviour is proven by the C++ test
binary `ahoi_google_request_policy_unittest`.
"""

import pathlib
import re
import unittest


ROOT = pathlib.Path(__file__).resolve().parents[2]
PATCH_ROOT = ROOT / "patches/chromium"
SERIES = [
    line.strip()
    for line in (PATCH_ROOT / "series").read_text(encoding="utf-8").splitlines()
    if line.strip() and not line.strip().startswith("#")
]
PATCH = "0110-ahoi-browser-request-policy.patch"
PURPOSE_PATCH = "0130-ahoi-request-policy-purpose-and-websocket.patch"
POLICY = ROOT / "overlay/chromium/src/services/network/ahoi_google_request_policy.cc"
POLICY_TEST = (
    ROOT / "overlay/chromium/src/services/network/ahoi_google_request_policy_unittest.cc"
)
JOURNEY = ROOT / "tools/desktop_e2e/browser_request_policy_journey.mjs"
# Every exception is a pair of request purpose (traffic annotation id) and
# host; the flag marks the pairs that may follow the gvt1.com CDN redirect.
EXCEPTIONS = {
    ("update_client", "update.googleapis.com", False),
    ("update_client", "edgedl.me.gvt1.com", True),
    ("update_client", "redirector.gvt1.com", True),
    ("update_client", "clients2.google.com", False),
    ("update_client", "clients2.googleusercontent.com", False),
    ("extension_manifest_fetcher", "clients2.google.com", False),
    ("extension_crx_fetcher", "clients2.google.com", False),
    ("extension_crx_fetcher", "clients2.googleusercontent.com", False),
    ("ahoi_control_webstore_install", "clients2.google.com", False),
    ("ahoi_control_webstore_install", "clients2.googleusercontent.com", False),
    ("safe_browsing_v4_update", "safebrowsing.googleapis.com", False),
    ("safe_browsing_v4_get_hash", "safebrowsing.googleapis.com", False),
    ("safe_browsing_v5_update", "safebrowsing.googleapis.com", False),
    ("safe_browsing_v5_get_hash", "safebrowsing.googleapis.com", False),
    ("safe_browsing_extended_reporting", "safebrowsing.google.com", False),
    ("safe_browsing_realtime_url_lookup", "safebrowsing.google.com", False),
    ("safe_browsing_feedback", "safebrowsing.google.com", False),
    ("safe_browsing_extension_telemetry", "safebrowsing.google.com", False),
    ("client_download_request_desktop", "sb-ssl.google.com", False),
    ("safe_browsing_client_side_phishing_detector", "sb-ssl.google.com", False),
    ("password_protection_request", "sb-ssl.google.com", False),
    ("safe_browsing_incident", "sb-ssl.google.com", False),
    ("spellcheck_hunspell_dictionary", "redirector.gvt1.com", True),
}
# The hosts the pairs may reach; no other Google host is reachable.
REVIEWED_HOSTS = {
    "clients2.google.com",
    "clients2.googleusercontent.com",
    "edgedl.me.gvt1.com",
    "redirector.gvt1.com",
    "safebrowsing.googleapis.com",
    "safebrowsing.google.com",
    "sb-ssl.google.com",
    "update.googleapis.com",
}
BLOCKED_FAMILIES = {
    "doubleclick.net",
    "ggpht.com",
    "goog",
    "google",
    "google-analytics.com",
    "google.com",
    "googleadservices.com",
    "googleapis.com",
    "googlesyndication.com",
    "googletagmanager.com",
    "googletagservices.com",
    "googleusercontent.com",
    "googlezip.net",
    "googlevideo.com",
    "gstatic.com",
    "gvt1.com",
    "gvt2.com",
    "gvt3.com",
    "withgoogle.com",
    "youtube.com",
    "ytimg.com",
}


def entries(block_name):
    text = POLICY.read_text(encoding="utf-8")
    block = text[text.index(f"{block_name}[]"):]
    block = block[: block.index("};")]
    return {
        entry.strip().strip('",')
        for entry in block.splitlines()
        if entry.strip().startswith('"')
    }


EXCEPTION_ENTRY = re.compile(
    r'\{"([a-z0-9_]+)",\s*"([a-z0-9.-]+)",\s*(true|false)\},'
)


def exceptions():
    text = POLICY.read_text(encoding="utf-8")
    block = text[text.index("kExceptions[] = {") + len("kExceptions[] = {"):]
    block = block[: block.index("};")]
    code = "\n".join(
        line for line in block.splitlines() if not line.strip().startswith("//")
    )
    pairs = {
        (purpose, host, flag == "true")
        for purpose, host, flag in EXCEPTION_ENTRY.findall(code)
    }
    # Nothing else may stand in the table: no host-only entry.
    rest = EXCEPTION_ENTRY.sub("", code)
    if rest.strip():
        raise AssertionError(f"exception table holds a non-pair entry: {rest.strip()!r}")
    return pairs


class BrowserRequestPolicyTest(unittest.TestCase):
    def test_patch_is_in_the_series(self):
        self.assertIn(PATCH, SERIES)
        self.assertIn(PURPOSE_PATCH, SERIES)
        self.assertGreater(SERIES.index(PURPOSE_PATCH), SERIES.index(PATCH))

    def test_exceptions_are_exactly_the_reviewed_pairs(self):
        # #60 criterion 2: every exception names purpose and host; there is
        # no host-only list any more.
        self.assertEqual(exceptions(), EXCEPTIONS)
        self.assertEqual({host for _, host, _ in EXCEPTIONS}, REVIEWED_HOSTS)
        text = POLICY.read_text(encoding="utf-8")
        self.assertNotIn("kKeepList", text)
        self.assertNotIn("IsKeepListed", text)
        self.assertIn("entry.purpose_hash == traffic_annotation_hash", text)
        self.assertIn("purpose_hash(PurposeHash(purpose_id))", text)
        header = (POLICY.parent / "ahoi_google_request_policy.h").read_text(
            encoding="utf-8"
        )
        self.assertIn("% 138003713u", header)
        unit = POLICY_TEST.read_text(encoding="utf-8")
        self.assertIn("ExceptionsArePairsOfPurposeAndHost", unit)
        self.assertIn("BranchedCompletionIsThePurpose", unit)
        self.assertIn("kUpstreamCallers", unit)
        self.assertIn("PurposeHashIsTheAnnotationHash", unit)

    def test_google_families_cover_the_review_findings(self):
        self.assertEqual(entries("kGoogleDomains"), BLOCKED_FAMILIES)

    def test_navigation_and_page_traffic_are_never_matched(self):
        text = POLICY.read_text(encoding="utf-8")
        # A navigation has no initiator; blocking on that alone would break a
        # typed URL, reload and history navigation.
        self.assertIn("RequestMode::kNavigate", text)
        self.assertIn("RequestDestination::kDocument", text)
        self.assertIn("initiator.has_value()", text)
        # An opaque initiator is page traffic (sandboxed frame, data: page) and
        # must stay allowed; a chrome:// or extension initiator must not.
        self.assertIn("initiator->opaque()", text)
        self.assertIn("IsWebPageInitiator", text)

    def test_hosts_are_normalised_before_matching(self):
        text = POLICY.read_text(encoding="utf-8")
        self.assertIn("NormalizeHost", text)
        self.assertIn("ToLowerASCII", text)

    def test_redirects_are_checked_too(self):
        patch = (PATCH_ROOT / PATCH).read_text(encoding="utf-8")
        self.assertIn("void URLLoader::OnReceivedRedirect", patch)
        self.assertIn("ahoi::ShouldBlockRedirect(url_request_->url()", patch)
        self.assertIn("CancelWithError(net::ERR_BLOCKED_BY_CLIENT)", patch)
        # 0130 hands the request's purpose to the redirect decision.
        purpose = (PATCH_ROOT / PURPOSE_PATCH).read_text(encoding="utf-8")
        self.assertIn(
            "+          url_request_->traffic_annotation().unique_id_hash_code)) {",
            purpose,
        )

    def test_keep_listed_redirects_stay_narrow(self):
        text = POLICY.read_text(encoding="utf-8")
        redirect = text[text.index("bool ShouldBlockRedirect("):]
        redirect = redirect[: redirect.index("\n}\n")]
        self.assertIn("exception->cdn_redirect", redirect)
        self.assertIn('"gvt1.com"', redirect)
        # the wide family jump is gone
        self.assertNotIn("IsKeepListFamily", text)
        self.assertNotIn("KeepListFamilyForHost", text)
        unit = POLICY_TEST.read_text(encoding="utf-8")
        self.assertIn("KeepListedRedirectTargetsAreAllowed", unit)
        self.assertIn("RedirectKeepsThePurpose", unit)
        self.assertIn("RedirectIntoAnotherFamilyStaysBlocked", unit)
        self.assertIn("RedirectFromUnreviewedHostStaysBlocked", unit)
        self.assertIn("LookalikeGvt1HostsAreNotGvt1", unit)

    def test_devtools_is_not_user_page_traffic(self):
        unit = POLICY_TEST.read_text(encoding="utf-8")
        self.assertIn('AddStandardScheme("devtools"', unit)
        self.assertIn("devtools://devtools/", unit)
        self.assertIn("DevTools is browser UI", unit)

    def test_extension_initiators_are_user_traffic(self):
        text = POLICY.read_text(encoding="utf-8")
        self.assertIn('scheme == "chrome-extension"', text)
        unit = POLICY_TEST.read_text(encoding="utf-8")
        self.assertIn("RealOriginsDecideWhetherTrafficIsUserTraffic", unit)
        self.assertIn("ScopedSchemeRegistryForTests", unit)

    def test_web_store_download_host_is_the_only_family_exception(self):
        unit = POLICY_TEST.read_text(encoding="utf-8")
        self.assertIn("WebStoreExtensionDownloadHostIsAllowed", unit)
        self.assertIn("AdditionalGoogleTopLevelDomainsAreBlocked", unit)
        self.assertIn("clients2.googleusercontent.com", POLICY.read_text(encoding="utf-8"))

    def test_browser_ui_initiators_are_not_page_traffic(self):
        text = POLICY.read_text(encoding="utf-8")
        self.assertIn("IsWebPageInitiator", text)
        self.assertIn("IsWebPageScheme", text)
        self.assertIn("chrome-untrusted", text)
        unit = POLICY_TEST.read_text(encoding="utf-8")
        self.assertIn("RealOriginsDecideWhetherTrafficIsUserTraffic", unit)

    def test_gate_and_test_target_are_wired(self):
        patch = (PATCH_ROOT / PATCH).read_text(encoding="utf-8")
        self.assertIn("ahoi::ShouldBlockBrowserRequest(", patch)
        self.assertIn(
            "resource_request, traffic_annotation.unique_id_hash_code)", patch
        )
        self.assertIn("net::ERR_BLOCKED_BY_CLIENT", patch)
        self.assertIn('+    "ahoi_google_request_policy.cc",', patch)
        self.assertIn('+    "ahoi_google_request_policy.h",', patch)
        self.assertIn('+test("ahoi_google_request_policy_unittest") {', patch)
        self.assertIn('+    "//testing/gtest:gtest_main",', patch)

    def test_command_bar_web_suggest_is_the_only_feature_exception(self):
        text = POLICY.read_text(encoding="utf-8")
        exception = text[text.index("bool IsCommandBarWebSuggestRequest("):]
        exception = exception[: exception.index("\n}\n")]
        for needle in (
            'ComputeAnnotationHash("ahoi_command_bar_web_suggest")',
            "!request.request_initiator.has_value()",
            "net::HttpRequestHeaders::kGetMethod",
            "CredentialsMode::kOmit",
            "RedirectMode::kError",
            "url::kHttpsScheme",
            "EffectiveIntPort() == 443",
            '== "www.google.com"',
            'url.path() == "/complete/search"',
        ):
            self.assertIn(needle, exception)
        # The keep-list itself does not grow: the exception is by request.
        self.assertNotIn("www.google.com", {host for _, host, _ in exceptions()})
        fetcher = (
            ROOT
            / "overlay/chromium/src/ahoi/browser/command_bar/"
            "command_bar_web_suggest_fetcher.cc"
        ).read_text(encoding="utf-8")
        self.assertIn('DefineNetworkTrafficAnnotation("ahoi_command_bar_web_suggest"', fetcher)
        self.assertIn("CredentialsMode::kOmit", fetcher)
        self.assertIn("RedirectMode::kError", fetcher)
        self.assertIn("prefs::kSearchSuggestEnabled", fetcher)
        unit = POLICY_TEST.read_text(encoding="utf-8")
        self.assertIn("CommandBarWebSuggestRequestIsAllowed", unit)
        self.assertIn("CommandBarWebSuggestExceptionIsNarrow", unit)

    def test_websocket_handshakes_are_gated(self):
        # #60 criterion 1: a browser handshake to a Google host without an
        # exception ends with ERR_BLOCKED_BY_CLIENT; a page's handshake works.
        patch = (PATCH_ROOT / PURPOSE_PATCH).read_text(encoding="utf-8")
        self.assertIn("+++ b/services/network/websocket_factory.cc", patch)
        self.assertIn(
            "+  if (ahoi::ShouldBlockWebSocket(process_id.is_browser(), origin, url,",
            patch,
        )
        self.assertIn("+                                 traffic_annotation.unique_id_hash_code)) {", patch)
        self.assertIn("+        net::ERR_BLOCKED_BY_CLIENT, -1);", patch)
        text = POLICY.read_text(encoding="utf-8")
        websocket = text[text.index("bool ShouldBlockWebSocket("):]
        websocket = websocket[: websocket.index("\n}\n")]
        self.assertIn("!from_browser_process && IsWebPageInitiator(origin)", websocket)
        self.assertIn("SchemeIsWSOrWSS()", websocket)
        self.assertIn("IsPurposeHostException(traffic_annotation_hash, host)", websocket)
        unit = POLICY_TEST.read_text(encoding="utf-8")
        for name in (
            "BrowserWebSocketsToGoogleAreBlocked",
            "PageWebSocketsAreUntouched",
            "BrowserUiWebSocketsAreJudged",
            "PhonePasskeyTunnelStaysReachable",
        ):
            self.assertIn(name, unit)
        # criterion 4: the caBLE tunnel hosts stay outside the Google families
        self.assertIn("cable.ua5v.com", unit)
        self.assertIn("cable.auth.com", unit)

    def test_milestone_roll_compares_annotations(self):
        # #60 criterion 5
        updates = (ROOT / "docs/UPDATES.md").read_text(encoding="utf-8")
        self.assertIn("tools/traffic_annotation/summary/annotations.xml", updates)
        self.assertIn("kExceptions", updates)
        # which id arrives depends on how the caller completes a partial one
        self.assertIn('type="partial"', updates)
        self.assertIn('type="completing"', updates)
        self.assertIn("BranchedCompleteNetworkTrafficAnnotation", updates)
        self.assertIn("Milestone-Roll", updates)

    def test_unit_test_covers_the_review_cases(self):
        text = POLICY_TEST.read_text(encoding="utf-8")
        for needle in (
            "NavigationsAreNeverBlocked",
            "DocumentLoadsWithoutInitiatorAreNeverBlocked",
            "PageTrafficWithOpaqueInitiatorIsUntouched",
            "TrailingDotAndCaseCannotBypassThePolicy",
            "SecurityAndComfortServicesStayReachable",
            "RedirectTargetIsEvaluatedWithTheSameRule",
            "LookalikeHostsAreNotGoogle",
        ):
            self.assertIn(needle, text)

    def test_named_limits_are_documented(self):
        text = POLICY.read_text(encoding="utf-8")
        for limit in ("WebSocket", "socket"):
            self.assertIn(limit, text)
        # WebSockets are covered now; raw sockets stay the named limit.
        limits = text[text.index("// Named limits"): text.index("namespace ahoi {")]
        self.assertIn("raw TCP/UDP sockets", limits)
        self.assertNotIn("are not gated here", limits)
        readme = (PATCH_ROOT / "README.md").read_text(encoding="utf-8")
        self.assertTrue("WebSocket" in readme, "ledger must name the WebSocket limit")
        self.assertTrue("Named limit" in readme, "ledger must mark the limit as such")

    def test_building_documents_the_gate_and_its_limit(self):
        building = (ROOT / "docs/BUILDING.md").read_text(encoding="utf-8")
        self.assertIn("Google request policy and its named limits", building)
        self.assertIn("WebSocket handshakes", building)
        self.assertIn("socket factory", building)
        self.assertIn("chrome-untrusted", building)

    def test_navigation_journey_exists(self):
        text = JOURNEY.read_text(encoding="utf-8")
        for scenario in (
            "typed-navigation",
            "reload",
            "history-back",
            "google-search",
            "sandboxed-iframe",
        ):
            self.assertIn(scenario, text)
        # A real run must use a throwaway profile, never the real one, and must
        # clean it up (including killing a browser left by a crashed run).
        self.assertIn("--user-data-dir=", text)
        self.assertIn("cleanupTestProfile", text)
        helper = (ROOT / "tools/desktop_e2e/test_profile.mjs").read_text(encoding="utf-8")
        self.assertIn("mkdtempSync", helper)
        self.assertIn("pkill", helper)
        for name in (
            "browser_request_policy_journey.mjs",
            "keep_list_redirect_journey.mjs",
            "extension_download_journey.mjs",
        ):
            with self.subTest(journey=name):
                journey = (ROOT / "tools/desktop_e2e" / name).read_text(encoding="utf-8")
                self.assertIn("cleanupTestProfile(profile)", journey)
                self.assertIn("createTestProfile(", journey)


if __name__ == "__main__":
    unittest.main()
