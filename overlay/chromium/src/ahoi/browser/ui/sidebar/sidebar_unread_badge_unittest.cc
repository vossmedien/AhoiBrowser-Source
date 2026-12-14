// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#include "ahoi/browser/ui/sidebar/sidebar_unread_badge.h"

#include <optional>
#include <string>

#include "testing/gtest/include/gtest/gtest.h"

namespace ahoi::sidebar {
namespace {

TEST(SidebarUnreadBadgeTest, ALeadingCountIsTheUnreadCount) {
  EXPECT_EQ(ParseUnreadTitle(u"(3) Posteingang"),
            (UnreadTitle{.count = 3, .title = u"Posteingang"}));
  EXPECT_EQ(ParseUnreadTitle(u"(12) Home / X"),
            (UnreadTitle{.count = 12, .title = u"Home / X"}));
  EXPECT_EQ(ParseUnreadTitle(u"(1234) Feed | LinkedIn"),
            (UnreadTitle{.count = 1234, .title = u"Feed | LinkedIn"}));
}

TEST(SidebarUnreadBadgeTest, ACountElsewhereInTheTitleIsNotUnread) {
  EXPECT_EQ(ParseUnreadTitle(u"Dune (2021)"), std::nullopt);
  EXPECT_EQ(ParseUnreadTitle(u"Posteingang (3)"), std::nullopt);
  EXPECT_EQ(ParseUnreadTitle(u"Kapitel (3) Ende"), std::nullopt);
}

TEST(SidebarUnreadBadgeTest, OnlyAPlainCountWithATitleAfterItCounts) {
  EXPECT_EQ(ParseUnreadTitle(u""), std::nullopt);
  EXPECT_EQ(ParseUnreadTitle(u"Posteingang"), std::nullopt);
  EXPECT_EQ(ParseUnreadTitle(u"(3)"), std::nullopt);
  EXPECT_EQ(ParseUnreadTitle(u"(3) "), std::nullopt);
  EXPECT_EQ(ParseUnreadTitle(u"(3)D-Modelle"), std::nullopt);
  EXPECT_EQ(ParseUnreadTitle(u"(0) Posteingang"), std::nullopt);
  EXPECT_EQ(ParseUnreadTitle(u"() Posteingang"), std::nullopt);
  EXPECT_EQ(ParseUnreadTitle(u"(a) Notizen"), std::nullopt);
  EXPECT_EQ(ParseUnreadTitle(u"(3a) Notizen"), std::nullopt);
  EXPECT_EQ(ParseUnreadTitle(u"(-3) Notizen"), std::nullopt);
  EXPECT_EQ(ParseUnreadTitle(u"(3 Notizen"), std::nullopt);
  EXPECT_EQ(ParseUnreadTitle(u"(12345) Notizen"), std::nullopt);
  EXPECT_EQ(ParseUnreadTitle(u"[3] Notizen"), std::nullopt);
}

TEST(SidebarUnreadBadgeTest, SpacesAndAnOpenEndedCountAreAccepted) {
  EXPECT_EQ(ParseUnreadTitle(u"  (3) Posteingang  "),
            (UnreadTitle{.count = 3, .title = u"Posteingang"}));
  EXPECT_EQ(ParseUnreadTitle(u"(99+) WhatsApp"),
            (UnreadTitle{.count = 99, .title = u"WhatsApp"}));
  EXPECT_EQ(ParseUnreadTitle(u"(3) (Entwurf) Angebot"),
            (UnreadTitle{.count = 3, .title = u"(Entwurf) Angebot"}));
}

TEST(SidebarUnreadBadgeTest, TheBadgeTextStopsAtNinetyNine) {
  EXPECT_EQ(UnreadBadgeText(1), u"1");
  EXPECT_EQ(UnreadBadgeText(3), u"3");
  EXPECT_EQ(UnreadBadgeText(10), u"10");
  EXPECT_EQ(UnreadBadgeText(99), u"99");
  EXPECT_EQ(UnreadBadgeText(100), u"99+");
  EXPECT_EQ(UnreadBadgeText(1234), u"99+");
}

}  // namespace
}  // namespace ahoi::sidebar
