// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#include "ahoi/browser/session/isolated_profile_registry.h"

#include <algorithm>
#include <utility>

#include "base/functional/function_ref.h"
#include "base/strings/utf_string_conversions.h"
#include "base/values.h"
#include "components/prefs/pref_registry_simple.h"
#include "components/prefs/pref_service.h"

namespace ahoi::session {

namespace {

constexpr char kDirKey[] = "profile_dir";
constexpr char kWorkspaceKey[] = "workspace_id";
constexpr char kNameKey[] = "name";
constexpr char kIconKey[] = "icon";
constexpr char kAccentKey[] = "accent_argb";
constexpr char kStateKey[] = "state";
constexpr char kSortKey[] = "sort_key";
constexpr char kProfileNameKey[] = "profile_name";
constexpr char kWorkspacesKey[] = "workspaces";
constexpr char kPendingKey[] = "pending";

// A plain directory base name: no separators, no parent references.
bool IsValidProfileDir(std::string_view dir) {
  return !dir.empty() && dir != "." && dir != ".." &&
         dir.find('/') == std::string_view::npos &&
         dir.find('\\') == std::string_view::npos;
}

// Stored as a double because ARGB exceeds int; it must be an exact 32-bit
// value. Returns false for a malformed value, leaves `out` empty when absent.
bool DecodeAccent(const base::DictValue& dict,
                  std::optional<uint32_t>* out) {
  const base::Value* accent = dict.Find(kAccentKey);
  if (!accent) {
    return true;
  }
  const std::optional<double> number = accent->GetIfDouble();
  if (!number || *number < 0 || *number > 0xFFFFFFFFu ||
      *number != static_cast<double>(static_cast<uint32_t>(*number))) {
    return false;
  }
  *out = static_cast<uint32_t>(*number);
  return true;
}

bool DecodeOptionalString(const base::DictValue& dict,
                          const char* key,
                          std::string* out) {
  const base::Value* value = dict.Find(key);
  if (!value) {
    return true;
  }
  if (!value->is_string()) {
    return false;
  }
  *out = value->GetString();
  return true;
}

std::optional<LinkedWorkspace> DecodeMember(const base::Value& value) {
  const base::DictValue* dict = value.GetIfDict();
  if (!dict) {
    return std::nullopt;
  }
  const std::string* id = dict->FindString(kWorkspaceKey);
  const std::string* name = dict->FindString(kNameKey);
  const std::string* icon = dict->FindString(kIconKey);
  if (!id || !name || !icon) {
    return std::nullopt;
  }
  LinkedWorkspace member{.workspace_id = base::Uuid::ParseLowercase(*id),
                         .name = base::UTF8ToUTF16(*name),
                         .icon = base::UTF8ToUTF16(*icon)};
  if (!member.workspace_id.is_valid() ||
      !DecodeOptionalString(*dict, kSortKey, &member.sort_key) ||
      !DecodeAccent(*dict, &member.accent_argb)) {
    return std::nullopt;
  }
  if (const base::Value* pending = dict->Find(kPendingKey)) {
    if (!pending->is_bool()) {
      return std::nullopt;
    }
    member.pending = pending->GetBool();
  }
  return member;
}

base::DictValue EncodeMember(const LinkedWorkspace& member) {
  base::DictValue dict;
  dict.Set(kWorkspaceKey, member.workspace_id.AsLowercaseString());
  dict.Set(kNameKey, base::UTF16ToUTF8(member.name));
  dict.Set(kIconKey, base::UTF16ToUTF8(member.icon));
  if (member.accent_argb) {
    dict.Set(kAccentKey, static_cast<double>(*member.accent_argb));
  }
  if (!member.sort_key.empty()) {
    dict.Set(kSortKey, member.sort_key);
  }
  if (member.pending) {
    dict.Set(kPendingKey, true);
  }
  return dict;
}

// ADR 0015 additions to an entry. A malformed value rejects the whole entry,
// like every other malformed field: an entry is never half understood.
bool DecodeLinkedFields(const base::DictValue& dict,
                        IsolatedProfileEntry* entry) {
  std::string profile_name;
  if (!DecodeOptionalString(dict, kProfileNameKey, &profile_name)) {
    return false;
  }
  entry->profile_name = base::UTF8ToUTF16(profile_name);
  if (const base::Value* members = dict.Find(kWorkspacesKey)) {
    if (!members->is_list()) {
      return false;
    }
    std::vector<LinkedWorkspace> decoded;
    std::set<base::Uuid> seen;
    for (const base::Value& value : members->GetList()) {
      std::optional<LinkedWorkspace> member = DecodeMember(value);
      if (!member || !seen.insert(member->workspace_id).second) {
        return false;
      }
      decoded.push_back(std::move(*member));
    }
    entry->workspaces = std::move(decoded);
  }
  return true;
}

std::optional<IsolatedProfileEntry> Decode(const base::Value& value) {
  const base::DictValue* dict = value.GetIfDict();
  if (!dict) {
    return std::nullopt;
  }
  const std::string* dir = dict->FindString(kDirKey);
  const std::string* workspace = dict->FindString(kWorkspaceKey);
  const std::string* name = dict->FindString(kNameKey);
  const std::string* icon = dict->FindString(kIconKey);
  const std::optional<int> state = dict->FindInt(kStateKey);
  if (!dir || !IsValidProfileDir(*dir) || !workspace || !name || !icon ||
      !state || *state < static_cast<int>(IsolatedProfileState::kCreating) ||
      *state > static_cast<int>(IsolatedProfileState::kConverting)) {
    return std::nullopt;
  }
  IsolatedProfileEntry entry{
      .profile_dir = *dir,
      .workspace_id = base::Uuid::ParseLowercase(*workspace),
      .name = base::UTF8ToUTF16(*name),
      .icon = base::UTF8ToUTF16(*icon),
      .state = static_cast<IsolatedProfileState>(*state),
  };
  if (!entry.workspace_id.is_valid()) {
    return std::nullopt;
  }
  if (!DecodeOptionalString(*dict, kSortKey, &entry.sort_key) ||
      !DecodeAccent(*dict, &entry.accent_argb) ||
      !DecodeLinkedFields(*dict, &entry)) {
    return std::nullopt;
  }
  return entry;
}

// Writes `entry` into `dict`, keeping keys this version does not know. The
// 1:1 form writes exactly the keys it always wrote (V6-AK8).
void WriteInto(const IsolatedProfileEntry& entry, base::DictValue& dict) {
  dict.Set(kDirKey, entry.profile_dir);
  dict.Set(kWorkspaceKey, entry.workspace_id.AsLowercaseString());
  dict.Set(kNameKey, base::UTF16ToUTF8(entry.name));
  dict.Set(kIconKey, base::UTF16ToUTF8(entry.icon));
  if (entry.accent_argb) {
    dict.Set(kAccentKey, static_cast<double>(*entry.accent_argb));
  } else {
    dict.Remove(kAccentKey);
  }
  dict.Set(kStateKey, static_cast<int>(entry.state));
  if (!entry.sort_key.empty()) {
    dict.Set(kSortKey, entry.sort_key);
  } else {
    dict.Remove(kSortKey);
  }
  if (!entry.profile_name.empty()) {
    dict.Set(kProfileNameKey, base::UTF16ToUTF8(entry.profile_name));
  } else {
    dict.Remove(kProfileNameKey);
  }
  if (entry.workspaces) {
    base::ListValue members;
    for (const LinkedWorkspace& member : *entry.workspaces) {
      members.Append(EncodeMember(member));
    }
    dict.Set(kWorkspacesKey, std::move(members));
  } else {
    dict.Remove(kWorkspacesKey);
  }
}

base::DictValue Encode(const IsolatedProfileEntry& entry) {
  base::DictValue dict;
  WriteInto(entry, dict);
  return dict;
}

// Brings `entry` into its canonical stored form: a Profile whose only,
// non-pending member is its founding Workspace uses the 1:1 form; any other
// membership keeps the explicit list, and the top-level presentation mirrors
// the first member so readers written before ADR 0015 still show one.
void Canonicalize(IsolatedProfileEntry& entry) {
  if (!entry.workspaces) {
    return;
  }
  if (entry.workspaces->empty()) {
    return;
  }
  const LinkedWorkspace& first = entry.workspaces->front();
  if (entry.workspaces->size() == 1 && !first.pending &&
      first.workspace_id == entry.workspace_id &&
      (entry.profile_name.empty() || entry.profile_name == first.name)) {
    entry.name = first.name;
    entry.icon = first.icon;
    entry.accent_argb = first.accent_argb;
    entry.sort_key = first.sort_key;
    entry.profile_name.clear();
    entry.workspaces.reset();
    return;
  }
  if (!first.pending) {
    entry.name = first.name;
    entry.icon = first.icon;
    entry.accent_argb = first.accent_argb;
    entry.sort_key = first.sort_key;
  }
}

// A Workspace is carried by one Profile at a time. Only settled claims
// count: a pending member or an entry still receiving a converted Workspace
// is a hand-over in progress, during which the source keeps its claim until
// the target finished (FinishIsolatedProfileMember()).
bool IsSettledClaim(const IsolatedProfileEntry& entry,
                    const LinkedWorkspace& member) {
  return !member.pending &&
         (entry.state == IsolatedProfileState::kCreating ||
          entry.state == IsolatedProfileState::kActive);
}

// Workspaces settled in any entry other than `except_dir`.
std::set<base::Uuid> TakenIds(const std::vector<IsolatedProfileEntry>& entries,
                              std::string_view except_dir) {
  std::set<base::Uuid> taken;
  for (const IsolatedProfileEntry& entry : entries) {
    if (entry.profile_dir == except_dir) {
      continue;
    }
    for (const LinkedWorkspace& member : IsolatedProfileMembers(entry)) {
      if (IsSettledClaim(entry, member)) {
        taken.insert(member.workspace_id);
      }
    }
  }
  return taken;
}

// Members must be valid and unique; a settled member must not be settled
// in another entry.
bool HasValidMembers(const IsolatedProfileEntry& entry,
                     const std::set<base::Uuid>& taken) {
  std::set<base::Uuid> members;
  for (const LinkedWorkspace& member : IsolatedProfileMembers(entry)) {
    if (!member.workspace_id.is_valid() || member.name.empty() ||
        !members.insert(member.workspace_id).second ||
        (IsSettledClaim(entry, member) &&
         taken.contains(member.workspace_id))) {
      return false;
    }
  }
  return true;
}

bool CanWrite(const PrefService* local_state) {
  return local_state && local_state->FindPreference(kIsolatedProfilesPref) &&
         !local_state->IsManagedPreference(kIsolatedProfilesPref);
}

}  // namespace

std::vector<LinkedWorkspace> IsolatedProfileMembers(
    const IsolatedProfileEntry& entry) {
  if (entry.workspaces) {
    return *entry.workspaces;
  }
  return {LinkedWorkspace{.workspace_id = entry.workspace_id,
                          .name = entry.name,
                          .icon = entry.icon,
                          .accent_argb = entry.accent_argb,
                          .sort_key = entry.sort_key}};
}

std::vector<LinkedWorkspace> OpenableIsolatedProfileMembers(
    const IsolatedProfileEntry& entry) {
  std::vector<LinkedWorkspace> members = IsolatedProfileMembers(entry);
  std::erase_if(members,
                [](const LinkedWorkspace& member) { return member.pending; });
  return members;
}

std::u16string IsolatedProfileName(const IsolatedProfileEntry& entry) {
  return entry.profile_name.empty() ? entry.name : entry.profile_name;
}

void RegisterIsolatedProfileLocalState(PrefRegistrySimple* registry) {
  registry->RegisterListPref(kIsolatedProfilesPref);
  registry->RegisterStringPref(kPresentedProfileDirPref, std::string());
}

std::vector<IsolatedProfileEntry> GetIsolatedProfiles(
    const PrefService* local_state) {
  std::vector<IsolatedProfileEntry> entries;
  if (!local_state || !local_state->FindPreference(kIsolatedProfilesPref)) {
    return entries;
  }
  for (const base::Value& value :
       local_state->GetList(kIsolatedProfilesPref)) {
    if (std::optional<IsolatedProfileEntry> entry = Decode(value)) {
      entries.push_back(std::move(*entry));
    }
  }
  return entries;
}

std::optional<IsolatedProfileEntry> FindIsolatedProfile(
    const PrefService* local_state,
    std::string_view profile_dir) {
  for (IsolatedProfileEntry& entry : GetIsolatedProfiles(local_state)) {
    if (entry.profile_dir == profile_dir) {
      return std::move(entry);
    }
  }
  return std::nullopt;
}

std::optional<IsolatedProfileEntry> FindIsolatedProfileByWorkspaceId(
    const PrefService* local_state,
    const base::Uuid& workspace_id) {
  if (!workspace_id.is_valid()) {
    return std::nullopt;
  }
  // During a hand-over the settled claim wins over the pending one.
  std::optional<IsolatedProfileEntry> pending;
  for (IsolatedProfileEntry& entry : GetIsolatedProfiles(local_state)) {
    for (const LinkedWorkspace& member : IsolatedProfileMembers(entry)) {
      if (member.workspace_id != workspace_id) {
        continue;
      }
      if (IsSettledClaim(entry, member)) {
        return std::move(entry);
      }
      if (!pending) {
        pending = entry;
      }
    }
  }
  return pending;
}

std::optional<IsolatedProfileEntry> FindIsolatedProfileByProfileId(
    const PrefService* local_state,
    const base::Uuid& profile_id) {
  if (!profile_id.is_valid()) {
    return std::nullopt;
  }
  for (IsolatedProfileEntry& entry : GetIsolatedProfiles(local_state)) {
    if (entry.workspace_id == profile_id) {
      return std::move(entry);
    }
  }
  return std::nullopt;
}

bool AddIsolatedProfile(PrefService* local_state,
                        const IsolatedProfileEntry& entry) {
  if (!CanWrite(local_state) || !IsValidProfileDir(entry.profile_dir) ||
      !entry.workspace_id.is_valid() || entry.name.empty()) {
    return false;
  }
  const std::vector<IsolatedProfileEntry> existing =
      GetIsolatedProfiles(local_state);
  // The Profile id keys a sync zone; two entries never share it. A pending
  // claim is allowed while its Workspace is still settled elsewhere.
  if (std::ranges::any_of(existing, [&entry](const IsolatedProfileEntry& e) {
        return e.profile_dir == entry.profile_dir ||
               e.workspace_id == entry.workspace_id;
      }) ||
      !HasValidMembers(entry, TakenIds(existing, std::string_view()))) {
    return false;
  }
  IsolatedProfileEntry stored = entry;
  Canonicalize(stored);
  base::ListValue list = local_state->GetList(kIsolatedProfilesPref).Clone();
  list.Append(Encode(stored));
  local_state->SetList(kIsolatedProfilesPref, std::move(list));
  return true;
}

namespace {

// Applies `mutate` to the entry of `profile_dir` and stores it canonically.
// `mutate` returns false to leave the registry unchanged. The result must not
// carry a Workspace another entry carries.
bool MutateEntry(
    PrefService* local_state,
    std::string_view profile_dir,
    base::FunctionRef<bool(IsolatedProfileEntry&)> mutate) {
  if (!CanWrite(local_state)) {
    return false;
  }
  const std::set<base::Uuid> taken =
      TakenIds(GetIsolatedProfiles(local_state), profile_dir);
  base::ListValue list = local_state->GetList(kIsolatedProfilesPref).Clone();
  for (base::Value& value : list) {
    std::optional<IsolatedProfileEntry> entry = Decode(value);
    if (!entry || entry->profile_dir != profile_dir) {
      continue;
    }
    if (!mutate(*entry) || !HasValidMembers(*entry, taken)) {
      return false;
    }
    Canonicalize(*entry);
    WriteInto(*entry, value.GetDict());
    local_state->SetList(kIsolatedProfilesPref, std::move(list));
    return true;
  }
  return false;
}

// Switches a 1:1 entry to the explicit list. The Profile keeps the name it
// was shown under, so renaming or removing its founding Workspace later does
// not rename the Profile.
void MaterializeMembers(IsolatedProfileEntry& entry) {
  if (entry.profile_name.empty()) {
    entry.profile_name = IsolatedProfileName(entry);
  }
  if (!entry.workspaces) {
    entry.workspaces = IsolatedProfileMembers(entry);
  }
}

}  // namespace

bool AddWorkspaceToIsolatedProfile(PrefService* local_state,
                                   std::string_view profile_dir,
                                   const LinkedWorkspace& workspace) {
  return MutateEntry(
      local_state, profile_dir, [&workspace](IsolatedProfileEntry& entry) {
        if (entry.state == IsolatedProfileState::kDeleting) {
          return false;
        }
        MaterializeMembers(entry);
        entry.workspaces->push_back(workspace);
        return true;
      });
}

bool RemoveWorkspaceFromIsolatedProfile(PrefService* local_state,
                                        std::string_view profile_dir,
                                        const base::Uuid& workspace_id) {
  return MutateEntry(
      local_state, profile_dir, [&workspace_id](IsolatedProfileEntry& entry) {
        MaterializeMembers(entry);
        return std::erase_if(*entry.workspaces,
                             [&workspace_id](const LinkedWorkspace& member) {
                               return member.workspace_id == workspace_id;
                             }) > 0;
      });
}

bool SetIsolatedProfileMembers(PrefService* local_state,
                               std::string_view profile_dir,
                               std::vector<LinkedWorkspace> members) {
  // A Workspace settled in another Profile stays there; the tree that still
  // lists it is a stale copy (sync membership rule, ADR 0015).
  const std::set<base::Uuid> taken =
      TakenIds(GetIsolatedProfiles(local_state), profile_dir);
  std::erase_if(members, [&taken](const LinkedWorkspace& member) {
    return !member.pending && taken.contains(member.workspace_id);
  });
  return MutateEntry(
      local_state, profile_dir, [&members](IsolatedProfileEntry& entry) {
        if (IsolatedProfileMembers(entry) == members) {
          return false;
        }
        // A 1:1 Profile is named after its Workspace and follows a rename;
        // only a second Workspace fixes the name it had then.
        const bool one_to_one = members.size() == 1 && !members[0].pending &&
                                members[0].workspace_id == entry.workspace_id;
        if (entry.profile_name.empty() && !one_to_one) {
          entry.profile_name = IsolatedProfileName(entry);
        }
        entry.workspaces = std::move(members);
        return true;
      });
}

bool FinishIsolatedProfileMember(PrefService* local_state,
                                 std::string_view profile_dir,
                                 const base::Uuid& workspace_id) {
  return MutateEntry(
      local_state, profile_dir, [&workspace_id](IsolatedProfileEntry& entry) {
        MaterializeMembers(entry);
        for (LinkedWorkspace& member : *entry.workspaces) {
          if (member.workspace_id == workspace_id && member.pending) {
            member.pending = false;
            return true;
          }
        }
        return false;
      });
}

bool SetIsolatedProfileName(PrefService* local_state,
                            std::string_view profile_dir,
                            std::u16string profile_name) {
  if (profile_name.empty()) {
    return false;
  }
  return MutateEntry(
      local_state, profile_dir, [&profile_name](IsolatedProfileEntry& entry) {
        MaterializeMembers(entry);
        entry.profile_name = std::move(profile_name);
        return true;
      });
}

bool SetIsolatedProfileState(PrefService* local_state,
                             std::string_view profile_dir,
                             IsolatedProfileState state) {
  if (!CanWrite(local_state)) {
    return false;
  }
  base::ListValue list = local_state->GetList(kIsolatedProfilesPref).Clone();
  for (base::Value& value : list) {
    std::optional<IsolatedProfileEntry> entry = Decode(value);
    if (entry && entry->profile_dir == profile_dir) {
      value.GetDict().Set(kStateKey, static_cast<int>(state));
      local_state->SetList(kIsolatedProfilesPref, std::move(list));
      return true;
    }
  }
  return false;
}

bool RemoveIsolatedProfile(PrefService* local_state,
                           std::string_view profile_dir) {
  if (!CanWrite(local_state)) {
    return false;
  }
  base::ListValue list = local_state->GetList(kIsolatedProfilesPref).Clone();
  const size_t removed = list.EraseIf([profile_dir](const base::Value& value) {
    const std::optional<IsolatedProfileEntry> entry = Decode(value);
    return entry && entry->profile_dir == profile_dir;
  });
  if (removed) {
    local_state->SetList(kIsolatedProfilesPref, std::move(list));
  }
  return removed > 0;
}

std::vector<std::string> RemoveIsolatedProfilesNotIn(
    PrefService* local_state,
    const std::set<std::string>& existing_profile_dirs) {
  std::vector<std::string> removed;
  if (!CanWrite(local_state)) {
    return removed;
  }
  for (const IsolatedProfileEntry& entry : GetIsolatedProfiles(local_state)) {
    if (!existing_profile_dirs.contains(entry.profile_dir)) {
      removed.push_back(entry.profile_dir);
    }
  }
  for (const std::string& dir : removed) {
    RemoveIsolatedProfile(local_state, dir);
  }
  return removed;
}

std::vector<std::string> UnregisteredIsolatedProfileDirs(
    const PrefService* local_state,
    const std::set<std::string>& existing_profile_dirs) {
  std::vector<std::string> dirs;
  for (const IsolatedProfileEntry& entry : GetIsolatedProfiles(local_state)) {
    if (entry.state != IsolatedProfileState::kActive &&
        !existing_profile_dirs.contains(entry.profile_dir)) {
      dirs.push_back(entry.profile_dir);
    }
  }
  return dirs;
}

}  // namespace ahoi::session
