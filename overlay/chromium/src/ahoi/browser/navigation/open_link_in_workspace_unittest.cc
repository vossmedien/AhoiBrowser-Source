// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#include "ahoi/browser/navigation/open_link_in_workspace.h"

#include <string>
#include <utility>
#include <vector>

#include "testing/gtest/include/gtest/gtest.h"

namespace ahoi::navigation {
namespace {

LinkWorkspaceCandidate Candidate(std::u16string name,
                                 std::u16string profile_name = u"",
                                 bool own_website_sessions = false) {
  const bool separated = !profile_name.empty();
  return {.workspace_id = base::Uuid::GenerateRandomV4(),
          .name = std::move(name),
          .separated = separated,
          .profile_name = std::move(profile_name),
          .own_website_sessions = own_website_sessions};
}

// #67: every other Workspace a Quick Window can carry, in order; never the
// page's own one, never one with its own website sessions.
TEST(OpenLinkInWorkspaceTest, TargetsAreTheOtherQuickWindowWorkspaces) {
  const LinkWorkspaceCandidate home = Candidate(u"Home");
  const LinkWorkspaceCandidate banking = Candidate(u"Bank", u"", true);
  const LinkWorkspaceCandidate contracts = Candidate(u"Verträge", u"Kunde A");
  const LinkWorkspaceCandidate research = Candidate(u"Recherche", u"Kunde A");
  const std::vector<LinkWorkspaceCandidate> all = {home, banking, contracts,
                                                   research};
  EXPECT_EQ((std::vector<LinkWorkspaceCandidate>{home, research}),
            LinkWorkspaceMenuTargets(all, contracts.workspace_id));
  EXPECT_EQ((std::vector<LinkWorkspaceCandidate>{home, contracts, research}),
            LinkWorkspaceMenuTargets(all, std::nullopt));
  EXPECT_TRUE(LinkWorkspaceMenuTargets({home}, home.workspace_id).empty());
}

TEST(OpenLinkInWorkspaceTest, TargetsStayInsideTheCommandRange) {
  std::vector<LinkWorkspaceCandidate> many;
  for (int i = 0; i < kOpenLinkInWorkspaceMaxItems + 5; ++i) {
    many.push_back(Candidate(u"W"));
  }
  EXPECT_EQ(static_cast<size_t>(kOpenLinkInWorkspaceMaxItems),
            LinkWorkspaceMenuTargets(many, std::nullopt).size());
  EXPECT_LT(kOpenLinkInWorkspaceFirstCommandId + kOpenLinkInWorkspaceMaxItems,
            52700);
}

// V6-AK6 and #67: the menu and the Quick Window name the Profile.
TEST(OpenLinkInWorkspaceTest, LabelsAndTitleNameTheProfile) {
  EXPECT_EQ(u"Recherche – Profil „Kunde A“",
            LinkWorkspaceMenuLabel(Candidate(u"Recherche", u"Kunde A"), true));
  EXPECT_EQ(u"Home", LinkWorkspaceMenuLabel(Candidate(u"Home"), false));
  EXPECT_EQ(u"Ahoi Quick Window · Recherche · Profil Kunde A",
            LinkQuickWindowTitle(u"Ahoi Quick Window", u"Recherche",
                                 u"Kunde A", true));
  EXPECT_EQ(u"Ahoi Quick Window · Home",
            LinkQuickWindowTitle(u"Ahoi Quick Window", u"Home", u"", true));
  EXPECT_EQ(u"Ahoi Quick Window",
            LinkQuickWindowTitle(u"Ahoi Quick Window", u"", u"Kunde A", true));
  EXPECT_EQ(u"Link in anderem Workspace öffnen",
            OpenLinkInWorkspaceSubmenuLabel(true));
}

}  // namespace
}  // namespace ahoi::navigation
