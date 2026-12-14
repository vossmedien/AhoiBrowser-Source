// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#include "ahoi/browser/ui/shell/handoff_activity.h"

#include "testing/gtest/include/gtest/gtest.h"

namespace ahoi::handoff {
namespace {

constexpr char kWorkspace[] = "0f8fad5b-d9cb-469f-a165-70867728950e";

// What MobileSystemHandoff.configure sends for a tab in a Workspace.
TabActivity SenderActivity() {
  return {.activity_type = kTabActivityType,
          .webpage_url = GURL("https://example.com/a?b=1"),
          .version = 1,
          .url = "https://example.com/a?b=1",
          .workspace_id = kWorkspace};
}

TEST(HandoffActivityTest, OpensTheSentTabWithItsWorkspaceHint) {
  const auto target = ResolveTabActivity(SenderActivity());
  ASSERT_TRUE(target);
  EXPECT_EQ(target->url, GURL("https://example.com/a?b=1"));
  ASSERT_TRUE(target->workspace_hint);
  EXPECT_EQ(target->workspace_hint->AsLowercaseString(), kWorkspace);
}

TEST(HandoffActivityTest, OpensWithoutWorkspace) {
  TabActivity activity = SenderActivity();
  activity.workspace_id.reset();
  const auto target = ResolveTabActivity(activity);
  ASSERT_TRUE(target);
  EXPECT_FALSE(target->workspace_hint);
}

TEST(HandoffActivityTest, InvalidWorkspaceIsOnlyAMissingHint) {
  for (const char* id :
       {"", "not-a-uuid", "0F8FAD5B-D9CB-469F-A165-70867728950E"}) {
    TabActivity activity = SenderActivity();
    activity.workspace_id = id;
    const auto target = ResolveTabActivity(activity);
    ASSERT_TRUE(target) << id;
    EXPECT_FALSE(target->workspace_hint) << id;
  }
}

TEST(HandoffActivityTest, IgnoresOtherActivityTypes) {
  TabActivity activity = SenderActivity();
  activity.activity_type = "NSUserActivityTypeBrowsingWeb";
  EXPECT_FALSE(ResolveTabActivity(activity));
  activity.activity_type = "example.ahoibrowser.handoff.other";
  EXPECT_FALSE(ResolveTabActivity(activity));
}

TEST(HandoffActivityTest, RejectsUrlsAnExternalLinkCouldNotOpen) {
  for (const char* url :
       {"file:///etc/hosts", "javascript:alert(1)", "data:text/html,x",
        "chrome://settings", "ahoi://workspaces", "https://", "not a url",
        "https://user:secret@example.com/", "https://user@example.com/"}) {
    TabActivity activity = SenderActivity();
    activity.url = url;
    activity.webpage_url = GURL();
    EXPECT_FALSE(ResolveTabActivity(activity)) << url;
  }
}

TEST(HandoffActivityTest, RejectsUrlThatDiffersFromWebpageUrl) {
  TabActivity activity = SenderActivity();
  activity.url = "https://other.example/";
  EXPECT_FALSE(ResolveTabActivity(activity));
}

TEST(HandoffActivityTest, ComparesCanonicalUrls) {
  TabActivity activity = SenderActivity();
  activity.url = "HTTPS://Example.COM/a?b=1";
  EXPECT_TRUE(ResolveTabActivity(activity));
}

TEST(HandoffActivityTest, Version1NeedsItsUrl) {
  TabActivity activity = SenderActivity();
  activity.url.reset();
  EXPECT_FALSE(ResolveTabActivity(activity));
}

TEST(HandoffActivityTest, UnknownVersionUsesOnlyWebpageUrl) {
  for (std::optional<int> version :
       {std::optional<int>(2), std::optional<int>(0), std::optional<int>()}) {
    TabActivity activity = SenderActivity();
    activity.version = version;
    activity.url = "https://ignored.example/";
    const auto target = ResolveTabActivity(activity);
    ASSERT_TRUE(target);
    EXPECT_EQ(target->url, GURL("https://example.com/a?b=1"));
    EXPECT_FALSE(target->workspace_hint);
  }
}

TEST(HandoffActivityTest, UnknownVersionStillValidatesWebpageUrl) {
  TabActivity activity = SenderActivity();
  activity.version = 2;
  activity.webpage_url = GURL("file:///etc/hosts");
  EXPECT_FALSE(ResolveTabActivity(activity));
}

}  // namespace
}  // namespace ahoi::handoff
