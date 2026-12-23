// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#include "ahoi/browser/tab_tree/shared_settings_page.h"

#include "ahoi/browser/tab_tree/tab_tree_model.h"
#include "testing/gtest/include/gtest/gtest.h"
#include "url/gurl.h"

namespace ahoi::tab_tree {
namespace {

TEST(SharedSettingsPageTest, SharesOnlyTheNameOfAKnownPage) {
  EXPECT_EQ(SharedSettingsPage::kHome,
            SettingsPageForUrl(GURL("chrome://settings")));
  EXPECT_EQ(SharedSettingsPage::kAppearance,
            SettingsPageForUrl(GURL("chrome://settings/appearance")));
  // The search text and an unnamed page stay on this device.
  EXPECT_EQ(SharedSettingsPage::kHome,
            SettingsPageForUrl(GURL("chrome://settings/?search=secret")));
  EXPECT_EQ(SharedSettingsPage::kHome,
            SettingsPageForUrl(GURL("chrome://settings/passwords/example")));
  EXPECT_FALSE(SettingsPageForUrl(GURL("chrome://history")));
  EXPECT_FALSE(SettingsPageForUrl(GURL("https://settings/appearance")));
}

TEST(SharedSettingsPageTest, NameLeadsBackToTheSamePageOnly) {
  for (SharedSettingsPage page :
       {SharedSettingsPage::kHome, SharedSettingsPage::kAppearance,
        SharedSettingsPage::kSearchEngine, SharedSettingsPage::kAhoi}) {
    EXPECT_EQ(page, SettingsPageForSharedTitle(SharedSettingsPageTitle(page)));
    EXPECT_EQ(page, SettingsPageForUrl(SettingsPageUrl(page)));
  }
  EXPECT_FALSE(SettingsPageForSharedTitle(u"Local page"));
  EXPECT_FALSE(SettingsPageForSharedTitle(u"chrome://settings/appearance"));
}

TEST(SharedSettingsPageTest, TitleOfALocalPageNeverLeaksItsOwnTitle) {
  TreeNode node;
  node.type = TreeNodeType::kSavedPage;
  node.title = u"Secret plan";
  node.url = GURL("file:///private/secret-plan.html");
  EXPECT_EQ(u"Local page", GetSharedPageTitle(node));
  node.url = GURL("chrome://settings/appearance");
  EXPECT_EQ(u"Settings: Appearance", GetSharedPageTitle(node));
  // As stored on the other device, which never learns the address.
  node.title = u"Settings: Appearance";
  node.url = GURL();
  node.target_kind = sync::SharedTabTargetKind::kLocalOnly;
  node.local_scheme = "chrome";
  EXPECT_EQ(u"Settings: Appearance", GetSharedPageTitle(node));
  node.title = u"Anything else";
  EXPECT_EQ(u"Local page", GetSharedPageTitle(node));
}

}  // namespace
}  // namespace ahoi::tab_tree
