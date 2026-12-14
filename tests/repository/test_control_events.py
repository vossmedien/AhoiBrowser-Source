"""Contract tests for the event channel (AC-28, AC-29, AC-30).

`events.subscribe` must reach a client through the bridge, `events.unsubscribe`
must stop it, and a subscription must never outlive its connection. The C++
sources are parsed as text on purpose; a Chromium checkout is not required.
"""

import json
import pathlib
import unittest


ROOT = pathlib.Path(__file__).resolve().parents[2]
CONTROL = ROOT / "overlay/chromium/src/ahoi/browser/control"
SERVER_HEADER = CONTROL / "control_server.h"
SERVER_SOURCE = CONTROL / "control_server.cc"
REGISTRY_SOURCE = CONTROL / "control_registry.cc"
EVENTS_SOURCE = CONTROL / "control_registry_events.cc"
BRIDGE_HEADER = CONTROL / "handlers/event_bridge.h"
BRIDGE_SOURCE = CONTROL / "handlers/event_bridge.cc"
SCHEMA = ROOT / "schemas/control-tools.json"
BRIDGE_CLIENT = ROOT / "tools/ahoi-mcp/src/acp-client.mjs"
BRIDGE_SERVER = ROOT / "tools/ahoi-mcp/src/mcp-server.mjs"
JOURNEY = ROOT / "tools/ahoi-mcp/scripts/journey.mjs"


def _read(path):
    return path.read_text(encoding="utf-8")


def _function_body(source, signature):
    """Return the braced body of the function whose text starts with signature."""
    start = source.find(signature)
    if start < 0:
        raise AssertionError(f"function {signature} not found")
    opening = source.find("{", start + len(signature))
    if opening < 0:
        raise AssertionError(f"function {signature} has no body")
    depth = 0
    for index in range(opening, len(source)):
        if source[index] == "{":
            depth += 1
        elif source[index] == "}":
            depth -= 1
            if depth == 0:
                return source[opening:index + 1]
    raise AssertionError(f"function {signature} is not balanced")


class EventChannelContractTest(unittest.TestCase):
    def setUp(self):
        self.server = _read(SERVER_SOURCE)
        self.header = _read(SERVER_HEADER)
        self.registry = _read(REGISTRY_SOURCE)
        self.events = _read(EVENTS_SOURCE)
        self.schema = json.loads(_read(SCHEMA))

    def _tool(self, name):
        for tool in self.schema["tools"]:
            if tool["name"] == name:
                return tool
        raise AssertionError(f"{name} is not published in the schema")

    def test_client_context_carries_the_connection(self):
        # A handler can only address its own connection when the dispatch fills
        # the id, so both the struct and the assignment must exist.
        self.assertIn("int64_t connection_id = 0;", self.header)
        self.assertIn("context.connection_id = connection_id;", self.server)

    def test_subscribe_registers_one_subscription_per_connection(self):
        body = _function_body(self.server,
                              "ControlResult ControlServer::Core::SubscribeEvents(")
        # A second subscribe replaces the first: the schema has no handle the
        # client could name, so a leaked subscription would be unreachable.
        self.assertIn("subscription_by_connection_.find(connection_id)", body)
        self.assertIn("events_->Unsubscribe(existing->second)", body)
        self.assertIn("subscription_by_connection_[connection_id] = *id;", body)
        # The handle stays server-side; the payload is the schema's `subscribed`.
        self.assertIn('result.value.Remove("subscriptionId");', body)

    def test_subscribe_starts_the_bridge_and_rejects_unobservable_windows(self):
        body = _function_body(self.server,
                              "ControlResult ControlServer::Core::SubscribeEvents(")
        self.assertIn("events_ = std::make_unique<EventBridge>", body)
        self.assertIn("events_->Start(", body)
        self.assertIn("this window cannot be observed for events", body)

    def test_a_refused_start_is_an_error_not_a_subscription(self):
        # One bridge serves exactly one profile, so the endpoint's
        # off-the-record window (`read_private`) is never observed once a
        # regular window started the bridge. Answering `subscribed` for it would
        # promise events that can never arrive, so Start() must report the
        # refusal and the subscribe path must turn it into an error.
        header = _read(BRIDGE_HEADER)
        self.assertIn("bool Start(TabStripModel* tab_strip,", header)
        self.assertNotIn("void Start(TabStripModel* tab_strip,", header)

        start = _function_body(_read(BRIDGE_SOURCE), "bool EventBridge::Start(")
        mismatch = start.index("profile_ && profile_ != profile")
        # The mismatch refuses before anything is attached ...
        refusal = start.index("return false;", mismatch)
        self.assertLess(mismatch, refusal)
        self.assertLess(refusal, start.index("AddObserver(this)"))
        # ... and the attach path reports the strip as observed.
        self.assertIn("return true;\n}", start)

        subscribe = _function_body(
            self.server, "ControlResult ControlServer::Core::SubscribeEvents(")
        self.assertIn("if (!events_->Start(", subscribe)
        # The refusal returns `conflict` before the subscription table is
        # touched, so a failed start cannot end as a successful `subscribed`.
        call = subscribe.index("events_->Start(")
        bookkeeping = subscribe.index("subscription_by_connection_.find(")
        self.assertLess(call, bookkeeping)
        self.assertIn('ControlResult::Error("conflict"',
                      subscribe[call:bookkeeping])
        self.assertIn("another profile", subscribe[call:bookkeeping])

    def test_a_closed_connection_drops_its_subscription(self):
        # AC-30: the documented semantics are enforced, not just described.
        body = _function_body(self.server,
                              "void ControlServer::Core::OnConnectionClosed(")
        self.assertIn("subscription_by_connection_.find(connection_id)", body)
        self.assertIn("events_->Unsubscribe(entry->second)", body)
        self.assertIn("subscription_by_connection_.erase(entry)", body)

    def test_stop_detaches_the_bridge(self):
        body = _function_body(self.server, "void ControlServer::Core::Stop()")
        self.assertIn("events_.reset();", body)
        self.assertIn("subscription_by_connection_.clear();", body)

    def test_delivery_is_dropped_for_an_unknown_connection(self):
        body = _function_body(self.server,
                              "void ControlServer::Core::DeliverEvent(")
        self.assertIn("connections_.find(connection_id) == connections_.end()",
                      body)
        self.assertIn("SerializeNotification(notification)", body)

    def test_both_tools_are_bound_to_a_handler(self):
        for name in ("events.subscribe", "events.unsubscribe"):
            self.assertNotIn(f'MakeUnsupported(\n      "{name}"', self.registry)
            self.assertNotIn(f'MakeUnsupported("{name}"', self.registry)
            self.assertIn(f'"{name}", Scope::kReadContent', self.registry)
        self.assertIn("RunEventsSubscribeTool", self.events)
        self.assertIn("RunEventsUnsubscribeTool", self.events)

    def test_the_published_scope_matches_the_registry(self):
        for name in ("events.subscribe", "events.unsubscribe"):
            self.assertEqual("read_content", self._tool(name)["scope"])
            self.assertIn(f'"{name}", Scope::kReadContent', self.registry)

    def test_the_bridge_forwards_notifications(self):
        # Without this the tools would answer ok and no event would ever arrive.
        client = _read(BRIDGE_CLIENT)
        self.assertIn("onNotification = null", client)
        # The notification branch must call the handler; the log fallback is
        # only for a client that installs none.
        self.assertIn("this.onNotification(message);", client)
        self.assertLess(client.index("this.onNotification(message);"),
                        client.index("ignoring ACP notification"))
        server = _read(BRIDGE_SERVER)
        self.assertIn("notifications/ahoi/event", _read(
            ROOT / "tools/ahoi-mcp/src/cli.mjs"))
        self.assertIn("notify(method, params)", server)

    def test_the_journey_proves_both_directions(self):
        journey = _read(JOURNEY)
        self.assertIn("record('AC-28'", journey)
        self.assertIn("record('AC-29'", journey)
        self.assertIn("events.subscribe", journey)
        self.assertIn("events.unsubscribe", journey)


if __name__ == "__main__":
    unittest.main()
