// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

// Settings surface of the local browser control endpoint (ACP/1). The page
// owns the switch, the one-time token display, the scope grants and the audit
// view. Everything security relevant — socket, hashing, keychain, revocation —
// stays in ahoi/browser/control; this file only projects its state.

#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "ahoi/browser/control/control_prefs.h"
#include "ahoi/browser/control/control_server.h"
#include "ahoi/browser/control/control_service.h"
#include "ahoi/browser/ui/settings/ahoi_settings_handler.h"
#include "base/files/file_path.h"
#include "base/files/file_util.h"
#include "base/functional/bind.h"
#include "base/i18n/icubridge/default_icu_locale.h"
#include "base/json/json_reader.h"
#include "base/strings/string_split.h"
#include "base/values.h"
#include "chrome/browser/profiles/profile.h"
#include "components/prefs/pref_service.h"
#include "content/public/browser/web_ui.h"

namespace ahoi::settings {
namespace {

// The page renders only the most recent calls; the full history stays in the
// rotated audit file, whose path the page shows.
constexpr size_t kMaxAuditRows = 25;

// Mirrors the helper in ahoi_settings_handler.cc: every message carries its
// callback id first, and a message without one is ignored.
// The page got this token once and nothing can read it back, so the person has
// to know now that keeping it is up to them.
std::string KeychainFailureText() {
  return base::i18n::GetDefaultIcuLocale().language_subtag() == "de"
             ? "Der Schlüsselbund hat das Token nicht gespeichert. Kopiere es "
               "jetzt, es wird nicht noch einmal angezeigt."
             : "The keychain did not store this token. Copy it now, it will "
               "not be shown again.";
}

bool HasCallbackId(const base::ListValue& args) {
  return !args.empty() && args.front().is_string();
}

// One JSONL line as the page renders it. Parameter names and values never
// reach the page; the audit record carries names only.
base::ListValue ReadAuditTail(const base::FilePath& path) {
  base::ListValue rows;
  if (path.empty()) {
    return rows;
  }
  std::string text;
  // The log rotates at 1 MiB, so reading it whole is bounded. The settings page
  // runs on the UI thread, where a blocking read is forbidden, so this uses the
  // non-blocking variant; a partial read is acceptable for a preview.
  if (!base::ReadFileToStringNonBlocking(path, &text) || text.empty()) {
    return rows;
  }

  std::vector<std::string> lines = base::SplitString(
      text, "\n", base::TRIM_WHITESPACE, base::SPLIT_WANT_NONEMPTY);
  const size_t first =
      lines.size() > kMaxAuditRows ? lines.size() - kMaxAuditRows : 0;
  for (size_t index = first; index < lines.size(); ++index) {
    std::optional<base::DictValue> record =
        base::JSONReader::ReadDict(lines[index],
                                    base::JSON_PARSE_CHROMIUM_EXTENSIONS);
    if (!record) {
      continue;
    }
    base::DictValue row;
    if (const std::string* ts = record->FindString("ts")) {
      row.Set("ts", *ts);
    }
    if (const std::string* client = record->FindString("client")) {
      row.Set("client", *client);
    }
    if (const std::string* method = record->FindString("method")) {
      row.Set("method", *method);
    }
    if (const std::string* result = record->FindString("scope_result")) {
      row.Set("result", *result);
    }
    rows.Append(std::move(row));
  }
  return rows;
}

}  // namespace

control::ControlService* AhoiSettingsHandler::ControlEndpoint() const {
  if (!profile_ || profile_->IsOffTheRecord() ||
      !profile_->IsRegularProfile()) {
    return nullptr;
  }
  return control::ControlServiceFactory::GetForProfile(profile_);
}

base::DictValue AhoiSettingsHandler::BuildControlStatus(
    std::string_view action) const {
  base::DictValue result;
  result.Set("action", std::string(action));

  PrefService* prefs = profile_ ? profile_->GetPrefs() : nullptr;
  const bool enabled = prefs && control::IsControlEnabled(*prefs);
  result.Set("enabled", enabled);
  result.Set("silentExtensionInstall",
             prefs && control::IsSilentExtensionInstallAllowed(*prefs));

  control::ControlService* service = ControlEndpoint();
  const bool running = service && service->is_running();
  result.Set("running", running);
  result.Set("connectedClients",
             service && service->server()
                 ? service->server()->connected_client_count()
                 : 0);
  base::FilePath socket_path;
  if (running) {
    socket_path = service->socket_path();
  } else if (profile_) {
    socket_path = control::ControlSocketPath(profile_->GetPath());
  }
  result.Set("socketPath", socket_path.value());

  std::vector<control::ControlToken> tokens;
  if (prefs) {
    tokens = control::GetControlTokens(*prefs);
  }
  result.Set("tokenCount", static_cast<int>(tokens.size()));
  base::ListValue scopes;
  if (!tokens.empty()) {
    for (control::Scope scope : tokens.front().scopes.ToVector()) {
      scopes.Append(control::ScopeToString(scope));
    }
  }
  result.Set("scopes", std::move(scopes));

  base::FilePath audit_path;
  if (profile_) {
    audit_path = control::ControlAuditLog::AuditPathForProfile(
        profile_->GetPath());
  }
  result.Set("auditPath", audit_path.value());
  result.Set("audit", ReadAuditTail(audit_path));
  return result;
}

void AhoiSettingsHandler::PushControlStatus(std::string_view action) {
  AllowJavascript();
  FireWebUIListener("ahoi-control-status-changed",
                    base::Value(BuildControlStatus(action)));
}

void AhoiSettingsHandler::OnControlTokenStored(const std::string& token_id,
                                               bool stored) {
  if (stored) {
    return;
  }
  base::DictValue status = BuildControlStatus("keychainFailed");
  status.Set("error", KeychainFailureText());
  AllowJavascript();
  FireWebUIListener("ahoi-control-status-changed",
                    base::Value(std::move(status)));
}

void AhoiSettingsHandler::HandleGetControlStatus(const base::ListValue& args) {
  if (args.size() != 1 || !HasCallbackId(args) ||
      !IsAuthorizedSettingsPage()) {
    return;
  }
  AllowJavascript();
  ResolveJavascriptCallback(args.front(), BuildControlStatus("status"));
}

void AhoiSettingsHandler::HandleSetControlEnabled(
    const base::ListValue& args) {
  if (args.size() != 2 || !HasCallbackId(args) || !args[1].is_bool() ||
      !IsAuthorizedSettingsPage() || !profile_) {
    return;
  }
  PrefService* prefs = profile_->GetPrefs();
  const bool enabled = args[1].GetBool();
  base::DictValue result;
  result.Set("action", "enabled");

  if (!enabled) {
    // Turning the switch off removes the socket immediately; the token record
    // stays so the same client works again after re-enabling.
    if (control::IsControlEnabled(*prefs)) {
      control::SetControlEnabled(*prefs, false);
    }
    if (control::ControlService* service = ControlEndpoint()) {
      if (service->server()) {
        service->server()->DisconnectAllClients();
      }
    }
    result.Set("status", "disabled");
  } else {
    // Enabling without a settings-driven token would leave a socket nobody can
    // authenticate against, so provision exactly one read_structure token and
    // show it once. It comes before the switch, because the endpoint provisions
    // one of its own on start, which this page could not show.
    const bool needs_token = control::GetControlTokens(*prefs).empty();
    std::string token;
    if (needs_token) {
      token = control::CreateControlToken(
          *prefs, "AhoiBrowser control", {control::Scope::kReadStructure},
          base::BindOnce(&AhoiSettingsHandler::OnControlTokenStored,
                         weak_factory_.GetWeakPtr()));
    }
    if (!control::IsControlEnabled(*prefs)) {
      control::SetControlEnabled(*prefs, true);
    }
    result.Set("status", needs_token && token.empty() ? "denied" : "enabled");
    if (!token.empty()) {
      result.Set("token", token);
    }
  }

  base::DictValue status = BuildControlStatus("enabled");
  for (auto entry : status) {
    result.Set(entry.first, entry.second.Clone());
  }
  AllowJavascript();
  ResolveJavascriptCallback(args.front(), result);
  PushControlStatus("enabled");
}

// The opt-in for `extension.install` without Chromium's permission prompt. Only
// this authorized settings page writes it; the control surface only reads it.
void AhoiSettingsHandler::HandleSetControlSilentInstall(
    const base::ListValue& args) {
  if (args.size() != 2 || !HasCallbackId(args) || !args[1].is_bool() ||
      !IsAuthorizedSettingsPage() || !profile_) {
    return;
  }
  control::SetSilentExtensionInstallAllowed(*profile_->GetPrefs(),
                                            args[1].GetBool());
  AllowJavascript();
  ResolveJavascriptCallback(args.front(), BuildControlStatus("silentInstall"));
  PushControlStatus("silentInstall");
}

void AhoiSettingsHandler::HandleRotateControlToken(
    const base::ListValue& args) {
  if (args.size() != 1 || !HasCallbackId(args) || !IsAuthorizedSettingsPage() ||
      !profile_) {
    return;
  }
  PrefService* prefs = profile_->GetPrefs();
  base::DictValue result;
  result.Set("action", "rotated");

  const std::vector<control::ControlToken> existing =
      control::GetControlTokens(*prefs);
  control::ScopeSet scopes{control::Scope::kReadStructure};
  if (!existing.empty()) {
    scopes = existing.front().scopes;
    for (const control::ControlToken& token : existing) {
      control::RevokeControlToken(*prefs, token.id);
    }
  }
  if (control::ControlService* service = ControlEndpoint();
      service && service->server()) {
    service->server()->DisconnectAllClients();
  }

  const std::string token = control::CreateControlToken(
      *prefs, "AhoiBrowser control", scopes,
      base::BindOnce(&AhoiSettingsHandler::OnControlTokenStored,
                     weak_factory_.GetWeakPtr()));
  result.Set("status", token.empty() ? "denied" : "rotated");
  if (!token.empty()) {
    result.Set("token", token);
  }
  base::DictValue status = BuildControlStatus("rotated");
  for (auto entry : status) {
    result.Set(entry.first, entry.second.Clone());
  }
  AllowJavascript();
  ResolveJavascriptCallback(args.front(), result);
  PushControlStatus("rotated");
}

void AhoiSettingsHandler::HandleSetControlScope(const base::ListValue& args) {
  if (args.size() != 3 || !HasCallbackId(args) || !args[1].is_string() ||
      !args[2].is_bool() || !IsAuthorizedSettingsPage() || !profile_) {
    return;
  }
  PrefService* prefs = profile_->GetPrefs();
  const std::string* name = args[1].GetIfString();
  std::optional<control::Scope> scope =
      name ? control::ScopeFromString(*name) : std::nullopt;
  const std::vector<control::ControlToken> tokens =
      control::GetControlTokens(*prefs);

  std::string status = "denied";
  if (scope && !tokens.empty()) {
    control::ScopeSet scopes = tokens.front().scopes;
    if (args[2].GetBool()) {
      scopes.Add(*scope);
    } else {
      scopes.Remove(*scope);
    }
    if (scopes.empty()) {
      // A token without any scope could connect but do nothing; keep the
      // smallest usable grant instead of storing a dead token.
      status = "empty";
    } else if (control::SetControlTokenScopes(*prefs, tokens.front().id,
                                              scopes)) {
      status = "updated";
      // Open connections copied their scopes at handshake time.
      if (control::ControlService* service = ControlEndpoint();
          service && service->server()) {
        service->server()->DisconnectAllClients();
      }
    }
  }

  base::DictValue result = BuildControlStatus("scope");
  result.Set("status", status);
  AllowJavascript();
  ResolveJavascriptCallback(args.front(), result);
  PushControlStatus("scope");
}

void AhoiSettingsHandler::HandleRevokeControlToken(
    const base::ListValue& args) {
  if (args.size() != 1 || !HasCallbackId(args) || !IsAuthorizedSettingsPage() ||
      !profile_) {
    return;
  }
  PrefService* prefs = profile_->GetPrefs();
  for (const control::ControlToken& token : control::GetControlTokens(*prefs)) {
    control::RevokeControlToken(*prefs, token.id);
  }
  if (control::ControlService* service = ControlEndpoint();
      service && service->server()) {
    service->server()->DisconnectAllClients();
  }
  base::DictValue result = BuildControlStatus("revoked");
  result.Set("status", "revoked");
  AllowJavascript();
  ResolveJavascriptCallback(args.front(), result);
  PushControlStatus("revoked");
}

void AhoiSettingsHandler::HandleDisconnectControlClients(
    const base::ListValue& args) {
  if (args.size() != 1 || !HasCallbackId(args) || !IsAuthorizedSettingsPage()) {
    return;
  }
  if (control::ControlService* service = ControlEndpoint();
      service && service->server()) {
    service->server()->DisconnectAllClients();
  }
  base::DictValue result = BuildControlStatus("disconnected");
  result.Set("status", "disconnected");
  AllowJavascript();
  ResolveJavascriptCallback(args.front(), result);
  PushControlStatus("disconnected");
}

}  // namespace ahoi::settings
