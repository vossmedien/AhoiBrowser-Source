"""Contract tests for the ACP/1 audit trail (AC-12).

Every call on the control surface - read, mutation or rejection - must leave
exactly one JSONL record in `control-audit.log`, and that record may never carry
a parameter value. The C++ sources are parsed as text on purpose; a Chromium
checkout is not required to run this test.
"""

import pathlib
import re
import unittest


ROOT = pathlib.Path(__file__).resolve().parents[2]
CONTROL = ROOT / "overlay/chromium/src/ahoi/browser/control"
PREFS_HEADER = CONTROL / "control_prefs.h"
PREFS_SOURCE = CONTROL / "control_prefs.cc"
SERVER_SOURCE = CONTROL / "control_server.cc"

# The documented record shape: the six always-present fields, then `error`
# only for a failed call.
DOCUMENTED_FIELDS = ["ts", "client", "method", "scope_result", "revision",
                     "params"]
SCOPE_RESULTS = {"ok", "scope_denied", "unauthorized", "not_checked"}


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
        character = source[index]
        if character == "{":
            depth += 1
        elif character == "}":
            depth -= 1
            if depth == 0:
                return source[opening + 1:index]
    raise AssertionError(f"function {signature} has an unbalanced body")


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


def _struct_member_names(block):
    """Member names of a struct body, one declaration per line."""
    names = []
    for line in block.splitlines():
        line = line.strip()
        if not line.endswith(";"):
            continue
        declaration = line[:-1].split("=", 1)[0].strip()
        names.append(declaration.split()[-1])
    return names


class ControlAuditContractTests(unittest.TestCase):
    def setUp(self):
        self.prefs_header = _read(PREFS_HEADER)
        self.prefs_source = _read(PREFS_SOURCE)
        self.server_source = _read(SERVER_SOURCE)
        self.serialize_body = _function_body(
            self.prefs_source, "std::string SerializeAuditRecord(")

    def test_record_has_exactly_the_documented_fields(self):
        fields = re.findall(r'entry\.Set\("([^"]+)"', self.serialize_body)
        self.assertEqual(DOCUMENTED_FIELDS + ["error"], fields)

        # `error` is optional: it is set inside the non-empty guard only.
        self.assertRegex(
            self.serialize_body,
            r'if \(!record\.error\.empty\(\)\) \{\s*'
            r'entry\.Set\("error", record\.error\);\s*\}',
        )

        # One JSONL line per record, so an append cannot glue two records.
        self.assertIn("base::WriteJson(entry)", self.serialize_body)
        self.assertIn("line.push_back('\\n')", self.serialize_body)

        # The in-memory record carries the same fields and nothing else.
        struct = re.search(r"struct AuditRecord \{(.*?)\};",
                           self.prefs_header, re.DOTALL)
        self.assertIsNotNone(struct)
        self.assertEqual(
            ["time", "client", "method", "scope_result", "revision", "params",
             "error"],
            _struct_member_names(struct.group(1)),
        )
        # No structured value slot: a DictValue would make values loggable.
        self.assertNotIn("DictValue", struct.group(1))
        self.assertNotIn("base::Value", struct.group(1))

    def test_only_parameter_names_are_recorded(self):
        # Serialization appends the recorded names, never a value.
        self.assertIn("for (const std::string& name : record.params)",
                      self.serialize_body)
        self.assertEqual(["params.Append(BoundedAuditName(name, kMaxAuditNameBytes)"],
                         re.findall(r"params\.Append\([^)]*\)",
                                    self.serialize_body))
        self.assertIn("std::vector<std::string> params;", self.prefs_header)

        # The synchronous path derives the names from the parameter keys.
        record_audit = _function_body(
            self.server_source, "void ControlServer::Core::RecordAudit(")
        self.assertIn("record.params.push_back(entry.first);", record_audit)
        self.assertNotIn("entry.second", record_audit)

        # The deferred path collects the same keys before the handler runs.
        dispatch = _function_body(
            self.server_source, "Response ControlServer::Core::Dispatch(")
        self.assertIn("call.param_names.push_back(entry.first);", dispatch)
        self.assertNotIn("call.param_names.push_back(entry.second)", dispatch)

    def test_all_four_scope_results_are_reachable(self):
        record_audit = _function_body(
            self.server_source, "void ControlServer::Core::RecordAudit(")
        values = re.findall(r'record\.scope_result = "([^"]+)";', record_audit)
        self.assertEqual(SCOPE_RESULTS, set(values),
                         "a documented scope_result is not reachable")
        # `ok` is assigned twice on purpose: the success branch and the
        # fallback for a call that failed after the scope check passed.
        self.assertEqual(2, values.count("ok"))
        for value in SCOPE_RESULTS - {"ok"}:
            self.assertEqual(1, values.count(value))

        # Every value is part of the documented contract in the header.
        for value in SCOPE_RESULTS:
            self.assertIn(f"`{value}`", self.prefs_header)

        # A rejected call is classified before the success branch.
        self.assertLess(record_audit.index('"not_checked"'),
                        record_audit.index('"scope_denied"'))
        self.assertLess(record_audit.index('"scope_denied"'),
                        record_audit.index('"unauthorized"'))

    def test_deferred_completion_writes_its_own_record(self):
        on_line = _function_body(
            self.server_source, "void ControlServer::Core::OnLine(")
        # A deferred call returns before OnLine audits, so the late answer is
        # audited exactly once by CompleteDeferred instead of twice or never.
        self.assertIn("if (deferred) {", on_line)
        self.assertLess(on_line.index("if (deferred) {"),
                        on_line.index("RecordAudit(connection, parsed, response);"))
        self.assertEqual(
            2, self.server_source.count("audit_->Record(std::move(record));"))

        complete = _function_body(
            self.server_source, "void ControlServer::Core::CompleteDeferred(")
        self.assertIn("audit_->Record(std::move(record));", complete)
        # The client is captured at dispatch time: a deferred call may
        # complete after the connection is gone, and the record must
        # still name the client that asked.
        self.assertIn("record.client = std::move(call.client);", complete)
        self.assertIn("record.method = call.method;", complete)
        self.assertIn("record.params = std::move(call.param_names);", complete)
        self.assertIn("record.revision =", complete)
        self.assertIn('record.scope_result = "ok";', complete)
        # A failed deferred call still records its error code.
        self.assertIn("record.error = ErrorCodeToString(*response.error);",
                      complete)

    def test_a_vanished_audit_file_is_reopened_once(self):
        append = _function_body(self.prefs_source,
                                "void Append(std::string line)")

        # One stat per record: a missing path or a size that no longer matches
        # the open handle means someone deleted or replaced the log.
        self.assertIn("base::GetFileInfo(path_, &on_disk)", append)
        self.assertIn("on_disk.size != file_.GetLength()", append)
        self.assertIn("file_.Close();", append)
        self.assertLess(append.index("base::GetFileInfo(path_, &on_disk)"),
                        append.index("file_.WriteAtCurrentPosAndCheck"))
        # The check runs only on a live handle, so a closed writer still takes
        # the plain Open() path below.
        self.assertIn("if (file_.IsValid() &&", append)

        # Single-handle design kept: the record still goes through file_, and
        # Open() stays behind the invalid-handle guard instead of running for
        # every record (macOS denied that second open of our own file).
        self.assertIn("file_.WriteAtCurrentPosAndCheck", append)
        self.assertEqual(1, append.count("Open()"))
        self.assertRegex(append, r"if \(!file_\.IsValid\(\) && !Open\(\)\)")

        # The residual limit is named where the check lives: an external
        # replacement of exactly the same size is not detected.
        self.assertIn("no inode", append)
        self.assertIn("stays undetected", append)

    def test_audit_file_is_private_and_rotates_at_one_mebibyte(self):
        self.assertEqual(1024 * 1024,
                         _integer_constant(self.prefs_header,
                                           "kMaxAuditFileBytes"))
        self.assertEqual(3, _integer_constant(self.prefs_header,
                                              "kMaxAuditFiles"))
        self.assertIn("control-audit.log", self.prefs_header)

        # The writer keeps one open handle on its own sequence; the file mode,
        # rotation and append-only flags live there.
        writer = self.prefs_source[self.prefs_source.index(
            "class ControlAuditLog::Writer"):]
        writer = writer[:writer.index("\n};\n")]
        mode = re.search(
            r"base::SetPosixFilePermissions\(path_, (0[0-7]+)\);", writer)
        self.assertIsNotNone(mode, "the audit file mode is not set")
        self.assertEqual(0o600, int(mode.group(1), 8))

        # Rotation: live file plus .1 and .2, i.e. at most three files.
        self.assertIn("static_assert(kMaxAuditFiles == 3", writer)
        self.assertIn('path_.AddExtensionASCII("1")', writer)
        self.assertIn('path_.AddExtensionASCII("2")', writer)
        self.assertIn("base::DeleteFile(second)", writer)
        self.assertNotIn('AddExtensionASCII("3")', writer)
        self.assertIn(
            "size + static_cast<int64_t>(line.size()) > kMaxAuditFileBytes",
            writer)

        # Append-only, and written off the UI thread.
        self.assertIn("base::File::FLAG_APPEND", writer)
        self.assertNotIn("FLAG_CREATE_ALWAYS", writer)
        # Without waiting for startup, and finished before the browser ends.
        self.assertIn("base::MayBlock(), base::TaskPriority::USER_VISIBLE",
                      self.prefs_source)
        self.assertIn("base::TaskShutdownBehavior::BLOCK_SHUTDOWN",
                      self.prefs_source)
        record = _function_body(
            self.prefs_source, "void ControlAuditLog::Record(AuditRecord record)")
        self.assertIn("writer_->PostTask(", record)

        # The log lives in the profile directory, next to the socket.
        self.assertIn("profile_path.AppendASCII(kControlAuditFilename)",
                      self.prefs_source)


if __name__ == "__main__":
    unittest.main()
