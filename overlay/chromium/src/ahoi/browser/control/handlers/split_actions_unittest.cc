// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#include "ahoi/browser/control/handlers/split_actions.h"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "base/token.h"
#include "base/values.h"
#include "testing/gtest/include/gtest/gtest.h"

namespace ahoi::control {
namespace {

// Minimal in-memory stand-in for one window's tab strip. It models exactly the
// facts the actions rely on: tab identity, split membership, pane order and the
// four-pane ceiling. It counts mutations so "no state change" is provable.
class FakeSplitTarget : public SplitActionTarget {
 public:
  struct SplitState {
    split_tabs::SplitTabVisualData visual_data;
    std::vector<std::string> members;
  };

  void AddTab(std::string tab_id) {
    tabs_.push_back({std::move(tab_id), std::nullopt});
  }

  int mutation_count() const { return mutation_count_; }
  std::optional<size_t> activated_pane() const { return activated_pane_; }

  const SplitState* Find(const split_tabs::SplitTabId& split_id) const {
    const auto it = splits_.find(split_id);
    return it == splits_.end() ? nullptr : &it->second;
  }

  // SplitActionTarget:
  std::optional<int> IndexOfTab(std::string_view tab_id) const override {
    for (size_t index = 0; index < tabs_.size(); ++index) {
      if (tabs_[index].id == tab_id) {
        return static_cast<int>(index);
      }
    }
    return std::nullopt;
  }

  std::optional<split_tabs::SplitTabId> SplitForTab(
      std::string_view tab_id) const override {
    for (const FakeTab& tab : tabs_) {
      if (tab.id == tab_id) {
        return tab.split_id;
      }
    }
    return std::nullopt;
  }

  std::optional<SplitSnapshot> SnapshotSplit(
      const split_tabs::SplitTabId& split_id) const override {
    const SplitState* state = Find(split_id);
    if (!state) {
      return std::nullopt;
    }
    return SplitSnapshot{.id = split_id,
                         .visual_data = state->visual_data,
                         .member_tab_ids = state->members};
  }

  std::optional<split_tabs::SplitTabId> CreateSplit(
      std::string_view first_tab_id,
      std::string_view second_tab_id,
      const split_tabs::SplitTabVisualData& visual_data) override {
    if (!IndexOfTab(first_tab_id) || !IndexOfTab(second_tab_id)) {
      return std::nullopt;
    }
    ++mutation_count_;
    const split_tabs::SplitTabId split_id =
        split_tabs::SplitTabId::FromRawToken(base::Token(0, ++next_token_));
    splits_.emplace(split_id,
                    SplitState{.visual_data = visual_data,
                               .members = {std::string(first_tab_id),
                                           std::string(second_tab_id)}});
    AssignSplit(first_tab_id, split_id);
    AssignSplit(second_tab_id, split_id);
    return split_id;
  }

  std::optional<split_tabs::SplitTabId> AddToSplit(
      const split_tabs::SplitTabId& split_id,
      std::string_view tab_id) override {
    const auto it = splits_.find(split_id);
    if (it == splits_.end() ||
        it->second.members.size() >=
            split_tabs::SplitTabVisualData::kMaxPanes ||
        !IndexOfTab(tab_id)) {
      return std::nullopt;
    }
    ++mutation_count_;
    it->second.members.emplace_back(tab_id);
    AssignSplit(tab_id, split_id);
    return split_id;
  }

  void SetLayout(const split_tabs::SplitTabId& split_id,
                 split_tabs::SplitTabLayout layout) override {
    const auto it = splits_.find(split_id);
    if (it == splits_.end()) {
      return;
    }
    ++mutation_count_;
    it->second.visual_data.set_split_layout(layout);
  }

  void SetRatio(const split_tabs::SplitTabId& split_id,
                size_t divider_index,
                double ratio) override {
    const auto it = splits_.find(split_id);
    if (it == splits_.end()) {
      return;
    }
    ++mutation_count_;
    if (divider_index == 0) {
      it->second.visual_data.set_split_ratio(ratio);
    } else {
      it->second.visual_data.set_secondary_split_ratio(ratio);
    }
  }

  void Reverse(const split_tabs::SplitTabId& split_id) override {
    const auto it = splits_.find(split_id);
    if (it == splits_.end()) {
      return;
    }
    ++mutation_count_;
    std::reverse(it->second.members.begin(), it->second.members.end());
  }

  void ActivatePane(const split_tabs::SplitTabId& split_id,
                    size_t pane_index) override {
    if (splits_.find(split_id) == splits_.end()) {
      return;
    }
    ++mutation_count_;
    activated_pane_ = pane_index;
  }

  void Dissolve(const split_tabs::SplitTabId& split_id) override {
    const auto it = splits_.find(split_id);
    if (it == splits_.end()) {
      return;
    }
    ++mutation_count_;
    for (const std::string& member : it->second.members) {
      AssignSplit(member, std::nullopt);
    }
    splits_.erase(it);
  }

 private:
  struct FakeTab {
    std::string id;
    std::optional<split_tabs::SplitTabId> split_id;
  };

  void AssignSplit(std::string_view tab_id,
                   std::optional<split_tabs::SplitTabId> split_id) {
    for (FakeTab& tab : tabs_) {
      if (tab.id == tab_id) {
        tab.split_id = split_id;
      }
    }
  }

  std::vector<FakeTab> tabs_;
  std::map<split_tabs::SplitTabId, SplitState> splits_;
  uint64_t next_token_ = 0;
  int mutation_count_ = 0;
  std::optional<size_t> activated_pane_;
};

ControlParams CreateParams(std::string_view tab_id,
                           std::string_view second_tab_id,
                           std::string_view layout) {
  ControlParams params;
  params.Set("tabId", std::string(tab_id));
  params.Set("secondTabId", std::string(second_tab_id));
  params.Set("layout", std::string(layout));
  return params;
}

ControlParams SplitParams(std::string_view split_id) {
  ControlParams params;
  params.Set("splitId", std::string(split_id));
  return params;
}

// Creates one split over tabs "1" and "2" and returns its ID.
split_tabs::SplitTabId CreateTwoPaneSplit(FakeSplitTarget& target) {
  target.AddTab("1");
  target.AddTab("2");
  const ControlResult result =
      SplitCreate(CreateParams("1", "2", "side_by_side"), target);
  EXPECT_TRUE(result.ok) << result.error_message;
  const std::string* split_id = result.value.FindString("splitId");
  EXPECT_TRUE(split_id);
  if (!split_id) {
    // The empty token makes every later lookup fail instead of crashing.
    return split_tabs::SplitTabId::CreateEmpty();
  }
  return SplitIdFromString(*split_id)
      .value_or(split_tabs::SplitTabId::CreateEmpty());
}

TEST(SplitActionsTest, SplitIdCodecRoundTripsAndRejectsJunk) {
  const split_tabs::SplitTabId split_id =
      split_tabs::SplitTabId::FromRawToken(base::Token(0x1234, 0x5678));
  const std::string encoded = SplitIdToString(split_id);
  EXPECT_FALSE(encoded.empty());
  EXPECT_EQ(std::optional<split_tabs::SplitTabId>(split_id),
            SplitIdFromString(encoded));

  EXPECT_FALSE(SplitIdFromString("").has_value());
  EXPECT_FALSE(SplitIdFromString("s3").has_value());
  EXPECT_FALSE(SplitIdFromString(std::string(32, '0')).has_value());
}

TEST(SplitActionsTest, DividerIndexStaysInsideThePaneCount) {
  EXPECT_TRUE(IsValidDividerIndex(2, 0));
  EXPECT_FALSE(IsValidDividerIndex(2, 1));
  EXPECT_TRUE(IsValidDividerIndex(3, 1));
  EXPECT_FALSE(IsValidDividerIndex(3, 2));
  EXPECT_TRUE(IsValidDividerIndex(4, 2));
  EXPECT_FALSE(IsValidDividerIndex(4, 3));
  EXPECT_FALSE(IsValidDividerIndex(1, 0));
  EXPECT_FALSE(IsValidDividerIndex(5, 0));
}

TEST(SplitActionsTest, LayoutNamesMapToModelOrientations) {
  EXPECT_EQ(std::optional<split_tabs::SplitTabLayout>(
                split_tabs::SplitTabLayout::kSideBySide),
            SplitLayoutFromName("side_by_side"));
  EXPECT_EQ(std::optional<split_tabs::SplitTabLayout>(
                split_tabs::SplitTabLayout::kStacked),
            SplitLayoutFromName("stacked"));
  EXPECT_FALSE(SplitLayoutFromName("two-columns").has_value());
  EXPECT_FALSE(SplitLayoutFromName("").has_value());
}

TEST(SplitActionsTest, CreateBuildsSplitWithRequestedLayout) {
  FakeSplitTarget target;
  target.AddTab("1");
  target.AddTab("2");

  const ControlResult result =
      SplitCreate(CreateParams("1", "2", "stacked"), target);

  ASSERT_TRUE(result.ok) << result.error_message;
  EXPECT_TRUE(result.value.FindBool("ok").value_or(false));
  const std::string* split_id = result.value.FindString("splitId");
  ASSERT_TRUE(split_id);
  const std::optional<split_tabs::SplitTabId> parsed =
      SplitIdFromString(*split_id);
  ASSERT_TRUE(parsed);
  const FakeSplitTarget::SplitState* state = target.Find(*parsed);
  ASSERT_TRUE(state);
  EXPECT_EQ(split_tabs::SplitTabLayout::kStacked,
            state->visual_data.split_layout());
  EXPECT_EQ((std::vector<std::string>{"1", "2"}), state->members);
  EXPECT_EQ(1, target.mutation_count());
  EXPECT_EQ(parsed, target.SplitForTab("1"));
  EXPECT_EQ(parsed, target.SplitForTab("2"));
}

TEST(SplitActionsTest, CreateRejectsBadParamsWithoutStateChange) {
  FakeSplitTarget target;
  target.AddTab("1");
  target.AddTab("2");

  const ControlResult identical =
      SplitCreate(CreateParams("1", "1", "side_by_side"), target);
  EXPECT_FALSE(identical.ok);
  EXPECT_EQ("invalid_params", identical.error_code);

  const ControlResult bad_layout =
      SplitCreate(CreateParams("1", "2", "four-grid"), target);
  EXPECT_FALSE(bad_layout.ok);
  EXPECT_EQ("invalid_params", bad_layout.error_code);

  ControlParams missing_layout;
  missing_layout.Set("tabId", std::string("1"));
  missing_layout.Set("secondTabId", std::string("2"));
  const ControlResult missing = SplitCreate(missing_layout, target);
  EXPECT_FALSE(missing.ok);
  EXPECT_EQ("invalid_params", missing.error_code);

  EXPECT_EQ(0, target.mutation_count());
}

TEST(SplitActionsTest, CreateRejectsUnknownTabAsNotFound) {
  FakeSplitTarget target;
  target.AddTab("1");

  const ControlResult result =
      SplitCreate(CreateParams("1", "9", "side_by_side"), target);
  EXPECT_FALSE(result.ok);
  EXPECT_EQ("not_found", result.error_code);
  EXPECT_EQ(0, target.mutation_count());
}

TEST(SplitActionsTest, CreateRejectsTabAlreadyInSplitAsConflict) {
  FakeSplitTarget target;
  const split_tabs::SplitTabId split_id = CreateTwoPaneSplit(target);
  target.AddTab("3");

  const ControlResult result =
      SplitCreate(CreateParams("3", "1", "side_by_side"), target);
  EXPECT_FALSE(result.ok);
  EXPECT_EQ("conflict", result.error_code);
  ASSERT_TRUE(target.Find(split_id));
  EXPECT_EQ(1, target.mutation_count());
}

TEST(SplitActionsTest, AddGrowsSplitAndKeepsIdentity) {
  FakeSplitTarget target;
  const split_tabs::SplitTabId split_id = CreateTwoPaneSplit(target);
  target.AddTab("3");

  ControlParams params = SplitParams(SplitIdToString(split_id));
  params.Set("tabId", std::string("3"));
  const ControlResult result = SplitAdd(params, target);

  ASSERT_TRUE(result.ok) << result.error_message;
  const std::string* returned = result.value.FindString("splitId");
  ASSERT_TRUE(returned);
  EXPECT_EQ(SplitIdToString(split_id), *returned);
  const FakeSplitTarget::SplitState* state = target.Find(split_id);
  ASSERT_TRUE(state);
  EXPECT_EQ((std::vector<std::string>{"1", "2", "3"}), state->members);
  EXPECT_EQ(split_id, target.SplitForTab("3"));
}

TEST(SplitActionsTest, AddRejectsFifthPaneWithoutStateChange) {
  FakeSplitTarget target;
  const split_tabs::SplitTabId split_id = CreateTwoPaneSplit(target);
  target.AddTab("3");
  target.AddTab("4");
  target.AddTab("5");

  for (const char* tab_id : {"3", "4"}) {
    ControlParams params = SplitParams(SplitIdToString(split_id));
    params.Set("tabId", std::string(tab_id));
    ASSERT_TRUE(SplitAdd(params, target).ok);
  }
  const FakeSplitTarget::SplitState* full = target.Find(split_id);
  ASSERT_TRUE(full);
  ASSERT_EQ(4u, full->members.size());
  const int mutations_before = target.mutation_count();

  ControlParams fifth = SplitParams(SplitIdToString(split_id));
  fifth.Set("tabId", std::string("5"));
  const ControlResult result = SplitAdd(fifth, target);

  EXPECT_FALSE(result.ok);
  EXPECT_EQ("split_limit", result.error_code);
  EXPECT_EQ(mutations_before, target.mutation_count());
  const FakeSplitTarget::SplitState* unchanged = target.Find(split_id);
  ASSERT_TRUE(unchanged);
  EXPECT_EQ((std::vector<std::string>{"1", "2", "3", "4"}), unchanged->members);
  EXPECT_FALSE(target.SplitForTab("5").has_value());
}

TEST(SplitActionsTest, AddRejectsUnknownIds) {
  FakeSplitTarget target;
  const split_tabs::SplitTabId split_id = CreateTwoPaneSplit(target);

  ControlParams unknown_tab = SplitParams(SplitIdToString(split_id));
  unknown_tab.Set("tabId", std::string("42"));
  const ControlResult tab_result = SplitAdd(unknown_tab, target);
  EXPECT_FALSE(tab_result.ok);
  EXPECT_EQ("not_found", tab_result.error_code);

  ControlParams unknown_split = SplitParams(SplitIdToString(
      split_tabs::SplitTabId::FromRawToken(base::Token(9, 9))));
  unknown_split.Set("tabId", std::string("1"));
  const ControlResult split_result = SplitAdd(unknown_split, target);
  EXPECT_FALSE(split_result.ok);
  EXPECT_EQ("not_found", split_result.error_code);
  EXPECT_EQ(1, target.mutation_count());
}

TEST(SplitActionsTest, AddRejectsTabFromAnotherSplitAsConflict) {
  FakeSplitTarget target;
  const split_tabs::SplitTabId split_id = CreateTwoPaneSplit(target);
  target.AddTab("3");
  target.AddTab("4");
  const ControlResult other =
      SplitCreate(CreateParams("3", "4", "side_by_side"), target);
  ASSERT_TRUE(other.ok) << other.error_message;

  ControlParams params = SplitParams(SplitIdToString(split_id));
  params.Set("tabId", std::string("3"));
  const ControlResult result = SplitAdd(params, target);
  EXPECT_FALSE(result.ok);
  EXPECT_EQ("conflict", result.error_code);
  ASSERT_TRUE(target.Find(split_id));
  EXPECT_EQ(2u, target.Find(split_id)->members.size());
}

TEST(SplitActionsTest, LayoutChangesOrientationAndReversesOnRequest) {
  FakeSplitTarget target;
  const split_tabs::SplitTabId split_id = CreateTwoPaneSplit(target);

  ControlParams params = SplitParams(SplitIdToString(split_id));
  params.Set("layout", std::string("stacked"));
  const ControlResult result = SplitLayout(params, target);
  ASSERT_TRUE(result.ok) << result.error_message;
  ASSERT_TRUE(target.Find(split_id));
  EXPECT_EQ(split_tabs::SplitTabLayout::kStacked,
            target.Find(split_id)->visual_data.split_layout());
  EXPECT_EQ((std::vector<std::string>{"1", "2"}),
            target.Find(split_id)->members);

  params.Set("reverse", true);
  const ControlResult reversed = SplitLayout(params, target);
  ASSERT_TRUE(reversed.ok) << reversed.error_message;
  EXPECT_EQ((std::vector<std::string>{"2", "1"}),
            target.Find(split_id)->members);
}

TEST(SplitActionsTest, LayoutRejectsBadInputAndUnknownSplit) {
  FakeSplitTarget target;
  const split_tabs::SplitTabId split_id = CreateTwoPaneSplit(target);

  ControlParams bad_layout = SplitParams(SplitIdToString(split_id));
  bad_layout.Set("layout", std::string("main-left"));
  const ControlResult layout_result = SplitLayout(bad_layout, target);
  EXPECT_FALSE(layout_result.ok);
  EXPECT_EQ("invalid_params", layout_result.error_code);

  ControlParams bad_reverse = SplitParams(SplitIdToString(split_id));
  bad_reverse.Set("layout", std::string("stacked"));
  bad_reverse.Set("reverse", std::string("yes"));
  const ControlResult reverse_result = SplitLayout(bad_reverse, target);
  EXPECT_FALSE(reverse_result.ok);
  EXPECT_EQ("invalid_params", reverse_result.error_code);

  ControlParams unknown = SplitParams(SplitIdToString(
      split_tabs::SplitTabId::FromRawToken(base::Token(7, 7))));
  unknown.Set("layout", std::string("stacked"));
  const ControlResult unknown_result = SplitLayout(unknown, target);
  EXPECT_FALSE(unknown_result.ok);
  EXPECT_EQ("not_found", unknown_result.error_code);

  EXPECT_EQ(1, target.mutation_count());
}

TEST(SplitActionsTest, RatioSetsPrimaryAndSecondaryDividers) {
  FakeSplitTarget target;
  const split_tabs::SplitTabId split_id = CreateTwoPaneSplit(target);
  target.AddTab("3");
  ControlParams add = SplitParams(SplitIdToString(split_id));
  add.Set("tabId", std::string("3"));
  ASSERT_TRUE(SplitAdd(add, target).ok);

  ControlParams primary = SplitParams(SplitIdToString(split_id));
  primary.Set("divider", 0);
  primary.Set("ratio", 0.35);
  ASSERT_TRUE(SplitRatio(primary, target).ok);
  const FakeSplitTarget::SplitState* state = target.Find(split_id);
  ASSERT_TRUE(state);
  EXPECT_DOUBLE_EQ(0.35, state->visual_data.split_ratio());

  ControlParams secondary = SplitParams(SplitIdToString(split_id));
  secondary.Set("divider", 1);
  secondary.Set("ratio", 1);
  ASSERT_TRUE(SplitRatio(secondary, target).ok);
  EXPECT_DOUBLE_EQ(1.0, state->visual_data.secondary_split_ratio());
}

TEST(SplitActionsTest, RatioRejectsValuesOutsideTheContract) {
  FakeSplitTarget target;
  const split_tabs::SplitTabId split_id = CreateTwoPaneSplit(target);
  const int mutations_before = target.mutation_count();

  ControlParams too_large = SplitParams(SplitIdToString(split_id));
  too_large.Set("divider", 0);
  too_large.Set("ratio", 1.5);
  const ControlResult large = SplitRatio(too_large, target);
  EXPECT_FALSE(large.ok);
  EXPECT_EQ("invalid_params", large.error_code);

  ControlParams negative = SplitParams(SplitIdToString(split_id));
  negative.Set("divider", 0);
  negative.Set("ratio", -0.1);
  EXPECT_EQ("invalid_params", SplitRatio(negative, target).error_code);

  ControlParams negative_divider = SplitParams(SplitIdToString(split_id));
  negative_divider.Set("divider", -1);
  negative_divider.Set("ratio", 0.5);
  EXPECT_EQ("invalid_params", SplitRatio(negative_divider, target).error_code);

  // A two-pane split has exactly one divider.
  ControlParams second_divider = SplitParams(SplitIdToString(split_id));
  second_divider.Set("divider", 1);
  second_divider.Set("ratio", 0.5);
  EXPECT_EQ("invalid_params", SplitRatio(second_divider, target).error_code);

  ControlParams missing_ratio = SplitParams(SplitIdToString(split_id));
  missing_ratio.Set("divider", 0);
  EXPECT_EQ("invalid_params", SplitRatio(missing_ratio, target).error_code);

  EXPECT_EQ(mutations_before, target.mutation_count());
}

TEST(SplitActionsTest, FocusActivatesTheRequestedPane) {
  FakeSplitTarget target;
  const split_tabs::SplitTabId split_id = CreateTwoPaneSplit(target);

  ControlParams params = SplitParams(SplitIdToString(split_id));
  params.Set("paneIndex", 1);
  const ControlResult result = SplitFocus(params, target);

  ASSERT_TRUE(result.ok) << result.error_message;
  EXPECT_EQ(std::optional<size_t>(1), target.activated_pane());
}

TEST(SplitActionsTest, FocusRejectsPaneOutsideTheSplit) {
  FakeSplitTarget target;
  const split_tabs::SplitTabId split_id = CreateTwoPaneSplit(target);
  const int mutations_before = target.mutation_count();

  ControlParams params = SplitParams(SplitIdToString(split_id));
  params.Set("paneIndex", 2);
  const ControlResult result = SplitFocus(params, target);
  EXPECT_FALSE(result.ok);
  EXPECT_EQ("invalid_params", result.error_code);

  ControlParams negative = SplitParams(SplitIdToString(split_id));
  negative.Set("paneIndex", -1);
  EXPECT_EQ("invalid_params", SplitFocus(negative, target).error_code);

  EXPECT_EQ(mutations_before, target.mutation_count());
  EXPECT_FALSE(target.activated_pane().has_value());
}

TEST(SplitActionsTest, DissolveKeepsEveryTabOpen) {
  FakeSplitTarget target;
  const split_tabs::SplitTabId split_id = CreateTwoPaneSplit(target);
  target.AddTab("3");
  ControlParams add = SplitParams(SplitIdToString(split_id));
  add.Set("tabId", std::string("3"));
  ASSERT_TRUE(SplitAdd(add, target).ok);

  const ControlResult result =
      SplitDissolve(SplitParams(SplitIdToString(split_id)), target);

  ASSERT_TRUE(result.ok) << result.error_message;
  const base::ListValue* tab_ids = result.value.FindList("tabIds");
  ASSERT_TRUE(tab_ids);
  ASSERT_EQ(3u, tab_ids->size());
  EXPECT_EQ("1", (*tab_ids)[0].GetString());
  EXPECT_EQ("2", (*tab_ids)[1].GetString());
  EXPECT_EQ("3", (*tab_ids)[2].GetString());

  // AC-26: the group is gone, the tabs are not.
  EXPECT_FALSE(target.Find(split_id));
  for (const char* tab_id : {"1", "2", "3"}) {
    EXPECT_TRUE(target.IndexOfTab(tab_id).has_value());
    EXPECT_FALSE(target.SplitForTab(tab_id).has_value());
  }
}

TEST(SplitActionsTest, DissolveRejectsUnknownSplit) {
  FakeSplitTarget target;
  const split_tabs::SplitTabId unknown =
      split_tabs::SplitTabId::FromRawToken(base::Token(3, 3));
  const ControlResult result =
      SplitDissolve(SplitParams(SplitIdToString(unknown)), target);
  EXPECT_FALSE(result.ok);
  EXPECT_EQ("not_found", result.error_code);
  EXPECT_EQ(0, target.mutation_count());
}

}  // namespace
}  // namespace ahoi::control
