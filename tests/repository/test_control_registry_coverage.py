#!/usr/bin/env python3
"""Every published ACP tool must have exactly one registry entry.

The schema in `schemas/control-tools.json` is the contract a client sees. The C++
dispatch table in `control_registry*.cc` must cover it completely: a missing
entry would answer `method_not_found` for a documented tool, and an extra entry
would expose something the contract does not describe. `session.hello` and
`batch` are built into the server and therefore exempt.
"""

from __future__ import annotations

import json
import pathlib
import re
import unittest

ROOT = pathlib.Path(__file__).resolve().parents[2]
SCHEMA = ROOT / "schemas/control-tools.json"
REGISTRY = ROOT / "overlay/chromium/src/ahoi/browser/control/control_registry.cc"

CONTROL_DIR = REGISTRY.parent
DEVTOOLS_ACTIONS = CONTROL_DIR / "handlers/devtools_actions.cc"
SESSION_ACTIONS = CONTROL_DIR / "handlers/session_actions.cc"
HTTP_AUTH_SERVICE = CONTROL_DIR.parent / "http_auth/http_auth_credential_service.h"
DOCUMENTATION = ROOT / "docs/CONTROL.md"

HANDSHAKE = {"session.hello"}
# Built into ControlServer: the handshake and the P12 `batch`, whose steps are
# dispatched (and scope-checked) like single calls.
SERVER_METHODS = HANDSHAKE | {"batch"}
# The method table spans control_registry.cc and its split-out parts.
REGISTRY_PARTS = sorted(CONTROL_DIR.glob("control_registry*.cc"))
# Method names are published as plain string literals in the dispatch table.
METHOD_RE = re.compile(r'"([a-z][a-z0-9_]*\.[a-z][a-z0-9_]*)"')
DOC_ROW_RE = re.compile(
    r"^\| `([a-z_]+\.[a-z_]+)` \| `([a-z_]+)` \| .*? \| (.*?) \| P\d \|$", re.M
)


def schema() -> dict:
    return json.loads(SCHEMA.read_text(encoding="utf-8"))


def tools_by_name() -> dict[str, dict]:
    return {tool["name"]: tool for tool in schema()["tools"]}


def function_body(text: str, name: str) -> str:
    start = text.index(f"ControlResult {name}(")
    return text[start : text.index("\n}\n", start)]


def schema_tools() -> set[str]:
    data = json.loads(SCHEMA.read_text(encoding="utf-8"))
    return {tool["name"] for tool in data["tools"]} - SERVER_METHODS


def registry_tools() -> set[str]:
    found: set[str] = set()
    for part in REGISTRY_PARTS:
        found |= set(METHOD_RE.findall(part.read_text(encoding="utf-8")))
    return found - SERVER_METHODS



class ControlRegistryCoverageTests(unittest.TestCase):
    def test_registry_exists(self) -> None:
        self.assertTrue(REGISTRY.is_file(), "control_registry.cc is missing")

    def test_every_schema_tool_is_registered(self) -> None:
        missing = sorted(schema_tools() - registry_tools())
        self.assertEqual([], missing, "tools in the schema without a registry entry")

    def test_split_out_tools_are_not_also_in_the_main_table(self) -> None:
        # control_registry_agent.cc took over page.click/type/key/content/
        # evaluate; a second entry would silently shadow the first.
        main = set(METHOD_RE.findall(REGISTRY.read_text(encoding="utf-8")))
        for part in REGISTRY_PARTS:
            if part == REGISTRY:
                continue
            overlap = sorted(main & set(METHOD_RE.findall(part.read_text(encoding="utf-8"))))
            self.assertEqual([], overlap, part.name)

    def test_batch_and_handshake_stay_out_of_the_table(self) -> None:
        for part in REGISTRY_PARTS:
            text = part.read_text(encoding="utf-8")
            self.assertNotIn('"batch"', text, part.name)
            self.assertNotIn('"session.hello"', text, part.name)

    def test_registry_publishes_nothing_unknown(self) -> None:
        unknown = sorted(registry_tools() - schema_tools())
        self.assertEqual([], unknown, "registry entries outside the schema")

    def test_unavailable_tools_are_marked_and_answer_unsupported(self) -> None:
        tools = {tool["name"]: tool for tool in schema()["tools"]}
        unavailable = {
            name for name, tool in tools.items() if tool.get("available") is False
        }
        self.assertEqual(
            {"http_auth.add", "session.save", "session.restore"}, unavailable
        )
        for name, handler, source in (
            ("http_auth.add", "AddHttpAuthCredential", DEVTOOLS_ACTIONS),
            ("session.save", "SaveSession", SESSION_ACTIONS),
            ("session.restore", "RestoreSession", SESSION_ACTIONS),
        ):
            self.assertTrue(tools[name].get("unavailableReason"), name)
            body = function_body(source.read_text(encoding="utf-8"), handler)
            self.assertIn('"unsupported"', body, name)
            self.assertNotIn("GetForProfile", body, f"{name} must not reach a store")

    def test_no_schema_value_is_refused_by_design(self) -> None:
        tools = {tool["name"]: tool for tool in schema()["tools"]}
        self.assertEqual(
            ["merge"],
            tools["workspace.import"]["params"]["properties"]["mode"]["enum"],
        )
        for part in ("params", "result"):
            self.assertEqual(
                ["standard", "more_protection"],
                tools["privacy.mode"][part]["properties"]["mode"]["enum"],
            )

    def test_read_forms_do_not_count_as_mutations(self) -> None:
        text = REGISTRY.read_text(encoding="utf-8")
        for name, argument in (("privacy.mode", "mode"), ("devtools.header_rules", "rules")):
            self.assertRegex(
                text,
                rf'MakeReadWriteSpec\(\s*"{re.escape(name)}",\s*Scope::\w+,\s*"{argument}"',
            )
            self.assertIn(argument, tools_by_name()[name]["params"]["properties"])

    def test_documentation_matches_the_contract(self) -> None:
        text = DOCUMENTATION.read_text(encoding="utf-8")
        rows = {
            name: (scope, result)
            for name, scope, result in DOC_ROW_RE.findall(text)
        }
        for name, tool in tools_by_name().items():
            if name in SERVER_METHODS:
                continue
            self.assertIn(name, rows, f"{name} has no row in docs/CONTROL.md")
            scope, result = rows[name]
            self.assertEqual(tool["scope"], scope, name)
            self.assertEqual(
                tool.get("available") is False,
                result.startswith("nicht verfügbar"),
                f"availability of {name} differs from docs/CONTROL.md",
            )
        self.assertEqual(
            f"{len(tools_by_name()) - len(HANDSHAKE)} Werkzeuge ohne den Handshake",
            re.search(r"\d+ Werkzeuge ohne den Handshake", text).group(0),
        )

    def test_documentation_stays_truthful_about_implemented_tools(self) -> None:
        text = DOCUMENTATION.read_text(encoding="utf-8")
        self.assertNotIn("page.pdf` ist nicht verfügbar", text)
        self.assertNotIn("max_compatibility` hat keinen", text)
        self.assertNotIn("`replace`", text)

    def test_credentials_have_no_secret_field_and_add_keeps_no_secret(self) -> None:
        header = HTTP_AUTH_SERVICE.read_text(encoding="utf-8")
        metadata = re.search(
            r"struct HttpAuthCredentialMetadata \{(.*?)\n\};", header, re.S
        ).group(1)
        self.assertNotRegex(metadata.lower(), r"password|secret")
        actions = DEVTOOLS_ACTIONS.read_text(encoding="utf-8")
        listing = function_body(actions, "ListHttpAuthCredentials")
        self.assertIn("GetMetadataSnapshot", listing)
        code = re.sub(r"//.*", "", listing)
        self.assertNotRegex(code, r"GetCredential|Password|password")
        self.assertIn("DeleteCredential", function_body(actions, "RemoveHttpAuthCredential"))

    def test_registry_never_registers_the_handshake(self) -> None:
        text = REGISTRY.read_text(encoding="utf-8")
        self.assertNotIn('"session.hello"', text)


if __name__ == "__main__":
    unittest.main()
