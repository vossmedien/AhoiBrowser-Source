"""Regression contracts for the native review of the control package.

Each test pins one confirmed finding of `codex review --base 5daba684` so the
defect cannot return silently. The C++ sources are parsed as text on purpose; a
Chromium checkout is not required.
"""

import pathlib
import re
import unittest


ROOT = pathlib.Path(__file__).resolve().parents[2]
CONTROL = ROOT / "overlay/chromium/src/ahoi/browser/control"
HANDLERS = CONTROL / "handlers"


def _read(path):
    return path.read_text(encoding="utf-8")


class ControlReviewRegressionTest(unittest.TestCase):
    def test_every_qualified_handler_names_an_existing_namespace(self):
        # P1: the registry bound `page_input_actions::Click` although the
        # handlers live directly in `ahoi::control`, which would not compile.
        registry = _read(CONTROL / "control_registry.cc")
        qualified = set(re.findall(r"&([a-z_]+)::[A-Z]\w*", registry))
        declared = set()
        for header in CONTROL.rglob("*.h"):
            # Both spellings are in use: `namespace ahoi::control::x` and
            # `namespace control::x` nested in `namespace ahoi`.
            declared.update(re.findall(
                r"namespace (?:ahoi::)?control::(\w+)\s*\{", _read(header)))
        self.assertTrue(qualified, "the registry binds qualified handlers")
        self.assertEqual(set(), qualified - declared - {"base"})

    def test_window_resolution_stays_inside_the_endpoint_profile(self):
        # P1: a token for profile A could close or resize profile B's windows.
        source = _read(CONTROL / "control_registry_resolve.cc")
        self.assertIn("window_profile->GetOriginalProfile() !=", source)
        self.assertIn("endpoint_profile->GetOriginalProfile()", source)
        self.assertIn("WindowIsAllowed(profile, context, window)", source)

    def test_events_resolve_window_and_bridge_per_call(self):
        # P2: the table is built with null hints, so passing them through made
        # every production subscribe answer `unsupported`.
        source = _read(CONTROL / "control_registry_events.cc")
        self.assertIn("ResolveWindow(deps.profile, deps.browser, params, context)",
                      source)
        self.assertIn("ResolveBridge(deps.profile, deps.session_bridge)", source)
        self.assertNotIn("SubscribeEvents(context.connection_id, deps.browser",
                         source)

    def test_cookies_follow_the_tab_jar_and_host_only_rules(self):
        # P2: isolated website sessions and host-only cookies.
        source = _read(HANDLERS / "cookie_actions.cc")
        self.assertIn("GetPrimaryMainFrame()", source)
        self.assertIn("GetStoragePartition()", source)
        self.assertIn("IsDomainMatch(host)", source)
        # A cookie value is a credential and never part of the answer.
        self.assertNotIn(".Value()", source)

    def test_an_empty_clear_deletes_the_selection(self):
        # P2: `clear:true, text:""` selected the field and reported success.
        source = _read(HANDLERS / "page_input_actions.cc")
        body = source[source.index("void InsertTypedText("):]
        body = body[:body.index("\n}\n")]
        self.assertIn("document.execCommand('delete')", body)

    def test_pdf_replaces_the_destination_atomically(self):
        # P2: a failed write truncated an existing file.
        source = _read(HANDLERS / "page_pdf_actions.cc")
        self.assertIn("ImportantFileWriter::WriteFileAtomically", source)
        self.assertNotIn("base::WriteFile(", source)

    def test_devtools_answers_finish_outside_chromium_callbacks(self):
        # Crash 30.10.2026: InputInjector::OnInputEventAck calls sendSuccess()
        # before pop_front(); finishing synchronously detached the session and
        # destroyed the injector mid-frame (CHECK in pop_front, SEGV in
        # MaybeSelfDestruct).
        source = _read(HANDLERS / "page_session.cc")
        for callback in ("void PageSession::DispatchProtocolMessage(",
                         "void PageSession::AgentHostClosed("):
            body = source[source.index(callback):]
            body = body[:body.index("\n}\n")]
            self.assertNotRegex(body, r"(?<!\w)Finish\(", callback)
            self.assertIn("FinishSoon(", body, callback)
        soon = source[source.index("void PageSession::FinishSoon("):]
        soon = soon[:soon.index("\n}\n")]
        self.assertIn("PostTask(", soon)
        self.assertIn("weak_factory_.GetWeakPtr()", soon)

    def test_provisional_window_ids_keep_resolving(self):
        # window.create answers `session:<n>` before the bridge registers the
        # window; window.close with that id answered not_found.
        source = _read(HANDLERS / "read_actions.cc")
        body = source[source.index("BrowserWindowInterface* FindWindowById("):]
        body = body[:body.index("\n}\n")]
        self.assertIn('"session:"', body)
        self.assertIn("window_id != session_id", body)

    def test_workspace_files_are_touched_off_the_ui_thread(self):
        # Crash 30.10.2026 (build e1b1ab6e): workspace.export wrote its file on
        # the UI thread and tripped the blocking DCHECK in thread_restrictions.
        registry = _read(CONTROL / "control_registry.cc")
        for method in ("workspace.export", "workspace.import"):
            spec = registry[registry.index(f'"{method}"') - 40:
                            registry.index(f'"{method}"')]
            self.assertIn("MakeDeferredSpec(", spec, method)
        source = _read(HANDLERS / "session_actions.cc")
        self.assertIn("base::ThreadPool::PostTaskAndReplyWithResult(", source)
        self.assertIn("base::MayBlock()", source)
        for public in ("void ExportWorkspace(", "void ImportWorkspace("):
            body = source[source.index(public):]
            body = body[:body.index("\n}\n")]
            self.assertIn("RunBlockingThen", body, public)
            # Any direct file call must sit inside the pool closure.
            head = body[:body.index("RunBlockingThen")]
            for call in ("WriteFileAtomically", "ReadPortableFile(",
                         "ReadFileToString", "PathExists"):
                self.assertNotIn(call, head, f"{public} {call}")

    def test_split_events_read_only_the_delta_of_their_type(self):
        # Crash 30.10.2026 (build 11767e2d): with an event subscription,
        # split.create called GetVisualsChange() on a kAdded change and hit the
        # type DCHECK in tab_strip_model_observer.cc.
        source = _read(HANDLERS / "event_bridge.cc")
        body = source[source.index("void EventBridge::OnSplitTabChanged("):]
        body = body[:body.index("\n}\n")]
        switch = body.index("switch (change.type)")
        for getter in ("GetVisualsChange()", "GetAddedChange()",
                       "GetContentsChange()", "GetRemovedChange()"):
            self.assertGreater(body.index(getter), switch, getter)
            self.assertEqual(1, body.count(getter), getter)

    def test_the_bridge_detaches_before_the_services_it_observes_go(self):
        # Crash 30.10.2026, 23:08: quitting aborted in the lock of
        # WorkspaceService::RemoveObserver. ~ControlService ran after the
        # WorkspaceService was destroyed, so the observer detached from a freed
        # object. The sequence checks stay active.
        browser = ROOT / "overlay/chromium/src/ahoi/browser"
        service = _read(browser / "control/control_service.cc")
        body = service[service.index("void ControlService::Shutdown() {"):]
        self.assertIn("Stop();", body[:body.index("\n}\n")])
        workspace = _read(browser / "navigation/workspace_service.cc")
        for signature in ("void WorkspaceService::AddObserver(",
                          "void WorkspaceService::RemoveObserver("):
            body = workspace[workspace.index(signature):]
            body = body[:body.index("\n}\n")]
            self.assertIn("DCHECK_CALLED_ON_VALID_SEQUENCE(sequence_checker_)",
                          body, signature)
        self.assertNotIn("IsTryingToQuit", workspace)
        self.assertNotIn("NO_THREAD_SAFETY_ANALYSIS", workspace)

    def test_bridge_refusals_carry_the_catalog_code(self):
        # AC-40/AC-45: the bridge's own "missing confirm" answer had no
        # error.data.acpCode, unlike the same refusal from the browser.
        source = _read(ROOT / "tools/ahoi-mcp/src/mcp-server.mjs")
        refusal = source[source.index("Invalid params for"):]
        refusal = refusal[:refusal.index(");")]
        self.assertIn("acpCode: 'invalid_params'", refusal)

    def test_scripts_hand_absolute_paths_to_the_browser(self):
        # P2: a relative --out made page.pdf and workspace.export fail.
        for name in ("journey.mjs", "protocol-probe.mjs"):
            script = _read(ROOT / "tools/ahoi-mcp/scripts" / name)
            self.assertRegex(script, r"const outDir = path\.resolve\(")


if __name__ == "__main__":
    unittest.main()
