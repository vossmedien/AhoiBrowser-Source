// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

// Parser tests against an anonymized StorableSidebar.json with the structure
// of a current multi-profile Arc installation: the rendered sidebar plus the
// `sidebarSyncState` and `firebaseSyncState` Arc Sync mirrors, theme
// `customInfo`, both container-map forms, split metadata and one top-apps
// (Favorites) container per Arc profile. All titles and URLs are invented.

#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "ahoi/browser/importer/arc/arc_import_parser.h"
#include "ahoi/browser/importer/arc/arc_import_snapshot.h"
#include "ahoi/browser/importer/arc/arc_import_unittest_support.h"
#include "testing/gtest/include/gtest/gtest.h"

namespace ahoi::importer::arc {

namespace {

using test_support::ReplaceOnce;
using test_support::SnapshotFor;

constexpr char kMultiProfileArcSidebar[] = R"json({
  "sidebar": {"containers": [
    {"global": {}},
    {
      "spaces": [
        "SPACE-HOME-0000-0000-0000-000000000001",
        {
          "id": "SPACE-HOME-0000-0000-0000-000000000001",
          "title": "Home",
          "customInfo": {
            "windowTheme": {
              "background": {"single": {"_0": {
                "style": {"color": {"_0": {"blendedSingleColor": {}}}},
                "contentOverBackgroundAppearance": "dark",
                "isVibrant": false}}},
              "primaryColorPalette": {
                "midTone": {"red": 0.2, "green": 0.3, "blue": 0.4,
                            "alpha": 1, "colorSpace": "extendedSRGB"}
              },
              "semanticColorPalette": {"appearanceBased": {
                "light": {}, "dark": {}}}
            },
            "iconType": {"icon": "planet"}
          },
          "newContainerIDs": [
            {"pinned": {}},
            "PINNED-HOME-0000-0000-0000-000000000001",
            {"unpinned": {"_0": {"shared": {}}}},
            "UNPINNED-HOME-0000-0000-0000-000000000001"
          ],
          "containerIDs": [
            "pinned", "PINNED-HOME-0000-0000-0000-000000000001",
            "unpinned", "UNPINNED-HOME-0000-0000-0000-000000000001"
          ],
          "profile": {"default": true}
        },
        "SPACE-WORK-0000-0000-0000-000000000002",
        {
          "id": "SPACE-WORK-0000-0000-0000-000000000002",
          "title": "Work",
          "customInfo": {"iconType": {"icon": "briefcase"}},
          "newContainerIDs": [
            {"unpinned": {"_0": {"shared": {}}}},
            "UNPINNED-WORK-0000-0000-0000-000000000002",
            {"pinned": {}},
            "PINNED-WORK-0000-0000-0000-000000000002"
          ],
          "containerIDs": [
            "unpinned", "UNPINNED-WORK-0000-0000-0000-000000000002",
            "pinned", "PINNED-WORK-0000-0000-0000-000000000002"
          ],
          "profile": {"custom": {"_0": {
            "directoryBasename": "Profile 1",
            "machineID": "00000000-0000-0000-0000-00000000000A"}}}
        }
      ],
      "topAppsContainerIDs": [
        {"custom": {"_0": {
          "machineID": "00000000-0000-0000-0000-00000000000A",
          "directoryBasename": "Profile 1"}}},
        "TOPAPPS-P1-0000-0000-0000-000000000001",
        {"default": true},
        "TOPAPPS-DEF-0000-0000-0000-000000000001"
      ],
      "items": [
        "TOPAPPS-DEF-0000-0000-0000-000000000001",
        {"id": "TOPAPPS-DEF-0000-0000-0000-000000000001", "parentID": null,
         "childrenIds": ["TAB-FAV-HOME-01"], "title": null,
         "createdAt": 780000000.5,
         "data": {"itemContainer": {"containerType": {"topApps": {"_0": {
           "default": true}}}}}},
        "TOPAPPS-P1-0000-0000-0000-000000000001",
        {"id": "TOPAPPS-P1-0000-0000-0000-000000000001", "parentID": null,
         "childrenIds": ["TAB-FAV-WORK-01"], "title": null,
         "data": {"itemContainer": {"containerType": {"topApps": {"_0": {
           "custom": {"_0": {"directoryBasename": "Profile 1"}}}}}}}},
        "TAB-FAV-HOME-01",
        {"id": "TAB-FAV-HOME-01",
         "parentID": "TOPAPPS-DEF-0000-0000-0000-000000000001",
         "childrenIds": [], "title": null, "isUnread": false,
         "data": {"tab": {"savedTitle": "Example Mail",
                          "savedURL": "https://mail.example.test/inbox",
                          "timeLastActiveAt": 780000100.25,
                          "savedMuteStatus": "allowAudio"}}},
        "TAB-FAV-WORK-01",
        {"id": "TAB-FAV-WORK-01",
         "parentID": "TOPAPPS-P1-0000-0000-0000-000000000001",
         "childrenIds": [], "title": null,
         "data": {"tab": {"savedTitle": "Example Tracker",
                          "savedURL": "https://tracker.example.test/"}}},
        "PINNED-HOME-0000-0000-0000-000000000001",
        {"id": "PINNED-HOME-0000-0000-0000-000000000001", "parentID": null,
         "childrenIds": ["LIST-READING-01", "SPLIT-HOME-01"], "title": null,
         "data": {"itemContainer": {"containerType": {"spaceItems": {
           "_0": "SPACE-HOME-0000-0000-0000-000000000001"}}}}},
        "UNPINNED-HOME-0000-0000-0000-000000000001",
        {"id": "UNPINNED-HOME-0000-0000-0000-000000000001", "parentID": null,
         "childrenIds": ["TAB-TODAY-01"], "title": null,
         "data": {"itemContainer": {"containerType": {"spaceItems": {
           "_0": "SPACE-HOME-0000-0000-0000-000000000001"}}}}},
        "LIST-READING-01",
        {"id": "LIST-READING-01",
         "parentID": "PINNED-HOME-0000-0000-0000-000000000001",
         "childrenIds": ["TAB-READ-01", "LIST-NESTED-01"],
         "title": "Reading", "data": {"list": {}}},
        "LIST-NESTED-01",
        {"id": "LIST-NESTED-01", "parentID": "LIST-READING-01",
         "childrenIds": ["TAB-READ-02"], "title": "Later",
         "data": {"list": {}}},
        "TAB-READ-01",
        {"id": "TAB-READ-01", "parentID": "LIST-READING-01",
         "childrenIds": [], "title": "Renamed article",
         "data": {"tab": {"savedTitle": "Example article",
                          "savedURL": "https://news.example.test/a/1"}}},
        "TAB-READ-02",
        {"id": "TAB-READ-02", "parentID": "LIST-NESTED-01",
         "childrenIds": [], "title": null,
         "data": {"tab": {"savedTitle": "Example essay",
                          "savedURL": "https://essays.example.test/e"}}},
        "SPLIT-HOME-01",
        {"id": "SPLIT-HOME-01",
         "parentID": "PINNED-HOME-0000-0000-0000-000000000001",
         "childrenIds": ["TAB-SPLIT-L", "TAB-SPLIT-R"], "title": null,
         "data": {"splitView": {
           "layoutOrientation": "horizontal",
           "focusItemID": "TAB-SPLIT-L",
           "timeLastActiveAt": 780000200.0,
           "customInfo": {},
           "itemWidthFactors": ["TAB-SPLIT-L", 0.6, "TAB-SPLIT-R", 0.4]}}},
        "TAB-SPLIT-L",
        {"id": "TAB-SPLIT-L", "parentID": "SPLIT-HOME-01",
         "childrenIds": [], "title": null,
         "data": {"tab": {"savedTitle": "Example docs",
                          "savedURL": "https://docs.example.test/"}}},
        "TAB-SPLIT-R",
        {"id": "TAB-SPLIT-R", "parentID": "SPLIT-HOME-01",
         "childrenIds": [], "title": null,
         "data": {"tab": {"savedTitle": "Example notes",
                          "savedURL": "https://notes.example.test/"}}},
        "TAB-TODAY-01",
        {"id": "TAB-TODAY-01",
         "parentID": "UNPINNED-HOME-0000-0000-0000-000000000001",
         "childrenIds": [], "title": null,
         "data": {"tab": {"savedTitle": "Example weather",
                          "savedURL": "https://weather.example.test/today"}}},
        "PINNED-WORK-0000-0000-0000-000000000002",
        {"id": "PINNED-WORK-0000-0000-0000-000000000002", "parentID": null,
         "childrenIds": ["TAB-WORK-01"], "title": null,
         "data": {"itemContainer": {"containerType": {"spaceItems": {
           "_0": "SPACE-WORK-0000-0000-0000-000000000002"}}}}},
        "UNPINNED-WORK-0000-0000-0000-000000000002",
        {"id": "UNPINNED-WORK-0000-0000-0000-000000000002", "parentID": null,
         "childrenIds": [], "title": null,
         "data": {"itemContainer": {"containerType": {"spaceItems": {
           "_0": "SPACE-WORK-0000-0000-0000-000000000002"}}}}},
        "TAB-WORK-01",
        {"id": "TAB-WORK-01",
         "parentID": "PINNED-WORK-0000-0000-0000-000000000002",
         "childrenIds": [], "title": null,
         "data": {"tab": {"savedTitle": "Example board",
                          "savedURL": "https://board.example.test/team"}}}
      ]
    }
  ]},
  "firebaseSyncState": {"syncData": {"items": [], "spaces": []}},
  "version": 1,
  "sidebarSyncState": {
    "container": {"encodedCKRecordFields": "AAAA",
                  "value": {"orderedSpaceIDs": [], "topAppsContainerIDs": []}},
    "lastSuccessfulSyncDate": 780000300.0,
    "items": [
      "TAB-STALE-01",
      {"encodedCKRecordFields": "AAAA",
       "value": {"id": "TAB-STALE-01", "parentID": "MISSING-PARENT",
                 "childrenIds": [], "title": "Stale sync copy",
                 "data": {"tab": {"savedURL": "https://stale.example.test/"}}}}
    ],
    "spaceModels": [
      "SPACE-HOME-0000-0000-0000-000000000001",
      {"encodedCKRecordFields": "AAAA",
       "value": {"id": "SPACE-HOME-0000-0000-0000-000000000001",
                 "title": "Home (stale)", "containerIDs": [],
                 "newContainerIDs": [], "profile": {"default": true}}}
    ],
    "syncMetadata": {"hasCreatedCustomZone": true,
                     "hasCreatedPrivateSubscription": true,
                     "serverChangeToken": "AAAA"}
  }
})json";

bool HasNodeTitled(const ArcImportPlan& plan, std::u16string_view title) {
  for (const tab_tree::TreeNode& node : plan.tree.nodes) {
    if (node.title == title) {
      return true;
    }
  }
  return false;
}

std::string ProfileOf(const ArcImportPlan& plan, size_t workspace_index) {
  return plan.workspace_arc_profiles.at(
      plan.tree.workspaces[workspace_index].id);
}

// Regression for the 13 October 2026 report: one Favorites container per Arc
// profile made the whole sidebar fail as "unsupported or damaged".
TEST(ArcImportRealFormatTest, ImportsMultiProfileSidebarWithFavorites) {
  const ArcParseResult parsed =
      ParseArcSnapshot(SnapshotFor(kMultiProfileArcSidebar));

  ASSERT_EQ(ArcImportStatus::kOk, parsed.status);
  ASSERT_TRUE(parsed.plan.has_value());
  const ArcImportPlan& plan = *parsed.plan;
  ASSERT_EQ(2u, plan.tree.workspaces.size());
  EXPECT_EQ(u"Home", plan.tree.workspaces[0].name);
  EXPECT_EQ(u"Work", plan.tree.workspaces[1].name);
  EXPECT_EQ(kArcDefaultProfileName, ProfileOf(plan, 0));
  EXPECT_EQ("Profile 1", ProfileOf(plan, 1));

  EXPECT_EQ(2u, plan.stats.source_workspace_count);
  EXPECT_EQ(2u, plan.stats.imported_workspace_count);
  EXPECT_EQ(8u, plan.stats.imported_page_count);
  // Two Favorites folders and two lists; a split is no folder (#128).
  EXPECT_EQ(4u, plan.stats.imported_folder_count);
  EXPECT_EQ(2u, plan.stats.imported_global_top_app_count);
  EXPECT_EQ(1u, plan.stats.imported_split_count);
  EXPECT_EQ(0u, plan.stats.degraded_split_count);
  EXPECT_EQ(0u, plan.stats.skipped_unsafe_url_count);
  ASSERT_EQ(1u, plan.splits.size());
  EXPECT_EQ(std::vector<double>({0.6, 0.4}),
            plan.splits.front().normalized_ratios);

  // Each profile's Favorites follow the first workspace of that profile.
  size_t favorites_in_home = 0;
  size_t favorites_in_work = 0;
  for (const tab_tree::TreeNode& node : plan.tree.nodes) {
    if (node.title != u"Arc Favorites") {
      continue;
    }
    if (node.workspace_id == plan.tree.workspaces[0].id) {
      ++favorites_in_home;
    } else if (node.workspace_id == plan.tree.workspaces[1].id) {
      ++favorites_in_work;
    }
  }
  EXPECT_EQ(1u, favorites_in_home);
  EXPECT_EQ(1u, favorites_in_work);

  // The rendered sidebar is the only source: Arc Sync mirrors are ignored.
  EXPECT_TRUE(HasNodeTitled(plan, u"Renamed article"));
  EXPECT_FALSE(HasNodeTitled(plan, u"Stale sync copy"));
  EXPECT_FALSE(HasNodeTitled(plan, u"Home (stale)"));
}

TEST(ArcImportRealFormatTest, FavoritesOfProfileWithoutSpaceAreKept) {
  std::string json = kMultiProfileArcSidebar;
  // Move the Work space to Default, so Profile 1 owns no space any more.
  ASSERT_TRUE(ReplaceOnce(&json,
                          R"json("profile": {"custom": {"_0": {
            "directoryBasename": "Profile 1",)json",
                          R"json("profile": {"default": true, "x": {"_0": {
            "unused": "Profile 1",)json"));

  const ArcParseResult parsed = ParseArcSnapshot(SnapshotFor(std::move(json)));
  ASSERT_EQ(ArcImportStatus::kOk, parsed.status);
  ASSERT_TRUE(parsed.plan.has_value());
  EXPECT_EQ(2u, parsed.plan->stats.imported_global_top_app_count);
  EXPECT_TRUE(HasNodeTitled(*parsed.plan, u"Arc Favorites"));
  EXPECT_TRUE(HasNodeTitled(*parsed.plan, u"Arc Favorites (Profile 1)"));
}

TEST(ArcImportRealFormatTest, RejectsTopAppsMapPointingAtOtherItems) {
  std::string json = kMultiProfileArcSidebar;
  ASSERT_TRUE(ReplaceOnce(&json, R"json({"default": true},
        "TOPAPPS-DEF-0000-0000-0000-000000000001")json",
                          R"json({"default": true},
        "TAB-WORK-01")json"));

  EXPECT_EQ(ArcImportStatus::kGraphViolation,
            ParseArcSnapshot(SnapshotFor(std::move(json))).status);
}

TEST(ArcImportRealFormatTest, RejectsMalformedTopAppsMap) {
  std::string json = kMultiProfileArcSidebar;
  ASSERT_TRUE(ReplaceOnce(&json, R"json("topAppsContainerIDs": [
        {"custom")json",
                          R"json("topAppsContainerIDs": [
        "orphan-key",
        {"custom")json"));

  EXPECT_EQ(ArcImportStatus::kMalformedSerializedMap,
            ParseArcSnapshot(SnapshotFor(std::move(json))).status);
}

}  // namespace

}  // namespace ahoi::importer::arc
