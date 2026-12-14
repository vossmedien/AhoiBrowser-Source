// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#include "ahoi/browser/ui/startup/first_run_flow.h"

#include <set>
#include <string>

#include "testing/gtest/include/gtest/gtest.h"

namespace ahoi::startup {
namespace {

FirstRunEligibility EligibleLaunch() {
  return {.is_first_run = true,
          .is_process_startup = true,
          .is_new_profile = true,
          .is_regular_profile = true,
          .has_explicit_command_line_intent = false};
}

TEST(FirstRunEligibilityTest, EmptyDataDirectoryShowsTheSetup) {
  EXPECT_TRUE(ShouldShowFirstRun(EligibleLaunch()));
}

TEST(FirstRunEligibilityTest, NothingShowsByDefault) {
  EXPECT_FALSE(ShouldShowFirstRun(FirstRunEligibility()));
}

// A data directory that was used before never sees the setup again, whatever
// else is true about the launch.
TEST(FirstRunEligibilityTest, UsedDataDirectoryNeverShowsTheSetup) {
  FirstRunEligibility launch = EligibleLaunch();
  launch.is_first_run = false;
  EXPECT_FALSE(ShouldShowFirstRun(launch));
}

TEST(FirstRunEligibilityTest, EveryConditionIsRequired) {
  {
    FirstRunEligibility launch = EligibleLaunch();
    launch.is_process_startup = false;
    EXPECT_FALSE(ShouldShowFirstRun(launch)) << "later window";
  }
  {
    FirstRunEligibility launch = EligibleLaunch();
    launch.is_new_profile = false;
    EXPECT_FALSE(ShouldShowFirstRun(launch)) << "existing profile";
  }
  {
    FirstRunEligibility launch = EligibleLaunch();
    launch.is_regular_profile = false;
    EXPECT_FALSE(ShouldShowFirstRun(launch)) << "incognito or guest";
  }
  {
    FirstRunEligibility launch = EligibleLaunch();
    launch.has_explicit_command_line_intent = true;
    EXPECT_FALSE(ShouldShowFirstRun(launch)) << "launch names a URL";
  }
}

TEST(FirstRunFlowTest, HasAtMostThreeSteps) {
  EXPECT_EQ(3, kFirstRunStepCount);

  FirstRunFlow flow;
  int shown = 0;
  while (flow.step() != FirstRunStep::kDone) {
    ++shown;
    EXPECT_EQ(shown, flow.step_number());
    switch (flow.step()) {
      case FirstRunStep::kSource:
        ASSERT_TRUE(flow.ChooseSource(FirstRunSource::kArc));
        break;
      case FirstRunStep::kPreset:
        ASSERT_TRUE(flow.AcceptPreset());
        break;
      case FirstRunStep::kImport:
        ASSERT_TRUE(flow.AcceptImport());
        break;
      case FirstRunStep::kDone:
        FAIL();
    }
  }
  EXPECT_EQ(kFirstRunStepCount, shown);
  EXPECT_EQ(0, flow.step_number());
}

TEST(FirstRunFlowTest, AcceptingEveryStepAppliesPresetAndImport) {
  FirstRunFlow flow;
  EXPECT_EQ(FirstRunStep::kSource, flow.step());
  EXPECT_FALSE(flow.source());

  EXPECT_TRUE(flow.ChooseSource(FirstRunSource::kChrome));
  EXPECT_EQ(FirstRunStep::kPreset, flow.step());
  EXPECT_EQ(FirstRunSource::kChrome, flow.source());
  EXPECT_FALSE(flow.preset_accepted());

  EXPECT_TRUE(flow.AcceptPreset());
  EXPECT_EQ(FirstRunStep::kImport, flow.step());
  EXPECT_TRUE(flow.preset_accepted());
  EXPECT_FALSE(flow.import_accepted());

  EXPECT_TRUE(flow.AcceptImport());
  EXPECT_EQ(FirstRunStep::kDone, flow.step());
  EXPECT_TRUE(flow.import_accepted());
}

// Without a previous browser there is nothing to preset or to import.
TEST(FirstRunFlowTest, SkippingTheFirstStepEndsTheSetupUnchanged) {
  FirstRunFlow flow;
  EXPECT_TRUE(flow.Skip());
  EXPECT_EQ(FirstRunStep::kDone, flow.step());
  EXPECT_FALSE(flow.source());
  EXPECT_FALSE(flow.preset_accepted());
  EXPECT_FALSE(flow.import_accepted());
}

TEST(FirstRunFlowTest, SkippingThePresetStillOffersTheImport) {
  FirstRunFlow flow;
  ASSERT_TRUE(flow.ChooseSource(FirstRunSource::kArc));
  EXPECT_TRUE(flow.Skip());
  EXPECT_EQ(FirstRunStep::kImport, flow.step());
  EXPECT_FALSE(flow.preset_accepted());

  EXPECT_TRUE(flow.AcceptImport());
  EXPECT_TRUE(flow.import_accepted());
  EXPECT_FALSE(flow.preset_accepted());
}

TEST(FirstRunFlowTest, SkippingTheImportKeepsThePreset) {
  FirstRunFlow flow;
  ASSERT_TRUE(flow.ChooseSource(FirstRunSource::kArc));
  ASSERT_TRUE(flow.AcceptPreset());
  EXPECT_TRUE(flow.Skip());
  EXPECT_EQ(FirstRunStep::kDone, flow.step());
  EXPECT_TRUE(flow.preset_accepted());
  EXPECT_FALSE(flow.import_accepted());
}

TEST(FirstRunFlowTest, EveryStepCanBeSkipped) {
  FirstRunFlow flow;
  ASSERT_TRUE(flow.ChooseSource(FirstRunSource::kEdge));
  EXPECT_TRUE(flow.Skip());
  EXPECT_TRUE(flow.Skip());
  EXPECT_EQ(FirstRunStep::kDone, flow.step());
  EXPECT_FALSE(flow.preset_accepted());
  EXPECT_FALSE(flow.import_accepted());
  EXPECT_FALSE(flow.Skip());
}

// Closing a step is not consent to the steps behind it.
TEST(FirstRunFlowTest, DismissingAnyStepEndsTheSetup) {
  {
    FirstRunFlow flow;
    EXPECT_TRUE(flow.Dismiss());
    EXPECT_EQ(FirstRunStep::kDone, flow.step());
    EXPECT_FALSE(flow.source());
  }
  {
    FirstRunFlow flow;
    ASSERT_TRUE(flow.ChooseSource(FirstRunSource::kArc));
    EXPECT_TRUE(flow.Dismiss());
    EXPECT_EQ(FirstRunStep::kDone, flow.step());
    EXPECT_FALSE(flow.preset_accepted());
    EXPECT_FALSE(flow.import_accepted());
  }
  {
    FirstRunFlow flow;
    ASSERT_TRUE(flow.ChooseSource(FirstRunSource::kArc));
    ASSERT_TRUE(flow.AcceptPreset());
    EXPECT_TRUE(flow.Dismiss());
    EXPECT_EQ(FirstRunStep::kDone, flow.step());
    EXPECT_TRUE(flow.preset_accepted());
    EXPECT_FALSE(flow.import_accepted());
    EXPECT_FALSE(flow.Dismiss());
  }
}

TEST(FirstRunFlowTest, TransitionsOfOtherStepsChangeNothing) {
  FirstRunFlow flow;
  EXPECT_FALSE(flow.AcceptPreset());
  EXPECT_FALSE(flow.AcceptImport());
  EXPECT_EQ(FirstRunStep::kSource, flow.step());

  ASSERT_TRUE(flow.ChooseSource(FirstRunSource::kBrave));
  EXPECT_FALSE(flow.ChooseSource(FirstRunSource::kArc));
  EXPECT_FALSE(flow.AcceptImport());
  EXPECT_EQ(FirstRunStep::kPreset, flow.step());
  EXPECT_EQ(FirstRunSource::kBrave, flow.source());
  EXPECT_FALSE(flow.import_accepted());

  ASSERT_TRUE(flow.AcceptPreset());
  EXPECT_FALSE(flow.AcceptPreset());
  EXPECT_FALSE(flow.ChooseSource(FirstRunSource::kArc));
  EXPECT_EQ(FirstRunStep::kImport, flow.step());

  ASSERT_TRUE(flow.AcceptImport());
  EXPECT_FALSE(flow.ChooseSource(FirstRunSource::kArc));
  EXPECT_FALSE(flow.AcceptPreset());
  EXPECT_FALSE(flow.AcceptImport());
  EXPECT_EQ(FirstRunStep::kDone, flow.step());
  EXPECT_EQ(FirstRunSource::kBrave, flow.source());
}

TEST(FirstRunSourceTest, EverySourceIsOfferedOnceWithItsOwnEntry) {
  std::set<std::string> keys;
  std::set<std::u16string> names;
  for (const FirstRunSource source : kFirstRunSources) {
    const FirstRunSourceInfo& info = GetFirstRunSourceInfo(source);
    EXPECT_EQ(source, info.source);
    EXPECT_FALSE(info.key.empty());
    EXPECT_FALSE(info.name.empty());
    EXPECT_TRUE(keys.insert(std::string(info.key)).second) << info.key;
    EXPECT_TRUE(names.insert(std::u16string(info.name)).second) << info.key;
  }
  EXPECT_EQ(kFirstRunSources.size(), keys.size());
}

TEST(FirstRunSourceTest, ArcAndChromeGetDifferentPresets) {
  const FirstRunPreset arc = GetFirstRunPreset(FirstRunSource::kArc);
  const FirstRunPreset chrome = GetFirstRunPreset(FirstRunSource::kChrome);
  EXPECT_NE(arc, chrome);

  // Sidebar.
  EXPECT_FALSE(arc.sidebar_bookmarks_visible);
  EXPECT_TRUE(chrome.sidebar_bookmarks_visible);
  // Tab behaviour.
  EXPECT_TRUE(arc.continue_last_session);
  EXPECT_FALSE(chrome.continue_last_session);
  EXPECT_TRUE(arc.auto_peek_from_saved_pages);
  EXPECT_FALSE(chrome.auto_peek_from_saved_pages);
  EXPECT_TRUE(arc.peek_on_shift_click);
  EXPECT_FALSE(chrome.peek_on_shift_click);
}

TEST(FirstRunSourceTest, SourcesMapToTheirPresetKind) {
  const auto kind = [](FirstRunSource source) {
    return GetFirstRunSourceInfo(source).preset;
  };
  EXPECT_EQ(FirstRunPresetKind::kArcLike, kind(FirstRunSource::kArc));
  EXPECT_EQ(FirstRunPresetKind::kArcLike, kind(FirstRunSource::kZen));
  for (const FirstRunSource source :
       {FirstRunSource::kChrome, FirstRunSource::kBrave,
        FirstRunSource::kVivaldi, FirstRunSource::kEdge,
        FirstRunSource::kSafari, FirstRunSource::kFirefox}) {
    EXPECT_EQ(FirstRunPresetKind::kClassic, kind(source))
        << GetFirstRunSourceInfo(source).key;
  }
  for (const FirstRunSource source : kFirstRunSources) {
    EXPECT_EQ(GetFirstRunPreset(kind(source)), GetFirstRunPreset(source));
  }
}

TEST(FirstRunSourceTest, SourcesMapToTheirImporter) {
  const auto importer = [](FirstRunSource source) {
    return GetFirstRunSourceInfo(source).importer;
  };
  EXPECT_EQ(FirstRunImporter::kArc, importer(FirstRunSource::kArc));
  EXPECT_EQ(FirstRunImporter::kZen, importer(FirstRunSource::kZen));
  for (const FirstRunSource source :
       {FirstRunSource::kChrome, FirstRunSource::kBrave,
        FirstRunSource::kVivaldi, FirstRunSource::kEdge}) {
    EXPECT_EQ(FirstRunImporter::kChromiumFamily, importer(source))
        << GetFirstRunSourceInfo(source).key;
  }
  EXPECT_EQ(FirstRunImporter::kChromiumBuiltIn,
            importer(FirstRunSource::kSafari));
  EXPECT_EQ(FirstRunImporter::kChromiumBuiltIn,
            importer(FirstRunSource::kFirefox));
}

TEST(FirstRunSourceTest, ImportUrlNamesTheChosenSource) {
  EXPECT_EQ("chrome://settings/importData?ahoiSource=arc",
            GetFirstRunImportUrl(FirstRunSource::kArc));
  EXPECT_EQ("chrome://settings/importData?ahoiSource=chrome",
            GetFirstRunImportUrl(FirstRunSource::kChrome));
  EXPECT_EQ("chrome://settings/importData?ahoiSource=edge",
            GetFirstRunImportUrl(FirstRunSource::kEdge));
}

}  // namespace
}  // namespace ahoi::startup
