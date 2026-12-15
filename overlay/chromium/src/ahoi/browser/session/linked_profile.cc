// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#include "ahoi/browser/session/linked_profile.h"

#include <map>
#include <utility>

#include "base/strings/strcat.h"

namespace ahoi::session {

std::vector<LinkedWorkspace> MembersFromTree(
    const IsolatedProfileEntry& entry,
    const std::vector<tab_tree::Workspace>& tree) {
  std::map<base::Uuid, const tab_tree::Workspace*> live;
  for (const tab_tree::Workspace& workspace : tree) {
    if (!workspace.tombstone && workspace.id.is_valid() &&
        !workspace.name.empty()) {
      live.emplace(workspace.id, &workspace);
    }
  }
  std::vector<LinkedWorkspace> members;
  for (LinkedWorkspace member : IsolatedProfileMembers(entry)) {
    auto it = live.find(member.workspace_id);
    if (it == live.end()) {
      if (member.pending) {
        members.push_back(std::move(member));
      }
      continue;
    }
    member.name = it->second->name;
    member.icon = it->second->icon;
    member.accent_argb = it->second->accent_argb;
    members.push_back(std::move(member));
    live.erase(it);
  }
  // New Workspaces in tree order, so a reconcile is deterministic.
  for (const tab_tree::Workspace& workspace : tree) {
    if (live.contains(workspace.id)) {
      members.push_back({.workspace_id = workspace.id,
                         .name = workspace.name,
                         .icon = workspace.icon,
                         .accent_argb = workspace.accent_argb,
                         .sort_key = workspace.sort_key});
    }
  }
  return members;
}

std::vector<OpenableLinkedWorkspace> FlattenOpenableMembers(
    const std::vector<IsolatedProfileEntry>& entries) {
  std::vector<OpenableLinkedWorkspace> result;
  for (const IsolatedProfileEntry& entry : entries) {
    const std::u16string profile_name = IsolatedProfileName(entry);
    for (LinkedWorkspace& member : OpenableIsolatedProfileMembers(entry)) {
      result.push_back({.profile_dir = entry.profile_dir,
                        .profile_name = profile_name,
                        .workspace = std::move(member)});
    }
  }
  return result;
}

std::optional<LinkedWorkspace> FindOpenableMember(
    const IsolatedProfileEntry& entry,
    const base::Uuid& workspace_id) {
  for (LinkedWorkspace& member : OpenableIsolatedProfileMembers(entry)) {
    if (member.workspace_id == workspace_id) {
      return std::move(member);
    }
  }
  return std::nullopt;
}

LinkedWorkspaceDeletion PlanLinkedWorkspaceDeletion(
    const std::optional<IsolatedProfileEntry>& entry,
    const std::vector<tab_tree::Workspace>& tree,
    const base::Uuid& workspace_id) {
  if (!entry) {
    return LinkedWorkspaceDeletion::kStructureOnly;
  }
  for (const LinkedWorkspace& member : IsolatedProfileMembers(*entry)) {
    if (member.workspace_id != workspace_id) {
      return LinkedWorkspaceDeletion::kStructureOnly;
    }
  }
  for (const tab_tree::Workspace& workspace : tree) {
    if (!workspace.tombstone && workspace.id != workspace_id) {
      return LinkedWorkspaceDeletion::kKeepProfile;
    }
  }
  return LinkedWorkspaceDeletion::kDeleteProfile;
}

LinkedWorkspaceDeletion LimitToConfirmedDeletion(
    LinkedWorkspaceDeletion confirmed,
    LinkedWorkspaceDeletion current) {
  return current == LinkedWorkspaceDeletion::kDeleteProfile ? confirmed
                                                            : current;
}

std::u16string LinkedWorkspaceDeletionText(LinkedWorkspaceDeletion deletion,
                                           const std::u16string& profile_name,
                                           bool german) {
  if (deletion == LinkedWorkspaceDeletion::kDeleteProfile) {
    return german
               ? base::StrCat(
                     {u"Das ist der letzte Workspace des Profils „",
                      profile_name,
                      u"“: Das Profil wird mit ihm gelöscht. Sein Fenster "
                      u"wird geschlossen, und sein Verlauf, seine Passwörter, "
                      u"Erweiterungen, Anmeldungen und Websitedaten werden "
                      u"gelöscht."})
               : base::StrCat(
                     {u"This is the last Workspace of the profile “",
                      profile_name,
                      u"”: the profile is deleted with it. Its window "
                      u"closes, and its history, passwords, extensions, "
                      u"logins and site data are deleted."});
  }
  if (deletion == LinkedWorkspaceDeletion::kKeepProfile) {
    return german
               ? base::StrCat({u"Der Workspace wird aus dem Profil „",
                               profile_name, u"“ entfernt."})
               : base::StrCat({u"The Workspace is removed from the profile “",
                               profile_name, u"”."});
  }
  return german
             ? base::StrCat({u"Der Workspace wird aus dem Profil „",
                             profile_name,
                             u"“ entfernt. Verlauf, Passwörter, Erweiterungen "
                             u"und Anmeldungen des Profils bleiben für seine "
                             u"anderen Workspaces erhalten."})
             : base::StrCat({u"The Workspace is removed from the profile “",
                             profile_name,
                             u"”. The profile's history, passwords, "
                             u"extensions and logins stay for its other "
                             u"Workspaces."});
}

std::u16string KeptProfileHint(const std::u16string& menu_name, bool german) {
  return german
             ? base::StrCat(
                   {u"Das Profil bleibt mit Anmeldungen, Passwörtern und "
                    u"Verlauf erhalten, denn es enthält noch die Kopie eines "
                    u"Workspaces, der jetzt zu einem anderen Profil gehört. In "
                    u"der Workspace-Liste steht es danach nicht mehr. Du "
                    u"öffnest es in der Menüleiste unter „Profile“ › „",
                    menu_name,
                    u"“. Löschst du dort auch diesen Workspace, wird das "
                    u"Profil gelöscht."})
             : base::StrCat(
                   {u"The profile stays with its logins, passwords and "
                    u"history, because it still holds the copy of a Workspace "
                    u"that now belongs to another profile. It is no longer in "
                    u"the Workspace list. Open it in the menu bar under "
                    u"“Profiles” › “",
                    menu_name,
                    u"”. Deleting that Workspace there too deletes the "
                    u"profile."});
}

LinkedWorkspace FoundingWorkspace(const IsolatedProfileEntry& entry) {
  std::vector<LinkedWorkspace> members = IsolatedProfileMembers(entry);
  if (!members.empty()) {
    return std::move(members.front());
  }
  return {.workspace_id = entry.workspace_id,
          .name = entry.name,
          .icon = entry.icon,
          .accent_argb = entry.accent_argb,
          .sort_key = entry.sort_key};
}

std::u16string LinkWorkspaceConfirmation(
    const std::u16string& target_profile_name,
    const std::u16string& source_profile_name,
    bool source_profile_deleted,
    bool german) {
  std::u16string text =
      german
          ? base::StrCat(
                {u"Der Workspace zieht mit Ordnern, Reihenfolge, Splits und "
                 u"Archiv in das Profil „",
                 target_profile_name,
                 u"“ und teilt dort dessen Anmeldungen, Verlauf, Passwörter "
                 u"und Erweiterungen. Seine bisherigen Anmeldungen ziehen "
                 u"nicht mit; offene Tabs werden dort neu geöffnet."})
          : base::StrCat(
                {u"The Workspace moves with its folders, order, splits and "
                 u"archive into the profile “",
                 target_profile_name,
                 u"” and shares its logins, history, passwords and "
                 u"extensions there. Its current logins do not move; open "
                 u"tabs reopen there."});
  if (source_profile_deleted) {
    text += german
                ? base::StrCat({u" Er ist der letzte Workspace des Profils „",
                                source_profile_name,
                                u"“: Dieses Profil wird danach mit seinem "
                                u"Verlauf, seinen Passwörtern, Erweiterungen, "
                                u"Anmeldungen und Websitedaten gelöscht."})
                : base::StrCat({u" It is the last Workspace of the profile “",
                                source_profile_name,
                                u"”: that profile is then deleted with its "
                                u"history, passwords, extensions, logins and "
                                u"site data."});
  }
  return text;
}

std::u16string UnlinkWorkspaceConfirmation(const std::u16string& profile_name,
                                           bool german) {
  return german
             ? base::StrCat(
                   {u"Der Workspace verlässt das Profil „", profile_name,
                    u"“ und wird ein eigenes, vollständig getrenntes Profil "
                    u"mit eigenem Fenster. Ordner, Reihenfolge, Splits und "
                    u"Archiv ziehen mit, offene Tabs werden dort neu "
                    u"geöffnet. Anmeldungen, Passwörter und Verlauf bleiben "
                    u"im Profil „",
                    profile_name, u"“; du meldest dich neu an."})
             : base::StrCat(
                   {u"The Workspace leaves the profile “", profile_name,
                    u"” and becomes its own fully separated profile with its "
                    u"own window. Folders, order, splits and archive move "
                    u"along, open tabs reopen there. Logins, passwords and "
                    u"history stay in the profile “",
                    profile_name, u"”; you sign in again."});
}

std::vector<LinkableProfile> LinkableProfiles(
    const std::vector<IsolatedProfileEntry>& entries) {
  std::vector<LinkableProfile> result;
  for (const IsolatedProfileEntry& entry : entries) {
    if (entry.state != IsolatedProfileState::kActive) {
      continue;
    }
    const size_t count = OpenableIsolatedProfileMembers(entry).size();
    if (count == 0) {
      continue;
    }
    result.push_back({.profile_dir = entry.profile_dir,
                      .name = IsolatedProfileName(entry),
                      .workspace_count = count});
  }
  return result;
}

std::u16string WorkspaceLevelSuffix(WorkspaceLevel level,
                                    const std::u16string& profile_name,
                                    bool german) {
  switch (level) {
    case WorkspaceLevel::kShared:
      return std::u16string();
    case WorkspaceLevel::kOwnWebsiteSessions:
      return german ? u" – Eigene Website-Sitzungen (Hauptprofil)"
                    : u" – Own website sessions (main profile)";
    case WorkspaceLevel::kSeparated:
      return german ? base::StrCat({u" – Profil „", profile_name, u"“"})
                    : base::StrCat({u" – Profile “", profile_name, u"”"});
  }
  return std::u16string();
}

std::u16string WorkspaceProfileLine(WorkspaceLevel level,
                                    const std::u16string& profile_name,
                                    bool german) {
  switch (level) {
    case WorkspaceLevel::kShared:
      return std::u16string();
    case WorkspaceLevel::kOwnWebsiteSessions:
      return german ? u"Hauptprofil · eigene Website-Sitzungen"
                    : u"Main profile · own website sessions";
    case WorkspaceLevel::kSeparated:
      return base::StrCat({german ? u"Profil " : u"Profile ", profile_name});
  }
  return std::u16string();
}

}  // namespace ahoi::session
