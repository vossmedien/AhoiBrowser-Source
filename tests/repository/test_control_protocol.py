"""Contract tests for the ACP/1 protocol foundation (WP-01).

The C++ side and schemas/control-tools.json must describe the same protocol:
error catalog, scopes, tool names, transport limits and the default-off pref.
The C++ sources are parsed as text on purpose; a Chromium checkout is not
required to run this test.
"""

import json
import pathlib
import re
import unittest


ROOT = pathlib.Path(__file__).resolve().parents[2]
SCHEMA_PATH = ROOT / "schemas/control-tools.json"
CONTROL = ROOT / "overlay/chromium/src/ahoi/browser/control"
PROTOCOL_HEADER = CONTROL / "control_protocol.h"
PROTOCOL_SOURCE = CONTROL / "control_protocol.cc"
SERVER_HEADER = CONTROL / "control_server.h"
SERVER_SOURCE = CONTROL / "control_server.cc"
# The Core class declaration lives in its own header since the P12 batch.
SERVER_CORE = CONTROL / "control_server_core.h"
PREFS_HEADER = CONTROL / "control_prefs.h"
PREFS_SOURCE = CONTROL / "control_prefs.cc"
BUILD_GN = CONTROL / "BUILD.gn"


def _read(path):
    return path.read_text(encoding="utf-8")


def _string_constant(text, name):
    match = re.search(rf'{name}\[\]\s*=\s*"([^"]*)"', text)
    if not match:
        raise AssertionError(f"constant {name} not found")
    return match.group(1)


def _integer_constant(text, name):
    match = re.search(rf"{name}\s*=\s*([0-9uU*()\s]+);", text)
    if not match:
        raise AssertionError(f"integer constant {name} not found")
    value = 1
    for factor in match.group(1).replace("u", "").replace("U", "").split("*"):
        factor = factor.strip().strip("()")
        if not factor:
            continue
        # C++ integer literals with a leading zero are octal (0600, 0700).
        value *= int(factor, 8) if re.fullmatch(r"0[0-7]+", factor) else int(factor)
    return value


def _switch_strings(source, enum_name):
    return re.findall(rf'case {enum_name}::\w+:\s*return "([^"]+)";', source)


class ControlProtocolContractTests(unittest.TestCase):
    def setUp(self):
        self.schema = json.loads(_read(SCHEMA_PATH))
        self.transport = self.schema["transport"]
        self.header = _read(PROTOCOL_HEADER)
        self.protocol_source = _read(PROTOCOL_SOURCE)
        self.server_header = _read(SERVER_HEADER)
        self.server_source = _read(SERVER_SOURCE) + _read(SERVER_CORE)
        self.prefs_header = _read(PREFS_HEADER)
        self.prefs_source = _read(PREFS_SOURCE)

    def test_protocol_identity_and_framing(self):
        protocol = _string_constant(self.header, "kProtocol")
        self.assertEqual(protocol, self.schema["protocol"])
        self.assertTrue(protocol.startswith("acp/"))
        self.assertEqual("1", protocol.split("/", 1)[1])

        self.assertEqual(
            _string_constant(self.header, "kFraming"),
            self.transport["framing"],
        )
        self.assertEqual("ndjson", self.transport["framing"])

    def test_socket_location_and_modes_match_schema(self):
        self.assertEqual("unix", self.transport["kind"])
        self.assertFalse(self.transport["networkListener"])

        socket_name = _string_constant(self.header, "kControlSocketFilename")
        self.assertEqual(socket_name, pathlib.PurePosixPath(
            self.transport["path"]).name)
        self.assertEqual("control.sock", socket_name)

        file_mode = _integer_constant(self.header, "kSocketFilePermissions")
        directory_mode = _integer_constant(
            self.header, "kDirectoryPermissions")
        self.assertEqual(f"{file_mode:04o}", self.transport["fileMode"])
        self.assertEqual(f"{directory_mode:04o}",
                         self.transport["directoryMode"])
        self.assertEqual(0o600, file_mode)
        self.assertEqual(0o700, directory_mode)

        self.assertEqual(
            _integer_constant(self.header, "kMaxMessageBytes"),
            self.transport["maxMessageBytes"],
        )
        self.assertEqual(4 * 1024 * 1024, self.transport["maxMessageBytes"])

    def test_error_catalog_is_exact_and_unique(self):
        codes = _switch_strings(self.protocol_source, "ErrorCode")
        self.assertEqual(len(codes), len(set(codes)))
        self.assertEqual(set(codes), set(self.schema["errorCodes"]))

        enum_block = re.search(
            r"enum class ErrorCode \{(.*?)\};", self.header, re.DOTALL)
        self.assertIsNotNone(enum_block)
        enumerators = re.findall(r"k\w+", enum_block.group(1))
        self.assertEqual(len(enumerators), len(self.schema["errorCodes"]))
        self.assertEqual(len(enumerators), len(set(enumerators)))

    def test_scopes_match_schema(self):
        scopes = _switch_strings(self.protocol_source, "Scope")
        self.assertEqual(len(scopes), len(set(scopes)))
        self.assertEqual(set(scopes), set(self.schema["scopes"]))

        enum_block = re.search(
            r"enum class Scope \{(.*?)\};", self.header, re.DOTALL)
        self.assertIsNotNone(enum_block)
        self.assertEqual(
            len(re.findall(r"k\w+", enum_block.group(1))),
            len(self.schema["scopes"]),
        )

    def test_tool_names_exist_in_the_catalog(self):
        catalog = {tool["name"] for tool in self.schema["tools"]}
        hello = _string_constant(self.header, "kSessionHelloMethod")
        self.assertEqual("session.hello", hello)
        self.assertIn(hello, catalog)

        # Every method constant the C++ side owns must be a catalog tool, so a
        # typo cannot introduce an undocumented method.
        method_constants = re.findall(
            r'k\w+Method\[\]\s*=\s*"([^"]+)"', self.header)
        self.assertTrue(method_constants)
        for name in method_constants:
            self.assertIn(name, catalog)
        self.assertEqual({hello}, set(method_constants))

        self.assertIn('request.method == kSessionHelloMethod',
                      self.server_source)

    def test_hello_contract_matches_schema(self):
        hello = next(tool for tool in self.schema["tools"]
                     if tool["name"] == "session.hello")
        properties = hello["params"]["properties"]

        self.assertEqual(
            _integer_constant(self.header, "kMinimumTokenLength"),
            properties["token"]["minLength"],
        )
        self.assertEqual(
            _integer_constant(self.header, "kMaxClientNameLength"),
            properties["client"]["maxLength"],
        )
        for key in hello["result"]["required"]:
            self.assertIn(f'Set("{key}"', self.server_source)
        for key in hello["params"]["required"]:
            self.assertIn(f'FindString("{key}")', self.server_source)

    def test_transport_uses_a_local_socket_and_rejects_other_users(self):
        transport = self.protocol_source + self.server_source
        self.assertIn("AF_UNIX", self.protocol_source)
        self.assertIn("SOCK_STREAM", self.protocol_source)
        for forbidden in ("AF_INET", "AF_INET6", "getaddrinfo"):
            self.assertNotIn(forbidden, transport)

        self.assertTrue(
            "getpeereid" in self.protocol_source
            or "SO_PEERCRED" in self.protocol_source)
        self.assertIn("geteuid()", self.protocol_source)
        self.assertIn(
            "chmod(path.c_str(), kSocketFilePermissions)",
            self.protocol_source)
        self.assertIn(
            "chmod(profile_path.value().c_str(), kDirectoryPermissions)",
            self.protocol_source)

    def test_socket_io_is_marshalled_to_the_ui_thread(self):
        self.assertIn("base::SequencedTaskRunner::GetCurrentDefault()",
                      self.server_source)
        self.assertIn("base::ThreadPool::CreateSequencedTaskRunner",
                      self.server_source)
        self.assertIn("base::BindOnce(&Core::OnLine", self.server_source)
        self.assertIn("FileDescriptorWatcher", self.protocol_source)
        self.assertIn("PostTask", self.server_source)
        self.assertIn("base::BindOnce", self.server_source)

    def test_revision_and_idempotency_are_wired(self):
        self.assertIn("IdempotencyCache idempotency;", self.server_source)
        self.assertIn("idempotency.Lookup", self.server_source)
        self.assertIn("idempotency.Store", self.server_source)
        self.assertIn("request_id", self.protocol_source)
        self.assertIn("response.revision = NextRevision();",
                      self.server_source)
        self.assertIn("kMaxIdempotencyEntries", self.header)
        self.assertIn("ConnectionState", self.server_source)

    def test_control_is_off_by_default_and_tokens_are_hashed(self):
        self.assertIn(
            "RegisterBooleanPref(kControlEnabledPref, false)",
            self.prefs_source,
        )
        self.assertEqual(
            _string_constant(self.prefs_header, "kControlEnabledPref"),
            "ahoi.control.enabled",
        )
        self.assertEqual(
            _string_constant(self.prefs_header, "kControlTokensPref"),
            "ahoi.control.tokens",
        )
        self.assertEqual(
            _string_constant(self.prefs_header, "kTokenHashKey"), "hash")
        self.assertIn("Set(kTokenHashKey, HashControlToken(token))",
                      self.prefs_source)
        # The plaintext goes to the keychain and is returned once; the pref
        # record never carries a token value. The write is posted because the
        # settings handler runs on the UI thread, where blocking is forbidden.
        self.assertIn("StoreTokenInKeychain(id, plaintext)", self.prefs_source)
        self.assertIn("base::ThreadPool::PostTask", self.prefs_source)
        self.assertIn("base::MayBlock()", self.prefs_source)
        self.assertNotIn("kTokenPlaintext", self.prefs_header)
        self.assertNotIn('Set("token"', self.prefs_source)
        self.assertIn("crypto::SecureMemEqual", self.prefs_source)

    def test_prefs_register_like_the_other_profile_modules(self):
        self.assertIn(
            "void RegisterProfilePrefs(user_prefs::PrefRegistrySyncable* "
            "registry);",
            self.prefs_header,
        )
        self.assertIn(
            "void RegisterProfilePrefs("
            "user_prefs::PrefRegistrySyncable* registry) {",
            self.prefs_source,
        )

    def test_scope_model_v2_keeps_read_private_as_modifier(self):
        self.assertEqual(
            ["read_structure", "read_content", "page_script", "control",
             "manage", "admin", "read_private"],
            self.schema["scopes"],
        )
        self.assertIn("Modifikator", self.schema["scopeModel"]["read_private"])
        self.assertIn("read_private` is a modifier", self.server_header)
        # The old coarse `read` scope must be gone from code and contract.
        self.assertNotIn('return "read";', self.protocol_source)
        self.assertNotIn("kRead,", self.header)

    def test_every_call_is_audited_without_parameter_values(self):
        self.assertEqual(
            "control-audit.log",
            _string_constant(self.prefs_header, "kControlAuditFilename"),
        )
        for field in ("ts", "client", "method", "scope_result", "revision",
                      "params"):
            self.assertIn(f'Set("{field}"', self.prefs_source)
        self.assertIn("kMaxAuditFileBytes = 1024 * 1024", self.prefs_header)
        self.assertEqual(3, _integer_constant(self.prefs_header,
                                              "kMaxAuditFiles"))
        self.assertIn("base::SetPosixFilePermissions(path_, 0600)",
                      self.prefs_source)
        self.assertIn("RecordAudit(connection, parsed, response)",
                      self.server_source)
        self.assertIn("audit_->Record", self.server_source)
        # Only parameter names are recorded, never values or page content.
        self.assertIn("record.params.push_back(entry.first)",
                      self.server_source)
        self.assertNotIn("record.params.push_back(entry.second)",
                         self.server_source)
        self.assertIn('record.scope_result = "scope_denied";',
                      self.server_source)
        self.assertIn('record.scope_result = "unauthorized";',
                      self.server_source)

    def test_revocation_disconnects_authenticated_clients(self):
        self.assertIn("DisconnectAllClients", self.server_header)
        self.assertIn("DisconnectAllClients", self.server_source)
        self.assertIn("CloseAllClients", self.server_source)
        self.assertIn("CloseAllClientsOnSequence", self.protocol_source)
        # The server revalidates the token on every authenticated call, so a
        # removed record closes its connections even without an explicit call.
        self.assertIn("GetControlToken(*prefs_, connection.token_id)",
                      self.server_source)
        self.assertIn("connection.token_id = matched->id;",
                      self.server_source)
        self.assertIn("connection.scopes = token->scopes;", self.server_source)

    def test_token_plaintext_lives_in_the_keychain(self):
        self.assertEqual(
            "example.ahoibrowser.control",
            _string_constant(self.prefs_header, "kControlKeychainService"),
        )
        for name in ("StoreTokenInKeychain", "ReadTokenFromKeychain",
                     "DeleteTokenFromKeychain"):
            self.assertIn(name, self.prefs_header)
            self.assertIn(name, self.prefs_source)
        self.assertIn("kSecClassGenericPassword", self.prefs_source)
        self.assertIn("SecItemAdd", self.prefs_source)
        self.assertIn("SecItemCopyMatching", self.prefs_source)
        self.assertIn("SecItemDelete", self.prefs_source)
        self.assertIn('"Security.framework"', _read(BUILD_GN))
        # Prefs keep the hash only.
        self.assertIn("Set(kTokenHashKey, HashControlToken(token))",
                      self.prefs_source)

    def test_handlers_share_the_control_result_type(self):
        self.assertIn("ControlResult(const ClientContext&",
                      self.server_header)
        self.assertIn("ErrorCodeFromString(result.error_code)",
                      self.server_source)
        for name in ("control_protocol.cc", "control_prefs.cc",
                     "control_server.cc", "control_server.h"):
            source = (CONTROL / name).read_text(encoding="utf-8")
            self.assertNotIn("base::Value::Dict", source)

    def test_socket_path_lives_in_the_profile(self):
        self.assertIn("profile_path.AppendASCII(kControlSocketFilename)",
                      self.prefs_source)
        self.assertIn("ControlSocketPath", self.server_source)

    def test_build_targets_cover_all_three_units(self):
        build = _read(BUILD_GN)
        for target in ("control_protocol", "control_prefs", "control"):
            self.assertIn(f'source_set("{target}")', build)
        for source in (
            "control_protocol.cc",
            "control_server.cc",
            "control_prefs.cc",
        ):
            self.assertIn(source, build)


if __name__ == "__main__":
    unittest.main()
