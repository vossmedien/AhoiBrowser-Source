// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#include "ahoi/browser/control/handlers/devtools_actions.h"

#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "ahoi/browser/developer_toolkit/developer_profile_store.h"
#include "ahoi/browser/developer_toolkit/developer_profile_types.h"
#include "ahoi/browser/developer_toolkit/developer_profile_validation.h"
#include "ahoi/browser/developer_toolkit/developer_secret_store.h"
#include "ahoi/browser/http_auth/http_auth_credential_service.h"
#include "ahoi/browser/http_auth/http_auth_credential_service_factory.h"
#include "base/strings/string_number_conversions.h"
#include "base/strings/utf_string_conversions.h"
#include "base/values.h"
#include "chrome/browser/devtools/devtools_window.h"
#include "chrome/browser/profiles/profile.h"
#include "components/prefs/pref_service.h"
#include "content/public/browser/web_contents.h"
#include "crypto/hash.h"
#include "net/http/http_auth.h"
#include "url/gurl.h"
#include "url/origin.h"

namespace ahoi::control::devtools_actions {
namespace {

// The origin whose Developer Toolkit profile a tab addresses, or nullopt for
// pages the toolkit cannot scope (WebUI, files, opaque origins).
std::optional<url::Origin> OriginForTab(content::WebContents* contents) {
  if (!contents) {
    return std::nullopt;
  }
  const url::Origin origin =
      url::Origin::Create(contents->GetLastCommittedURL());
  if (origin.opaque() || !origin.GetURL().SchemeIsHTTPOrHTTPS()) {
    return std::nullopt;
  }
  return origin;
}

base::DictValue RuleToValue(const DeveloperHeaderRule& rule) {
  base::DictValue value;
  value.Set("name", rule.name);
  const bool keychain_backed = !rule.secret_reference.empty();
  // The referenced secret never leaves the process; the client sees only that
  // this header is Keychain-backed.
  value.Set("value", keychain_backed ? std::string() : rule.value);
  if (keychain_backed) {
    value.Set("secretRef", true);
  }
  if (rule.action == DeveloperHeaderAction::kRemove) {
    value.Set("action", "remove");
  }
  return value;
}

base::ListValue RulesToValue(const std::vector<DeveloperHeaderRule>& rules) {
  base::ListValue headers;
  for (const DeveloperHeaderRule& rule : rules) {
    headers.Append(RuleToValue(rule));
  }
  return headers;
}

// Builds the replacement rule set for one origin from the schema's
// `[{pattern, headers:[{name, value}]}]`. Returns nullopt on success.
std::optional<ControlResult> ReadHeaderRules(
    const base::ListValue& rules,
    const url::Origin& origin,
    std::vector<DeveloperHeaderRule>* out) {
  size_t total_bytes = 0;
  for (const base::Value& raw_rule : rules) {
    if (!raw_rule.is_dict()) {
      return ControlResult::Error("invalid_params",
                                  "rules must contain objects");
    }
    const base::DictValue& rule = raw_rule.GetDict();
    if (const std::string* pattern = rule.FindString("pattern");
        pattern && !pattern->empty() && *pattern != origin.Serialize()) {
      return ControlResult::Error(
          "invalid_params",
          "pattern must be the tab's origin " + origin.Serialize());
    }
    const base::ListValue* headers = rule.FindList("headers");
    if (!headers) {
      return ControlResult::Error("invalid_params",
                                  "every rule needs a headers list");
    }
    for (const base::Value& raw_header : *headers) {
      if (!raw_header.is_dict()) {
        return ControlResult::Error("invalid_params",
                                    "headers must contain objects");
      }
      const base::DictValue& header = raw_header.GetDict();
      const std::string* name = header.FindString("name");
      const std::string* value = header.FindString("value");
      if (!name || !value || !IsValidDeveloperHeaderName(*name) ||
          !IsValidDeveloperHeaderValue(*value)) {
        return ControlResult::Error(
            "invalid_params",
            "header name and value must be valid and must not contain control "
            "characters");
      }
      for (const DeveloperHeaderRule& existing : *out) {
        if (existing.name == *name) {
          return ControlResult::Error("invalid_params",
                                      "duplicate header name " + *name);
        }
      }
      if (out->size() >= kMaxDeveloperHeaderRules) {
        return ControlResult::Error(
            "invalid_params",
            "at most " + base::NumberToString(kMaxDeveloperHeaderRules) +
                " header rules are allowed");
      }
      total_bytes += name->size() + value->size();
      if (total_bytes > kMaxDeveloperHeaderBytes) {
        return ControlResult::Error("invalid_params",
                                    "header rules exceed the size limit");
      }
      DeveloperHeaderRule built;
      built.name = *name;
      built.value = *value;
      out->push_back(std::move(built));
    }
  }
  return std::nullopt;
}

bool HasActiveSecretRule(const DeveloperProfile& profile) {
  return DeveloperProfileHasActiveHeaderSecretReferences(profile);
}

std::string ProfileNameFor(const url::Origin& origin) {
  std::string name = origin.host();
  if (name.empty()) {
    name = "origin";
  }
  if (name.size() > kMaxDeveloperProfileNameBytes) {
    name.resize(kMaxDeveloperProfileNameBytes);
  }
  return name;
}

// One redacted `{pattern, headers}` entry for an origin profile.
base::DictValue HeaderRuleEntry(const url::Origin& origin,
                                  const DeveloperProfile& profile) {
  base::DictValue entry;
  entry.Set("pattern", origin.Serialize());
  entry.Set("headers", RulesToValue(profile.header_rules));
  entry.Set("enabled", profile.header_rules_enabled);
  return entry;
}

std::string CredentialId(const HttpAuthCredentialMetadata& metadata) {
  std::string material = metadata.protection_space.SignonRealm();
  material.push_back('\n');
  material.append(base::UTF16ToUTF8(metadata.username));
  return base::HexEncodeLower(crypto::hash::Sha256(material));
}

}  // namespace

ControlResult OpenDevTools(content::WebContents* contents,
                           const ControlParams& params) {
  const std::string* tab_id = params.FindString("tabId");
  if (!tab_id || tab_id->empty()) {
    return ControlResult::Error("invalid_params", "tabId is required");
  }
  if (!contents) {
    return ControlResult::Error("not_found", "tab does not exist");
  }
  // The window itself is created asynchronously by the DevTools frontend; the
  // call reports that the request was accepted, like the menu entry does.
  DevToolsWindow::OpenDevToolsWindow(contents,
                                     DevToolsOpenedByAction::kUnknown);
  base::DictValue result;
  result.Set("ok", true);
  return ControlResult::Success(std::move(result));
}

ControlResult DeveloperHeaderRules(Profile* profile,
                                   content::WebContents* contents,
                                   const ControlParams& params) {
  if (!profile || !profile->GetPrefs()) {
    return ControlResult::Error("internal", "profile is unavailable");
  }
  if (profile->IsOffTheRecord()) {
    return ControlResult::Error(
        "unsupported",
        "Developer Toolkit overrides are not exposed for off-the-record "
        "profiles");
  }
  if (!profile->GetPrefs()->FindPreference(kDeveloperProfilesPref)) {
    return ControlResult::Error(
        "internal", "developer profiles are not registered in this profile");
  }
  PrefDeveloperProfileStore store(profile->GetPrefs(),
                                 /*is_off_the_record=*/false);
  const base::ListValue* requested_rules = params.FindList("rules");
  if (!requested_rules) {
    base::ListValue entries;
    const std::optional<url::Origin> origin = OriginForTab(contents);
    if (contents && !origin) {
      return ControlResult::Error(
          "unsupported", "header rules need an http(s) page in the tab");
    }
    if (origin) {
      const std::optional<DeveloperProfile> stored = store.Get(*origin);
      const DeveloperProfile value = stored ? *stored : DeveloperProfile();
      entries.Append(HeaderRuleEntry(*origin, value));
    } else {
      for (const url::Origin& stored_origin : store.ListOrigins()) {
        const std::optional<DeveloperProfile> stored = store.Get(stored_origin);
        if (stored) {
          entries.Append(HeaderRuleEntry(stored_origin, *stored));
        }
      }
    }
    base::DictValue result;
    result.Set("rules", std::move(entries));
    return ControlResult::Success(std::move(result));
  }
  // Replacing needs one exact origin: a control call must not rewrite rules of
  // origins the caller did not address.
  const std::optional<url::Origin> origin = OriginForTab(contents);
  if (!origin) {
    return ControlResult::Error(
        "unsupported",
        "replacing header rules needs a tab with an http(s) page; no global "
        "rule list exists");
  }
  DeveloperProfile value;
  if (const std::optional<DeveloperProfile> stored = store.Get(*origin)) {
    value = *stored;
  } else {
    value.name = ProfileNameFor(*origin);
  }
  if (HasActiveSecretRule(value)) {
    return ControlResult::Error(
        "conflict",
        "the origin has Keychain-backed header rules; the control surface "
        "never rewrites them");
  }
  std::vector<DeveloperHeaderRule> rules;
  if (std::optional<ControlResult> failure =
          ReadHeaderRules(*requested_rules, *origin, &rules)) {
    return *std::move(failure);
  }
  value.headers_persistent = true;
  value.headers_owner_token.clear();
  value.header_rules = std::move(rules);
  value.header_rules_enabled = true;
  if (!store.Set(*origin, value)) {
    return ControlResult::Error(
        "invalid_params",
        "the header rules were rejected by the Developer Toolkit validation");
  }
  base::DictValue entry = HeaderRuleEntry(*origin, value);
  base::ListValue entries;
  entries.Append(base::Value(std::move(entry)));
  base::DictValue result;
  result.Set("rules", std::move(entries));
  return ControlResult::Success(std::move(result));
}

ControlResult ListHttpAuthCredentials(Profile* profile,
                                      const ControlParams& params) {
  if (!profile) {
    return ControlResult::Error("internal", "profile is unavailable");
  }
  if (profile->IsOffTheRecord()) {
    return ControlResult::Error(
        "unsupported",
        "HTTP-auth credentials are not exposed for off-the-record profiles");
  }
  HttpAuthCredentialService* service =
      HttpAuthCredentialServiceFactory::GetForProfile(profile);
  if (!service) {
    return ControlResult::Error("internal",
                                "HTTP-auth credential service is unavailable");
  }
  base::ListValue credentials;
  for (const HttpAuthCredentialMetadata& metadata :
       service->GetMetadataSnapshot()) {
    base::DictValue entry;
    entry.Set("id", CredentialId(metadata));
    entry.Set("realm", metadata.protection_space.realm);
    entry.Set("username", base::UTF16ToUTF8(metadata.username));
    // Metadata only exists next to a stored PasswordStore entry, so the secret
    // is present; its value is never part of this snapshot.
    entry.Set("hasSecret", true);
    entry.Set("origin", metadata.protection_space.OriginUrl().spec());
    entry.Set("target", metadata.protection_space.target ==
                                net::HttpAuth::AUTH_PROXY
                            ? "proxy"
                            : "server");
    credentials.Append(std::move(entry));
  }
  base::DictValue result;
  result.Set("credentials", std::move(credentials));
  return ControlResult::Success(std::move(result));
}

ControlResult AddHttpAuthCredential(Profile* profile,
                                    const ControlParams& params) {
  const std::string* realm = params.FindString("realm");
  const std::string* username = params.FindString("username");
  const std::string* secret_ref = params.FindString("secretRef");
  if (!realm || realm->empty() || !username || username->empty() ||
      !secret_ref || secret_ref->empty()) {
    return ControlResult::Error(
        "invalid_params", "realm, username and secretRef are required");
  }
  return ControlResult::Error(
      "unsupported",
      "credentials are only stored after a challenge the network layer "
      "confirmed (RecordSuccessfulAuthentication); a control call never writes "
      "a secret");
}

ControlResult RemoveHttpAuthCredential(Profile* profile,
                                       const ControlParams& params) {
  const std::string* realm = params.FindString("realm");
  const std::string* username = params.FindString("username");
  if (!realm || realm->empty() || !username || username->empty()) {
    return ControlResult::Error("invalid_params",
                                "realm and username are required");
  }
  if (!profile) {
    return ControlResult::Error("internal", "profile is unavailable");
  }
  if (profile->IsOffTheRecord()) {
    return ControlResult::Error(
        "unsupported",
        "HTTP-auth credentials are not exposed for off-the-record profiles");
  }
  HttpAuthCredentialService* service =
      HttpAuthCredentialServiceFactory::GetForProfile(profile);
  if (!service) {
    return ControlResult::Error("internal",
                                "HTTP-auth credential service is unavailable");
  }
  const std::vector<HttpAuthCredentialMetadata> metadata =
      service->GetMetadataSnapshot();
  const HttpAuthCredentialMetadata* match = nullptr;
  for (const HttpAuthCredentialMetadata& entry : metadata) {
    if (entry.protection_space.realm != *realm ||
        base::UTF16ToUTF8(entry.username) != *username) {
      continue;
    }
    if (match) {
      return ControlResult::Error(
          "conflict",
          "realm and username match more than one origin; remove is ambiguous");
    }
    match = &entry;
  }
  if (!match) {
    return ControlResult::Error("not_found",
                                "no credential matches realm and username");
  }
  service->DeleteCredential(match->protection_space, match->username,
                            HttpAuthRequestContext::kRegular);
  base::DictValue result;
  result.Set("ok", true);
  return ControlResult::Success(std::move(result));
}

}  // namespace ahoi::control::devtools_actions
