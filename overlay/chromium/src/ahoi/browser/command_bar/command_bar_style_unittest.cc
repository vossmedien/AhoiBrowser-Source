// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#include "ahoi/browser/command_bar/command_bar_style.h"

#include <memory>
#include <optional>

#include "ahoi/browser/command_bar/command_bar_decorations.h"
#include "ahoi/browser/command_bar/command_bar_result_row.h"
#include "ahoi/browser/command_bar/command_bar_types.h"
#include "ahoi/browser/navigation/command_service.h"
#include "ahoi/browser/ui/visual_style.h"
#include "base/functional/bind.h"
#include "base/functional/callback_helpers.h"
#include "chrome/grit/generated_resources.h"
#include "testing/gtest/include/gtest/gtest.h"
#include "third_party/skia/include/core/SkColor.h"
#include "ui/base/resource/resource_bundle.h"
#include "ui/color/color_id.h"
#include "ui/color/color_mixer.h"
#include "ui/color/color_provider.h"
#include "ui/color/color_recipe.h"
#include "ui/events/event.h"
#include "ui/views/bubble/bubble_border.h"
#include "ui/views/bubble/bubble_dialog_delegate_view.h"
#include "ui/views/test/views_test_base.h"
#include "ui/views/view.h"
#include "url/gurl.h"

namespace ahoi {

namespace {

constexpr SkColor kSemanticAccent = SkColorSetRGB(0x00, 0x6B, 0x73);

// A provider whose surface is dark or light, with a known accent.
void FillProvider(ui::ColorProvider& provider, bool dark) {
  ui::ColorMixer& mixer = provider.AddMixer();
  mixer[ui::kColorSysSurface] = {dark ? SkColorSetRGB(0x20, 0x20, 0x20)
                                      : SkColorSetRGB(0xFA, 0xFB, 0xFA)};
  mixer[visual_style::kAccent] = {kSemanticAccent};
}

CommandBarSuggestion Row(CommandBarSuggestionKind kind) {
  CommandBarSuggestion row{.kind = kind, .title = u"fuchs"};
  if (kind == CommandBarSuggestionKind::kWebNavigation ||
      kind == CommandBarSuggestionKind::kWebGuessedSite) {
    row.subtitle = u"Website";
    row.destination_url = GURL("https://fuchs.de/");
  }
  if (kind == CommandBarSuggestionKind::kLocalItem) {
    row.subtitle = u"fuchs.de";
    row.secondary_text = u"Verlauf";
    row.item = CommandItem{.type = CommandItemType::kHistory,
                           .stable_id = "h",
                           .url = GURL("https://fuchs.de/")};
  }
  return row;
}

class CommandBarStyleTest : public views::ViewsTestBase {
 protected:
  void SetUp() override {
    views::ViewsTestBase::SetUp();
    auto& bundle = ui::ResourceBundle::GetSharedInstance();
    bundle.OverrideLocaleStringResource(IDS_AHOI_COMMAND_BAR_CURRENT_TAB,
                                        u"Aktueller Tab");
    bundle.OverrideLocaleStringResource(IDS_AHOI_COMMAND_BAR_WEB_SUGGESTION,
                                        u"Web-Vorschlag");
  }

  std::unique_ptr<CommandBarResultRow> CreateRow(
      const CommandBarSuggestion& suggestion) {
    return std::make_unique<CommandBarResultRow>(
        suggestion, views::Button::PressedCallback(), base::DoNothing(),
        base::BindRepeating([](const ui::KeyEvent&) { return false; }));
  }
};

}  // namespace

TEST(CommandBarPaletteTest, DarkAppearanceUsesTheMockupValues) {
  EXPECT_EQ(GetCommandBarDarkColor(CommandBarColor::kPanel),
            SkColorSetRGB(0x27, 0x26, 0x31));
  EXPECT_EQ(GetCommandBarDarkColor(CommandBarColor::kInputFill),
            SkColorSetRGB(0x31, 0x30, 0x3A));
  EXPECT_EQ(GetCommandBarDarkColor(CommandBarColor::kText),
            SkColorSetRGB(0xF3, 0xF2, 0xF7));
  EXPECT_EQ(GetCommandBarDarkColor(CommandBarColor::kMutedText),
            SkColorSetRGB(0xAE, 0xAD, 0xB7));
  EXPECT_EQ(GetCommandBarDarkColor(CommandBarColor::kSectionText),
            SkColorSetRGB(0x93, 0x92, 0x9D));
  EXPECT_EQ(GetCommandBarDarkColor(CommandBarColor::kDivider),
            SkColorSetRGB(0x46, 0x45, 0x50));
  EXPECT_EQ(GetCommandBarDarkColor(CommandBarColor::kHover),
            SkColorSetRGB(0x3E, 0x3D, 0x47));
  EXPECT_EQ(GetCommandBarDarkColor(CommandBarColor::kSelectedFill),
            SkColorSetARGB(0x2E, 0xA5, 0x9A, 0xEA));
  EXPECT_EQ(GetCommandBarDarkColor(CommandBarColor::kSelectedBorder),
            SkColorSetARGB(0x75, 0xA5, 0x9A, 0xEA));
  EXPECT_EQ(GetCommandBarDarkColor(CommandBarColor::kAcceptText),
            SkColorSetRGB(0xDE, 0xD9, 0xFF));
  EXPECT_EQ(GetCommandBarDarkColor(CommandBarColor::kKeycapBorder),
            SkColorSetRGB(0x8F, 0x87, 0xC5));
  EXPECT_EQ(GetCommandBarDarkColor(CommandBarColor::kAddress),
            SkColorSetRGB(0xB4, 0xAF, 0xFF));
  // The active tab keeps the user's accent in both appearances.
  EXPECT_FALSE(GetCommandBarDarkColor(CommandBarColor::kActiveTabAccent));
}

TEST(CommandBarPaletteTest, LightAppearanceFollowsTheSemanticColors) {
  ui::ColorProvider dark;
  FillProvider(dark, /*dark=*/true);
  ASSERT_TRUE(IsCommandBarDarkAppearance(dark));
  EXPECT_EQ(ResolveCommandBarColor(dark, CommandBarColor::kPanel),
            SkColorSetRGB(0x27, 0x26, 0x31));
  EXPECT_EQ(ResolveCommandBarColor(dark, CommandBarColor::kActiveTabAccent),
            kSemanticAccent);

  ui::ColorProvider light;
  FillProvider(light, /*dark=*/false);
  ASSERT_FALSE(IsCommandBarDarkAppearance(light));
  EXPECT_EQ(ResolveCommandBarColor(light, CommandBarColor::kPanel),
            SkColorSetRGB(0xFA, 0xFB, 0xFA));
  EXPECT_EQ(ResolveCommandBarColor(light, CommandBarColor::kAddress),
            kSemanticAccent);
  EXPECT_EQ(ResolveCommandBarColor(light, CommandBarColor::kSelectedBorder),
            SkColorSetA(kSemanticAccent, 0x66));
}

TEST(CommandBarGeometryTest, PanelIsSixHundredWideWithTenPadding) {
  EXPECT_EQ(visual_style::kCommandBarWidth, 600);
  EXPECT_EQ(visual_style::kCommandBarPanelInset, 10);
  EXPECT_EQ(visual_style::kCommandBarContentWidth, 580);
  EXPECT_EQ(visual_style::kCommandBarVerticalSpacing, 6);
  EXPECT_EQ(visual_style::kCommandBarResultSpacing, 4);
  // Bubble elevation and radius are covered with a widget environment in
  // command_bar_view_pointer_unittest.cc and command_bar_preview_unittest.cc.
}

TEST_F(CommandBarStyleTest, RowHeightsFollowTheKind) {
  const struct {
    CommandBarSuggestionKind kind;
    int height;
  } kCases[] = {
      {CommandBarSuggestionKind::kWebGuessedSite, 48},
      {CommandBarSuggestionKind::kWebNavigation, 48},
      {CommandBarSuggestionKind::kInputFallback, 40},
      {CommandBarSuggestionKind::kWebQuery, 38},
      {CommandBarSuggestionKind::kLocalItem, 46},
  };
  for (const auto& test_case : kCases) {
    const CommandBarSuggestion suggestion = Row(test_case.kind);
    EXPECT_EQ(GetCommandBarRowHeight(suggestion), test_case.height);
    const std::unique_ptr<CommandBarResultRow> row = CreateRow(suggestion);
    EXPECT_EQ(row->GetPreferredSize().height(), test_case.height);
    EXPECT_EQ(row->GetPreferredSize().width(),
              visual_style::kCommandBarContentWidth);
  }
}

TEST_F(CommandBarStyleTest, SelectedRowIsTintedWithAnInsetOutline) {
  const std::unique_ptr<CommandBarResultRow> row =
      CreateRow(Row(CommandBarSuggestionKind::kWebQuery));
  EXPECT_FALSE(row->surface_fill_for_testing());
  EXPECT_EQ(row->title_color_for_testing(), CommandBarColor::kQueryText);
  // The keycap is the last child and takes no space while hidden.
  EXPECT_FALSE(row->children().back()->GetVisible());

  row->SetCommandBarSelected(true);
  EXPECT_EQ(row->surface_fill_for_testing(), CommandBarColor::kSelectedFill);
  EXPECT_EQ(row->surface_stroke_for_testing(),
            CommandBarColor::kSelectedBorder);
  EXPECT_EQ(row->title_color_for_testing(), CommandBarColor::kText);
  EXPECT_TRUE(row->children().back()->GetVisible());

  row->SetCommandBarSelected(false);
  EXPECT_FALSE(row->surface_fill_for_testing());
  EXPECT_EQ(row->title_color_for_testing(), CommandBarColor::kQueryText);
  EXPECT_FALSE(row->children().back()->GetVisible());
}

TEST_F(CommandBarStyleTest, OnlyTheActiveTabReservesItsMarker) {
  CommandBarSuggestion suggestion = Row(CommandBarSuggestionKind::kLocalItem);
  const size_t plain_children = CreateRow(suggestion)->children().size();
  EXPECT_EQ(CreateRow(suggestion)->title_color_for_testing(),
            CommandBarColor::kLocalTitle);
  // Only the live active tab adds its marker; other rows reserve no slot.
  suggestion.is_active_tab = true;
  const std::unique_ptr<CommandBarResultRow> active = CreateRow(suggestion);
  EXPECT_EQ(active->children().size(), plain_children + 1);
  EXPECT_EQ(active->surface_fill_for_testing(),
            CommandBarColor::kActiveTabSurface);
}

}  // namespace ahoi
