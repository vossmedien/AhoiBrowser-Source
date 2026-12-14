// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#include "ahoi/browser/control/control_prefs.h"

#include <array>
#include <utility>

#include "base/base64url.h"
#include "base/containers/span.h"
#include "base/files/file.h"
#include "base/files/file_util.h"
#include "base/functional/bind.h"
#include "base/json/json_writer.h"
#include "base/rand_util.h"
#include "base/strings/string_util.h"
#include "base/task/thread_pool.h"
#include "base/uuid.h"
#include "base/values.h"
#include "build/build_config.h"
#include "components/prefs/pref_service.h"
#include "components/prefs/scoped_user_pref_update.h"
#include "components/sync_preferences/pref_service_syncable.h"
#include "base/logging.h"
#include "base/memory/ref_counted.h"
#include "crypto/hash.h"
#include "crypto/secure_util.h"

#if BUILDFLAG(IS_MAC)
#include <CoreFoundation/CoreFoundation.h>
#include <Security/Security.h>

#include "base/apple/scoped_cftyperef.h"
#endif

namespace ahoi::control {

namespace {

// Null outside tests; the login keychain is the only production store.
constinit TokenStoreFunction g_token_store_for_testing = nullptr;

bool StoreToken(const std::string& id, const std::string& plaintext) {
  return g_token_store_for_testing
             ? g_token_store_for_testing(id, plaintext)
             : StoreTokenInKeychain(id, plaintext);
}

// A name in the audit never exceeds `limit` bytes and never splits a UTF-8
// sequence. An unauthenticated client controls these strings, so they are cut
// here, where every record passes, rather than at each call site.
std::string BoundedAuditName(std::string_view name, size_t limit) {
  std::string bounded;
  base::TruncateUTF8ToByteSize(std::string(name), limit, &bounded);
  return bounded;
}

// Reads one stored record. A record without a hash is no token.
std::optional<ControlToken> ParseControlToken(std::string_view id,
                                              const base::DictValue& record) {
  const std::string* token_hash = record.FindString(kTokenHashKey);
  if (!token_hash || token_hash->empty()) {
    return std::nullopt;
  }

  ControlToken token;
  token.id = id;
  token.token_hash = *token_hash;
  if (const std::string* label = record.FindString(kTokenLabelKey)) {
    token.label = *label;
  }
  if (const base::ListValue* scopes = record.FindList(kTokenScopesKey)) {
    for (const base::Value& scope_value : *scopes) {
      const std::string* name = scope_value.GetIfString();
      if (std::optional<Scope> scope =
              name ? ScopeFromString(*name) : std::nullopt) {
        token.scopes.Add(*scope);
      }
    }
  }
  if (std::optional<double> created = record.FindDouble(kTokenCreatedKey)) {
    token.created = base::Time::FromSecondsSinceUnixEpoch(*created);
  }
  return token;
}

}  // namespace

void SetTokenStoreForTesting(TokenStoreFunction store) {
  g_token_store_for_testing = store;
}

void RegisterProfilePrefs(user_prefs::PrefRegistrySyncable* registry) {
  // Off by default: without an explicit opt-in there is no socket, no token and
  // no way for another process to reach the browser.
  registry->RegisterBooleanPref(kControlEnabledPref, false);
  // Dictionary pref, not syncable content: token hashes stay device-local.
  registry->RegisterDictionaryPref(kControlTokensPref);
  // Device-local and off by default: installing without a prompt is a decision
  // for this Mac only, never something sync could switch on elsewhere.
  registry->RegisterBooleanPref(kControlSilentExtensionInstallPref, false);
}

bool IsControlEnabled(const PrefService& prefs) {
  return prefs.FindPreference(kControlEnabledPref) &&
         prefs.GetBoolean(kControlEnabledPref);
}

void SetControlEnabled(PrefService& prefs, bool enabled) {
  if (!prefs.FindPreference(kControlEnabledPref)) {
    return;
  }
  prefs.SetBoolean(kControlEnabledPref, enabled);
}

bool IsSilentExtensionInstallAllowed(const PrefService& prefs) {
  return prefs.FindPreference(kControlSilentExtensionInstallPref) &&
         prefs.GetBoolean(kControlSilentExtensionInstallPref);
}

void SetSilentExtensionInstallAllowed(PrefService& prefs, bool allowed) {
  if (!prefs.FindPreference(kControlSilentExtensionInstallPref)) {
    return;
  }
  prefs.SetBoolean(kControlSilentExtensionInstallPref, allowed);
}

base::FilePath ControlSocketPath(const base::FilePath& profile_path) {
  return profile_path.AppendASCII(kControlSocketFilename);
}

std::vector<ControlToken> GetControlTokens(const PrefService& prefs) {
  std::vector<ControlToken> tokens;
  if (!prefs.FindPreference(kControlTokensPref)) {
    return tokens;
  }

  const base::DictValue& stored = prefs.GetDict(kControlTokensPref);
  for (const auto entry : stored) {
    const base::DictValue* record = entry.second.GetIfDict();
    if (entry.first.empty() || !record) {
      continue;
    }
    if (std::optional<ControlToken> token =
            ParseControlToken(entry.first, *record)) {
      tokens.push_back(*std::move(token));
    }
  }
  return tokens;
}

std::optional<ControlToken> GetControlToken(const PrefService& prefs,
                                            std::string_view token_id) {
  if (token_id.empty() || !prefs.FindPreference(kControlTokensPref)) {
    return std::nullopt;
  }
  const base::DictValue* record =
      prefs.GetDict(kControlTokensPref).FindDict(token_id);
  return record ? ParseControlToken(token_id, *record) : std::nullopt;
}

std::string CreateControlToken(PrefService& prefs,
                               std::string_view label,
                               const ScopeSet& scopes,
                               TokenStoredCallback stored) {
  const PrefService::Preference* pref = prefs.FindPreference(kControlTokensPref);
  if (!pref || !pref->IsUserModifiable() || label.empty()) {
    return std::string();
  }

  std::string token = GenerateControlToken();
  if (token.empty()) {
    return std::string();
  }

  base::ListValue scope_list;
  for (Scope scope : scopes.ToVector()) {
    scope_list.Append(ScopeToString(scope));
  }

  const std::string token_id =
      base::Uuid::GenerateRandomV4().AsLowercaseString();
  base::DictValue record;
  record.Set(kTokenLabelKey, std::string(label));
  record.Set(kTokenHashKey, HashControlToken(token));
  record.Set(kTokenScopesKey, std::move(scope_list));
  record.Set(kTokenCreatedKey, base::Time::Now().InSecondsFSinceUnixEpoch());

  ScopedDictPrefUpdate update(prefs, kControlTokensPref);
  update->Set(token_id, std::move(record));
  // The plaintext lives in the keychain; a failed keychain write still returns
  // the token so the settings UI can show it once, and `stored` tells the caller.
  // The login keychain is blocking I/O and the settings handler runs on the UI
  // thread, where blocking is forbidden. The plaintext is already returned to
  // the caller, so only the keychain write is deferred.
  base::ThreadPool::PostTaskAndReplyWithResult(
      FROM_HERE, {base::TaskPriority::USER_VISIBLE, base::MayBlock()},
      base::BindOnce(&StoreToken, token_id, token),
      base::BindOnce(
          [](std::string id, TokenStoredCallback stored, bool ok) {
            if (!ok) {
              LOG(ERROR) << "control: the keychain did not store token " << id;
            }
            if (stored) {
              std::move(stored).Run(id, ok);
            }
          },
          token_id, std::move(stored)));
  return token;
}

bool RevokeControlToken(PrefService& prefs, std::string_view token_id) {
  const PrefService::Preference* pref = prefs.FindPreference(kControlTokensPref);
  if (!pref || !pref->IsUserModifiable() || token_id.empty()) {
    return false;
  }
  const bool removed = [&] {
    ScopedDictPrefUpdate update(prefs, kControlTokensPref);
    return update->Remove(token_id);
  }();
  base::ThreadPool::PostTask(
      FROM_HERE, {base::TaskPriority::USER_VISIBLE, base::MayBlock()},
      base::BindOnce(
          [](std::string id) { (void)DeleteTokenFromKeychain(id); },
          std::string(token_id)));
  return removed;
}

bool SetControlTokenScopes(PrefService& prefs,
                           std::string_view token_id,
                           const ScopeSet& scopes) {
  const PrefService::Preference* pref = prefs.FindPreference(kControlTokensPref);
  if (!pref || !pref->IsUserModifiable() || token_id.empty()) {
    return false;
  }
  base::ListValue scope_list;
  for (Scope scope : scopes.ToVector()) {
    scope_list.Append(ScopeToString(scope));
  }
  ScopedDictPrefUpdate update(prefs, kControlTokensPref);
  base::DictValue* record = update->FindDict(token_id);
  if (!record) {
    return false;
  }
  record->Set(kTokenScopesKey, std::move(scope_list));
  return true;
}

std::optional<ControlToken> AuthenticateControlToken(
    const PrefService& prefs,
    std::string_view token) {
  if (token.size() < kMinimumTokenLength) {
    return std::nullopt;
  }

  const std::string presented = HashControlToken(token);
  for (const ControlToken& candidate : GetControlTokens(prefs)) {
    if (crypto::SecureMemEqual(base::as_byte_span(candidate.token_hash),
                               base::as_byte_span(presented))) {
      return candidate;
    }
  }
  return std::nullopt;
}

std::string GenerateControlToken() {
  std::array<uint8_t, 32> bytes;
  base::RandBytes(bytes);

  std::string token;
  base::Base64UrlEncode(bytes, base::Base64UrlEncodePolicy::OMIT_PADDING,
                        &token);
  return token;
}

#if BUILDFLAG(IS_MAC)
namespace {

base::apple::ScopedCFTypeRef<CFStringRef> ToCFString(std::string_view value) {
  return base::apple::ScopedCFTypeRef<CFStringRef>(CFStringCreateWithBytes(
      kCFAllocatorDefault, reinterpret_cast<const UInt8*>(value.data()),
      static_cast<CFIndex>(value.size()), kCFStringEncodingUTF8,
      /*isExternalRepresentation=*/false));
}

// Class, service and account of one token item; no secret material.
base::apple::ScopedCFTypeRef<CFDictionaryRef> TokenQuery(
    std::string_view token_id) {
  base::apple::ScopedCFTypeRef<CFStringRef> service =
      ToCFString(kControlKeychainService);
  base::apple::ScopedCFTypeRef<CFStringRef> account = ToCFString(token_id);
  if (!service || !account) {
    return base::apple::ScopedCFTypeRef<CFDictionaryRef>();
  }
  const void* keys[] = {kSecClass, kSecAttrService, kSecAttrAccount,
                        kSecAttrSynchronizable};
  const void* values[] = {kSecClassGenericPassword, service.get(),
                          account.get(), kCFBooleanFalse};
  return base::apple::ScopedCFTypeRef<CFDictionaryRef>(CFDictionaryCreate(
      kCFAllocatorDefault, keys, values, 4, &kCFTypeDictionaryKeyCallBacks,
      &kCFTypeDictionaryValueCallBacks));
}

}  // namespace
#endif  // BUILDFLAG(IS_MAC)

bool StoreTokenInKeychain(std::string_view token_id,
                          std::string_view token) {
#if BUILDFLAG(IS_MAC)
  if (token_id.empty() || token.empty()) {
    return false;
  }
  // Replace semantics: rotation keeps the account id and overwrites the item.
  // This runs on a blocking sequence (the caller posts it), so the delete stays
  // synchronous and the following add cannot race it.
  DeleteTokenFromKeychain(token_id);
  base::apple::ScopedCFTypeRef<CFDictionaryRef> query = TokenQuery(token_id);
  base::apple::ScopedCFTypeRef<CFDataRef> data(CFDataCreate(
      kCFAllocatorDefault, reinterpret_cast<const UInt8*>(token.data()),
      static_cast<CFIndex>(token.size())));
  if (!query || !data) {
    return false;
  }
  base::apple::ScopedCFTypeRef<CFMutableDictionaryRef> attributes(
      CFDictionaryCreateMutableCopy(kCFAllocatorDefault, 0, query.get()));
  if (!attributes) {
    return false;
  }
  CFDictionarySetValue(attributes.get(), kSecValueData, data.get());
  CFDictionarySetValue(attributes.get(), kSecAttrAccessible,
                       kSecAttrAccessibleWhenUnlockedThisDeviceOnly);
  return SecItemAdd(attributes.get(), nullptr) == errSecSuccess;
#else
  return false;
#endif
}

std::optional<std::string> ReadTokenFromKeychain(std::string_view token_id) {
#if BUILDFLAG(IS_MAC)
  if (token_id.empty()) {
    return std::nullopt;
  }
  base::apple::ScopedCFTypeRef<CFDictionaryRef> query = TokenQuery(token_id);
  if (!query) {
    return std::nullopt;
  }
  base::apple::ScopedCFTypeRef<CFMutableDictionaryRef> lookup(
      CFDictionaryCreateMutableCopy(kCFAllocatorDefault, 0, query.get()));
  if (!lookup) {
    return std::nullopt;
  }
  CFDictionarySetValue(lookup.get(), kSecReturnData, kCFBooleanTrue);
  CFDictionarySetValue(lookup.get(), kSecMatchLimit, kSecMatchLimitOne);

  CFTypeRef result = nullptr;
  if (SecItemCopyMatching(lookup.get(), &result) != errSecSuccess ||
      !result) {
    return std::nullopt;
  }
  base::apple::ScopedCFTypeRef<CFTypeRef> holder(result);
  if (CFGetTypeID(result) != CFDataGetTypeID()) {
    return std::nullopt;
  }
  CFDataRef data = static_cast<CFDataRef>(result);
  const CFIndex length = CFDataGetLength(data);
  if (length <= 0) {
    return std::nullopt;
  }
  return std::string(reinterpret_cast<const char*>(CFDataGetBytePtr(data)),
                     static_cast<size_t>(length));
#else
  return std::nullopt;
#endif
}

bool DeleteTokenFromKeychain(std::string_view token_id) {
#if BUILDFLAG(IS_MAC)
  if (token_id.empty()) {
    return false;
  }
  base::apple::ScopedCFTypeRef<CFDictionaryRef> query = TokenQuery(token_id);
  if (!query) {
    return false;
  }
  const OSStatus status = SecItemDelete(query.get());
  return status == errSecSuccess || status == errSecItemNotFound;
#else
  return false;
#endif
}

std::string HashControlToken(std::string_view token) {
  const std::array<uint8_t, crypto::hash::kSha256Size> digest =
      crypto::hash::Sha256(token);

  std::string encoded;
  base::Base64UrlEncode(digest, base::Base64UrlEncodePolicy::OMIT_PADDING,
                        &encoded);
  return encoded;
}

base::FilePath ControlAuditLog::AuditPathForProfile(
    const base::FilePath& profile_path) {
  return profile_path.AppendASCII(kControlAuditFilename);
}

std::string SerializeAuditRecord(const AuditRecord& record) {
  base::DictValue entry;
  entry.Set("ts", record.time.InSecondsFSinceUnixEpoch());
  entry.Set("client", record.client.empty()
                          ? std::string("-")
                          : BoundedAuditName(record.client,
                                             kMaxClientNameLength));
  entry.Set("method", BoundedAuditName(record.method, kMaxAuditNameBytes));
  entry.Set("scope_result", record.scope_result);
  entry.Set("revision", record.revision);
  base::ListValue params;
  for (const std::string& name : record.params) {
    if (params.size() == kMaxAuditParamNames) {
      break;
    }
    params.Append(BoundedAuditName(name, kMaxAuditNameBytes));
  }
  entry.Set("params", std::move(params));
  if (!record.error.empty()) {
    entry.Set("error", record.error);
  }

  std::string line = base::WriteJson(entry).value_or(std::string());
  if (!line.empty()) {
    line.push_back('\n');
  }
  return line;
}

// Lives on the audit writer sequence: every method runs there, so the open
// handle needs no lock. Reopened when the log rotates or when the path stops
// naming the open file.
class ControlAuditLog::Writer
    : public base::RefCountedThreadSafe<ControlAuditLog::Writer> {
 public:
  explicit Writer(base::FilePath path) : path_(std::move(path)) {}

  void Append(std::string line) {
    // The rotation below keeps the live file plus .1 and .2.
    static_assert(kMaxAuditFiles == 3, "audit rotation expects three files");
    // base::File exposes no inode, so "the path no longer names my handle" is
    // approximated by "the path is gone or its size differs from the handle".
    // One stat per record is the price; an external replacement that happens
    // to have exactly the same size stays undetected, which this diagnostics
    // log accepts. Without the check every later record would go to the
    // unlinked inode and the rest of the session would have no readable trail.
    base::File::Info on_disk;
    if (file_.IsValid() &&
        (!base::GetFileInfo(path_, &on_disk) ||
         on_disk.size != file_.GetLength())) {
      file_.Close();
    }
    if (file_.IsValid()) {
      const int64_t size = file_.GetLength();
      if (size >= 0 &&
          size + static_cast<int64_t>(line.size()) > kMaxAuditFileBytes) {
        file_.Close();
        Rotate();
      }
    }
    if (!file_.IsValid() && !Open()) {
      return;
    }
    file_.Seek(base::File::FROM_END, 0);
    file_.WriteAtCurrentPosAndCheck(base::as_byte_span(line));
  }

 private:
  friend class base::RefCountedThreadSafe<ControlAuditLog::Writer>;
  ~Writer() = default;

  void Rotate() {
    const base::FilePath first = path_.AddExtensionASCII("1");
    const base::FilePath second = path_.AddExtensionASCII("2");
    base::DeleteFile(second);
    if (base::PathExists(first)) {
      base::Move(first, second);
    }
    base::Move(path_, first);
  }

  bool Open() {
    // base::File cannot create with an explicit mode, so a freshly created log
    // exists under the process umask for the instant before the chmod below.
    // Accepted: the record holds parameter NAMES only, never a value, token or
    // page content, so the window exposes no secret. Setting the mode through
    // open(2) is the upgrade path if that ever changes.
    file_.Initialize(path_, base::File::FLAG_OPEN_ALWAYS |
                                base::File::FLAG_APPEND);
    if (!file_.IsValid()) {
      LOG(ERROR) << "control: cannot open the audit log " << path_.value()
                 << " error=" << file_.error_details();
      return false;
    }
#if BUILDFLAG(IS_POSIX)
    base::SetPosixFilePermissions(path_, 0600);
#endif
    return true;
  }

  const base::FilePath path_;
  base::File file_;
};

ControlAuditLog::ControlAuditLog(base::FilePath profile_path)
    : path_(AuditPathForProfile(profile_path)),
      // Not BEST_EFFORT: startup holds those back for seconds, and a browser
      // that ends in that window would lose calls it already answered.
      writer_(base::ThreadPool::CreateSequencedTaskRunner(
          {base::MayBlock(), base::TaskPriority::USER_VISIBLE,
           base::TaskShutdownBehavior::BLOCK_SHUTDOWN})),
      state_(base::MakeRefCounted<Writer>(path_)) {}

ControlAuditLog::~ControlAuditLog() {
  // The profile goes down on the UI thread. Without a pending Append, this
  // reference would be the last one and ~Writer would close the file right
  // here. Released on the writer sequence it runs after every record posted
  // before, so the last line is complete on disk.
  writer_->ReleaseSoon(FROM_HERE, std::move(state_));
}

void ControlAuditLog::Record(AuditRecord record) {
  std::string line = SerializeAuditRecord(record);
  if (line.empty()) {
    return;
  }
  writer_->PostTask(FROM_HERE, base::BindOnce(&Writer::Append, state_,
                                              std::move(line)));
}

}  // namespace ahoi::control
