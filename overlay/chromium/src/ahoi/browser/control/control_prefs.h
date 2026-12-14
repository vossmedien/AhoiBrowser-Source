// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#ifndef AHOI_BROWSER_CONTROL_CONTROL_PREFS_H_
#define AHOI_BROWSER_CONTROL_CONTROL_PREFS_H_

#include <cstddef>
#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "ahoi/browser/control/control_protocol.h"
#include "base/files/file_path.h"
#include "base/functional/callback.h"
#include "base/memory/ref_counted.h"
#include "base/task/sequenced_task_runner.h"
#include "base/time/time.h"

class PrefService;

namespace user_prefs {
class PrefRegistrySyncable;
}  // namespace user_prefs

namespace ahoi::control {

// The control surface is off until the user enables it in settings. While the
// pref is false no socket exists at all.
inline constexpr char kControlEnabledPref[] = "ahoi.control.enabled";
// Token records keyed by token id. A record holds the label, the scopes and the
// hash of the token; the plaintext token is never persisted anywhere.
inline constexpr char kControlTokensPref[] = "ahoi.control.tokens";
// Lets `extension.install` (admin scope, `confirm:true`) install the verified
// uBO Classic build or a Web Store extension without Chromium's permission
// prompt. Off by default; only the settings page turns it on.
inline constexpr char kControlSilentExtensionInstallPref[] =
    "ahoi.control.allow_silent_extension_install";

// Generic-password service under which clients find their token. The token
// itself never reaches prefs or a configuration file; only the hash is stored
// here, the plaintext lives in the login keychain.
inline constexpr char kControlKeychainService[] = "example.ahoibrowser.control";

inline constexpr char kTokenLabelKey[] = "label";
inline constexpr char kTokenHashKey[] = "hash";
inline constexpr char kTokenScopesKey[] = "scopes";
inline constexpr char kTokenCreatedKey[] = "created";

// One provisioned client token as stored in prefs. `token_hash` is
// base64url(SHA-256(token)) and is the only token material that reaches disk.
struct ControlToken {
  std::string id;
  std::string label;
  std::string token_hash;
  ScopeSet scopes;
  base::Time created;
};

void RegisterProfilePrefs(user_prefs::PrefRegistrySyncable* registry);

bool IsControlEnabled(const PrefService& prefs);
void SetControlEnabled(PrefService& prefs, bool enabled);

bool IsSilentExtensionInstallAllowed(const PrefService& prefs);
void SetSilentExtensionInstallAllowed(PrefService& prefs, bool allowed);

// Per-profile socket path, `<profil>/control.sock`. The server creates the
// socket only while control is enabled and removes it on shutdown.
base::FilePath ControlSocketPath(const base::FilePath& profile_path);

// One token record by id. Returns nullopt after revocation, which lets the
// server drop a connection whose token disappeared.
std::optional<ControlToken> GetControlToken(const PrefService& prefs,
                                            std::string_view token_id);

// All provisioned tokens in stable id order. Records that do not carry a hash
// or a valid id are skipped, so a damaged dictionary cannot authenticate.
std::vector<ControlToken> GetControlTokens(const PrefService& prefs);

// Told on the calling sequence whether the keychain took the plaintext.
using TokenStoredCallback =
    base::OnceCallback<void(const std::string& token_id, bool stored)>;

// Creates a 32-byte token, stores its hash in prefs and the plaintext in the
// keychain, and returns the plaintext once for the settings UI. Returns an
// empty string when the pref is not user-modifiable or the label is unusable.
// New tokens normally pass `{Scope::kReadStructure}`. The keychain write runs
// later; a failure is logged and reported through `stored`.
std::string CreateControlToken(PrefService& prefs,
                               std::string_view label,
                               const ScopeSet& scopes,
                               TokenStoredCallback stored = {});

// Replaces the login keychain for tests; null restores it.
using TokenStoreFunction = bool (*)(const std::string& token_id,
                                    const std::string& token);
void SetTokenStoreForTesting(TokenStoreFunction store);

// Removes the hash and the keychain item. Rotation is RevokeControlToken()
// followed by CreateControlToken().
//
// Revocation must also disconnect open clients: call
// ControlServer::DisconnectAllClients() after this (or after a rotation). The
// server independently revalidates the token on every call, so a removed record
// closes its connections even if that call is missed.
bool RevokeControlToken(PrefService& prefs, std::string_view token_id);

// Replaces the stored scope set of one token. Returns false for an unknown
// token id or a non-user-modifiable pref. Open connections keep the scopes they
// copied at handshake time, so callers that tighten a grant must also call
// ControlServer::DisconnectAllClients().
bool SetControlTokenScopes(PrefService& prefs,
                           std::string_view token_id,
                           const ScopeSet& scopes);

// Returns the matching token record or nullopt. Hashes are compared in
// constant time so a wrong token cannot be probed byte by byte.
std::optional<ControlToken> AuthenticateControlToken(const PrefService& prefs,
                                                     std::string_view token);

// Keychain storage of the plaintext token, account = token id. macOS uses a
// generic password with the service above; other platforms return false/nullopt
// and the UI keeps the one-time display only. StoreTokenInKeychain replaces an
// existing item, so rotation keeps the id.
bool StoreTokenInKeychain(std::string_view token_id, std::string_view token);
std::optional<std::string> ReadTokenFromKeychain(std::string_view token_id);
bool DeleteTokenFromKeychain(std::string_view token_id);

// 32 random bytes as unpadded base64url, i.e. 43 characters.
std::string GenerateControlToken();
// base64url(SHA-256(token)), unpadded. Deterministic and one-way.
std::string HashControlToken(std::string_view token);

inline constexpr char kControlAuditFilename[] = "control-audit.log";
inline constexpr int64_t kMaxAuditFileBytes = 1024 * 1024;
inline constexpr size_t kMaxAuditFiles = 3;

// What one audit record may carry of a name a client chose. The line is written
// for unauthenticated clients too, so a request cannot grow it past these.
inline constexpr size_t kMaxAuditNameBytes = 64;
inline constexpr size_t kMaxAuditParamNames = 32;

// One audited ACP call. `params` holds the parameter names only: values,
// tokens, cookies and page content never reach the log. `scope_result` is one
// of `ok`, `scope_denied`, `unauthorized` or `not_checked`.
struct AuditRecord {
  base::Time time;
  std::string client;
  std::string method;
  std::string scope_result;
  Revision revision = kInitialRevision;
  std::vector<std::string> params;
  std::string error;
};

// One JSONL line including the trailing newline, or an empty string when the
// record cannot be encoded.
std::string SerializeAuditRecord(const AuditRecord& record);

// Append-only audit trail in the profile directory: mode 0600, JSONL, rotates
// at 1 MiB and keeps at most three files. Writes run on a blocking sequence so
// the UI thread never touches the disk. The file is local diagnostics data and
// must stay out of sync, export and crash reports.
class ControlAuditLog {
 public:
  explicit ControlAuditLog(base::FilePath profile_path);
  ControlAuditLog(const ControlAuditLog&) = delete;
  ControlAuditLog& operator=(const ControlAuditLog&) = delete;
  ~ControlAuditLog();

  void Record(AuditRecord record);

  static base::FilePath AuditPathForProfile(
      const base::FilePath& profile_path);

 private:
  // Owns the open file on the writer sequence. Keeping one handle avoids a
  // second open of a file this process just created, which macOS answered with
  // access denied and which silently lost every record after the handshake.
  class Writer;

  const base::FilePath path_;
  const scoped_refptr<base::SequencedTaskRunner> writer_;
  // Released on `writer_` by the destructor (#92): the last reference closes
  // the file, and closing is blocking I/O the UI thread must not do.
  scoped_refptr<Writer> state_;
};

}  // namespace ahoi::control

#endif  // AHOI_BROWSER_CONTROL_CONTROL_PREFS_H_
