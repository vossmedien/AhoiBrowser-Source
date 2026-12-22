// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#include <map>
#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "ahoi/browser/session/native_workspace_structure.h"
#include "ahoi/browser/session/session_bridge.h"
#include "ahoi/browser/session/session_bridge_internal.h"
#include "ahoi/browser/session/session_bridge_unittest_support.h"
#include "ahoi/browser/session/workspace_structure_controller.h"
#include "base/functional/bind.h"
#include "base/memory/raw_ptr.h"
#include "base/strings/string_number_conversions.h"
#include "base/uuid.h"
#include "chrome/browser/ui/tabs/split_tab_metrics.h"
#include "chrome/browser/ui/tabs/tab_strip_model.h"
#include "components/split_tabs/split_tab_visual_data.h"
#include "components/tabs/public/split_tab_data.h"
#include "components/tabs/public/tab_interface.h"
#include "testing/gtest/include/gtest/gtest.h"
#include "url/gurl.h"

namespace ahoi::session {

// Applies split records of another Mac to a real tab strip. The pages of the
// test were never loaded, like most pages of a restored window.
class WorkspaceStructureApplyTest : public test_support::SessionBridgeTest {
 protected:
  void SetUp() override {
    SessionBridgeTest::SetUp();
    for (int index = 0; index < 4; ++index) {
      AddTab(browser(), GURL("https://split.test/" +
                             base::NumberToString(index)));
      tabs_.push_back(model()->GetActiveTab());
      task_environment()->RunUntilIdle();
    }
    controller_ =
        std::make_unique<WorkspaceStructureController>(bridge_, profile());
  }

  void TearDown() override {
    controller_.reset();
    tabs_.clear();
    SessionBridgeTest::TearDown();
  }

  TabStripModel* model() { return browser()->GetTabStripModel(); }
  void Activate(size_t index) {
    model()->ActivateTabAt(model()->GetIndexOfTab(tabs_[index]));
  }

  sync::SplitGroupRecord Record(std::vector<size_t> members) {
    sync::SplitGroupRecord record{.id = base::Uuid::GenerateRandomV4()};
    record.workspace_id = *bridge_->GetWorkspaceForTab(tabs_[members[0]]);
    for (const size_t member : members) {
      record.topology.member_ids.push_back(
          *bridge_->FindSharedTreeNodeIdForTab(tabs_[member]));
    }
    return record;
  }

  bool Join(const sync::SplitGroupRecord& record,
            split_tabs::SplitTabId* applied,
            std::optional<split_tabs::SplitTabId> native = std::nullopt) {
    return MaterializeNativeSplit(
        *bridge_,
        {record.id, record.workspace_id, record.topology, record.ratios},
        native, applied, base::BindRepeating([] { return true; }));
  }

  void AddEntry(const sync::SplitGroupRecord& record,
                const std::string& token) {
    WorkspaceStructureEntry entry;
    entry.record = record;
    entry.native_split_token = token;
    controller_->state_.entries.insert_or_assign(record.id, std::move(entry));
  }
  void ApplyEntries() {
    controller_->MaterializeSplits(controller_->LocalAuthority());
  }
  size_t ReadRemoteWithoutRecords() {
    sync::WorkspaceStructureProjection projection;
    projection.initial_fetch_complete = true;
    projection.authorization = base::BindRepeating([] { return true; });
    controller_->OnRemote(std::move(projection));
    return controller_->state_.entries.size();
  }
  bool AbandonLeavesUnblocked(const base::Uuid& id) {
    controller_->state_.entries.at(id).pending = "unfinished";
    controller_->AbandonPublication(id);
    return controller_->state_.entries.at(id).pending.empty() &&
           !controller_->blocked_publications_.contains(id);
  }

  std::vector<raw_ptr<tabs::TabInterface>> tabs_;
  std::unique_ptr<WorkspaceStructureController> controller_;
};

TEST_F(WorkspaceStructureApplyTest, NeverLoadedPagesJoinUnlessOnScreen) {
  const auto record = Record({0, 1});
  auto applied = split_tabs::SplitTabId::CreateEmpty();
  Activate(0);
  EXPECT_FALSE(Join(record, &applied));
  EXPECT_FALSE(tabs_[0]->GetSplit());

  Activate(3);
  EXPECT_TRUE(Join(record, &applied));
  ASSERT_TRUE(tabs_[0]->GetSplit());
  EXPECT_EQ(tabs_[0]->GetSplit(), tabs_[1]->GetSplit());
  EXPECT_EQ(tabs_[3], model()->GetActiveTab());
}

TEST_F(WorkspaceStructureApplyTest, NewRatioAppliesToSplitOnScreen) {
  auto record = Record({0, 1});
  auto applied = split_tabs::SplitTabId::CreateEmpty();
  Activate(3);
  ASSERT_TRUE(Join(record, &applied));
  Activate(0);
  record.ratios.primary = sync::SharedSplitRatios::kScale / 4 * 3;
  EXPECT_TRUE(Join(record, &applied, applied));
  EXPECT_NEAR(0.75,
              model()->GetSplitData(applied)->visual_data()->split_ratio(),
              0.01);
  EXPECT_EQ(tabs_[0], model()->GetActiveTab());
}

TEST_F(WorkspaceStructureApplyTest, DissolveAppliesEvenToSplitOnScreen) {
  auto record = Record({0, 1});
  auto applied = split_tabs::SplitTabId::CreateEmpty();
  Activate(3);
  ASSERT_TRUE(Join(record, &applied));
  Activate(0);
  const int count = model()->count();

  record.tombstone = true;
  AddEntry(record, applied.ToString());
  ApplyEntries();
  EXPECT_FALSE(model()->ContainsSplit(applied));
  // Every page stays open and the user stays where they were.
  EXPECT_EQ(count, model()->count());
  EXPECT_EQ(tabs_[0], model()->GetActiveTab());
}

TEST_F(WorkspaceStructureApplyTest, PaneMovesToItsNewSplitInOnePass) {
  auto old_record = Record({0, 1});
  auto applied = split_tabs::SplitTabId::CreateEmpty();
  Activate(3);
  ASSERT_TRUE(Join(old_record, &applied));
  // The new split's id sorts first, so it is visited before the old one.
  auto new_record = Record({1, 2});
  if (old_record.id < new_record.id) {
    std::swap(old_record.id, new_record.id);
  }
  old_record.tombstone = true;
  AddEntry(old_record, applied.ToString());
  AddEntry(new_record, "");
  ApplyEntries();
  EXPECT_FALSE(tabs_[0]->GetSplit());
  ASSERT_TRUE(tabs_[1]->GetSplit());
  EXPECT_EQ(tabs_[1]->GetSplit(), tabs_[2]->GetSplit());
}

TEST_F(WorkspaceStructureApplyTest, UnpublishedLeftoverIsDropped) {
  auto dissolved = Record({0, 1});
  dissolved.tombstone = true;
  AddEntry(dissolved, "");
  const auto live = Record({2, 3});
  AddEntry(live, "");
  EXPECT_EQ(1u, ReadRemoteWithoutRecords());
  EXPECT_TRUE(AbandonLeavesUnblocked(live.id));
}

TEST(SortKeyAfterTest, StaysShortAndAscending) {
  std::string key = "0000000040" + std::string(400, '@');
  for (int index = 0; index < 5000; ++index) {
    const std::string next = session_internal::SortKeyAfter(key);
    ASSERT_LT(key, next);
    ASSERT_EQ(16u, next.size());
    key = next;
  }
  EXPECT_EQ("a@", session_internal::SortKeyAfter("a"));
}

}  // namespace ahoi::session
