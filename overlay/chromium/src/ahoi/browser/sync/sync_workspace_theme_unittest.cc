// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

// V8 Space theme on the Workspace record (#40): the optional payload field
// `theme` sits next to `accent_argb`, in its field group, and an older peer
// keeps seeing the first colour (V8-AK3). The themed payload below is the
// shared vector of WorkspaceThemeWireTests.swift; both must stay identical.

#include <optional>
#include <string>
#include <utility>
#include <variant>
#include <vector>

#include "ahoi/browser/sync/sync_merge.h"
#include "ahoi/browser/sync/sync_model.h"
#include "ahoi/browser/sync/sync_serialization.h"
#include "ahoi/browser/sync/tab_tree_sync_adapter.h"
#include "ahoi/browser/tab_tree/tab_tree_model.h"
#include "ahoi/browser/themes/space_theme.h"
#include "base/strings/string_util.h"
#include "base/time/time.h"
#include "base/uuid.h"
#include "testing/gtest/include/gtest/gtest.h"

namespace ahoi::sync {
namespace {

constexpr SkColor kCoral = 0xFFE8735A;
constexpr SkColor kViolet = 0xFF7A6AE6;
constexpr SkColor kTeal = 0xFF1FA7AE;

// The Workspace of sync_wire_v3.json, as an older client writes it.
constexpr char kPlainPayload[] =
    R"json({"archive_policy":0,"created_at":"11644473601000000","field_versions":{"accent_argb":{"device":"a0000000-0000-4000-8000-000000000001","logical":0,"physical":"11644473601000123"},"archive_policy":{"device":"a0000000-0000-4000-8000-000000000001","logical":0,"physical":"11644473601000123"},"created_at":{"device":"a0000000-0000-4000-8000-000000000001","logical":0,"physical":"11644473601000123"},"icon":{"device":"a0000000-0000-4000-8000-000000000001","logical":0,"physical":"11644473601000123"},"modified_at":{"device":"a0000000-0000-4000-8000-000000000001","logical":2,"physical":"11644473603000555"},"name":{"device":"a0000000-0000-4000-8000-000000000001","logical":2,"physical":"11644473603000555"},"sort_key":{"device":"a0000000-0000-4000-8000-000000000001","logical":0,"physical":"11644473601000123"},"tombstone":{"device":"a0000000-0000-4000-8000-000000000001","logical":0,"physical":"11644473601000123"}},"icon":"compass","id":"a1000000-0000-4000-8000-000000000001","model_version":3,"modified_at":"11644473603000555","name":"Fixture workspace","sort_key":"M","tombstone":false,"version_device":"a0000000-0000-4000-8000-000000000001","version_logical":2,"version_model":3,"version_physical":"11644473603000555"})json";

// The same Workspace with accent coral and a three-colour theme at 25 % grain.
constexpr char kThemedPayload[] =
    R"json({"accent_argb":-1543334,"archive_policy":0,"created_at":"11644473601000000","field_versions":{"accent_argb":{"device":"a0000000-0000-4000-8000-000000000001","logical":0,"physical":"11644473601000123"},"archive_policy":{"device":"a0000000-0000-4000-8000-000000000001","logical":0,"physical":"11644473601000123"},"created_at":{"device":"a0000000-0000-4000-8000-000000000001","logical":0,"physical":"11644473601000123"},"icon":{"device":"a0000000-0000-4000-8000-000000000001","logical":0,"physical":"11644473601000123"},"modified_at":{"device":"a0000000-0000-4000-8000-000000000001","logical":2,"physical":"11644473603000555"},"name":{"device":"a0000000-0000-4000-8000-000000000001","logical":2,"physical":"11644473603000555"},"sort_key":{"device":"a0000000-0000-4000-8000-000000000001","logical":0,"physical":"11644473601000123"},"tombstone":{"device":"a0000000-0000-4000-8000-000000000001","logical":0,"physical":"11644473601000123"}},"icon":"compass","id":"a1000000-0000-4000-8000-000000000001","model_version":3,"modified_at":"11644473603000555","name":"Fixture workspace","sort_key":"M","theme":{"grain":25,"stops":[-1543334,-8754458,-14702674],"v":1},"tombstone":false,"version_device":"a0000000-0000-4000-8000-000000000001","version_logical":2,"version_model":3,"version_physical":"11644473603000555"})json";

WorkspaceRecord Decode(const std::string& payload) {
  SyncRecord decoded;
  EXPECT_TRUE(DeserializeRecord(EntityType::kWorkspace, payload, &decoded));
  return std::get<WorkspaceRecord>(decoded);
}

std::string Encode(const WorkspaceRecord& record) {
  std::string payload;
  EXPECT_TRUE(SerializeRecord(record, &payload));
  return payload;
}

TEST(SyncWorkspaceThemeTest, ThemedPayloadRoundTripsCanonicalBytes) {
  const WorkspaceRecord record = Decode(kThemedPayload);
  EXPECT_EQ(static_cast<uint32_t>(kCoral), record.accent_argb);
  ASSERT_TRUE(record.theme.has_value());
  EXPECT_EQ((std::vector<SkColor>{kCoral, kViolet, kTeal}),
            record.theme->stops);
  EXPECT_EQ(25, record.theme->grain_percent);
  EXPECT_EQ(kThemedPayload, Encode(record));
}

TEST(SyncWorkspaceThemeTest, PayloadWithoutThemeStaysByteIdentical) {
  const WorkspaceRecord record = Decode(kPlainPayload);
  EXPECT_FALSE(record.theme.has_value());
  EXPECT_EQ(kPlainPayload, Encode(record));
}

TEST(SyncWorkspaceThemeTest, OlderPeersAccentWinsTheFirstStop) {
  // An older client changed only `accent_argb` and carried `theme` along.
  std::string payload(kThemedPayload);
  base::ReplaceFirstSubstringAfterOffset(&payload, 0,
                                         R"("accent_argb":-1543334)",
                                         R"("accent_argb":-14702674)");
  const WorkspaceRecord record = Decode(payload);
  EXPECT_EQ(static_cast<uint32_t>(kTeal), record.accent_argb);
  ASSERT_TRUE(record.theme.has_value());
  EXPECT_EQ((std::vector<SkColor>{kTeal, kViolet, kTeal}), record.theme->stops);

  // A cleared accent clears the theme with it.
  WorkspaceRecord cleared = Decode(kThemedPayload);
  cleared.accent_argb.reset();
  EXPECT_EQ(std::string::npos, Encode(cleared).find("\"theme\""));
}

TEST(SyncWorkspaceThemeTest, BrokenThemeShowsTheAccent) {
  for (const char* broken :
       {R"("theme":{"grain":25,"stops":"coral","v":1})",
        R"("theme":{"grain":25,"stops":[],"v":1})", R"("theme":5)"}) {
    SCOPED_TRACE(broken);
    std::string payload(kThemedPayload);
    base::ReplaceFirstSubstringAfterOffset(
        &payload, 0,
        R"("theme":{"grain":25,"stops":[-1543334,-8754458,-14702674],"v":1})",
        broken);
    const WorkspaceRecord record = Decode(payload);
    EXPECT_EQ(static_cast<uint32_t>(kCoral), record.accent_argb);
    EXPECT_FALSE(record.theme.has_value());
  }
}

TEST(SyncWorkspaceThemeTest, ThemeTravelsInTheAccentFieldGroup) {
  SyncRecord existing = Decode(kThemedPayload);
  WorkspaceRecord edit = std::get<WorkspaceRecord>(existing);
  edit.theme = themes::SpaceTheme({kCoral, kTeal}, 0);
  edit.version.stamp.physical_time_us += 1000;
  SyncRecord incoming = edit;
  ASSERT_TRUE(StampLocalMutation(&existing, &incoming));
  // Only the accent group moved; no new field group exists.
  const WorkspaceRecord& stamped = std::get<WorkspaceRecord>(incoming);
  EXPECT_FALSE(stamped.field_versions.contains("theme"));
  EXPECT_NE(std::get<WorkspaceRecord>(existing).field_versions.at("accent_argb"),
            stamped.field_versions.at("accent_argb"));
  EXPECT_EQ(std::get<WorkspaceRecord>(existing).field_versions.at("name"),
            stamped.field_versions.at("name"));

  SyncRecord merged;
  ASSERT_NE(MergeRecordFields(existing, incoming, &merged),
            MergeDecision::kInvalid);
  EXPECT_EQ(edit.theme, std::get<WorkspaceRecord>(merged).theme);
}

TEST(SyncWorkspaceThemeTest, OlderPeersRenameKeepsTheThemeBothWays) {
  // An older peer renamed the Space and re-uploaded the accent group without
  // the theme it cannot read, under the unchanged accent stamp.
  const SyncRecord themed = Decode(kThemedPayload);
  WorkspaceRecord renamed = std::get<WorkspaceRecord>(themed);
  renamed.theme.reset();
  renamed.name = "Renamed by an older peer";
  renamed.version.stamp.physical_time_us += 1000;
  renamed.field_versions.insert_or_assign("name", renamed.version.stamp);
  renamed.field_versions.insert_or_assign("modified_at", renamed.version.stamp);
  renamed.modified_at += base::Microseconds(1000);
  const SyncRecord older = renamed;

  SyncRecord forward;
  SyncRecord backward;
  EXPECT_EQ(MergeDecision::kMergeFields,
            MergeRecordFields(themed, older, &forward));
  EXPECT_EQ(MergeDecision::kMergeFields,
            MergeRecordFields(older, themed, &backward));
  for (const SyncRecord* merged : {&forward, &backward}) {
    const WorkspaceRecord& result = std::get<WorkspaceRecord>(*merged);
    EXPECT_EQ("Renamed by an older peer", result.name);
    EXPECT_EQ(std::get<WorkspaceRecord>(themed).theme, result.theme);
  }
  EXPECT_EQ(std::get<WorkspaceRecord>(forward).version.stamp,
            std::get<WorkspaceRecord>(backward).version.stamp);

  // A different accent under the same stamp is still a real conflict.
  WorkspaceRecord conflicting = renamed;
  conflicting.accent_argb = static_cast<uint32_t>(kTeal);
  SyncRecord merged;
  EXPECT_EQ(MergeDecision::kInvalid,
            MergeRecordFields(themed, SyncRecord(conflicting), &merged));
}

TEST(SyncWorkspaceThemeTest, OlderPeersPlainReuploadRepublishesTheTheme) {
  // The same record re-uploaded by an older peer, theme dropped, nothing
  // else changed: the theme is kept and published again under a newer stamp.
  const SyncRecord themed = Decode(kThemedPayload);
  WorkspaceRecord plain = std::get<WorkspaceRecord>(themed);
  plain.theme.reset();
  SyncRecord merged;
  EXPECT_EQ(MergeDecision::kMergeFields,
            MergeRecordFields(themed, SyncRecord(plain), &merged));
  EXPECT_EQ(std::get<WorkspaceRecord>(themed).theme,
            std::get<WorkspaceRecord>(merged).theme);
  EXPECT_GT(std::get<WorkspaceRecord>(merged).version.stamp,
            std::get<WorkspaceRecord>(themed).version.stamp);
}

TEST(SyncWorkspaceThemeTest, RemovingTheThemeWithANewerStampWins) {
  SyncRecord existing = Decode(kThemedPayload);
  WorkspaceRecord edit = std::get<WorkspaceRecord>(existing);
  edit.theme.reset();
  edit.version.stamp.physical_time_us += 1000;
  SyncRecord incoming = edit;
  ASSERT_TRUE(StampLocalMutation(&existing, &incoming));
  SyncRecord merged;
  ASSERT_NE(MergeDecision::kInvalid,
            MergeRecordFields(existing, incoming, &merged));
  EXPECT_FALSE(std::get<WorkspaceRecord>(merged).theme.has_value());
}

TEST(SyncWorkspaceThemeTest, AdapterCarriesTheThemeIntoTheRecord) {
  tab_tree::Workspace workspace;
  workspace.id = base::Uuid::ParseLowercase(
      "a1000000-0000-4000-8000-000000000001");
  workspace.name = u"Test";
  workspace.sort_key = "M";
  workspace.accent_argb = kCoral;
  workspace.theme = themes::SpaceTheme({kCoral, kViolet}, 10);
  workspace.created_at = base::Time::Now();
  workspace.modified_at = workspace.created_at;
  const WorkspaceRecord record =
      WorkspaceToSyncRecord(workspace, Decode(kThemedPayload).version);
  EXPECT_EQ(workspace.theme, record.theme);
}

}  // namespace
}  // namespace ahoi::sync
