// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#include "ahoi/browser/command_bar/command_bar_preview.h"

#include <algorithm>
#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "ahoi/browser/navigation/command_service.h"
#include "ahoi/browser/ui/visual_style.h"
#include "base/functional/bind.h"
#include "base/memory/raw_ptr.h"
#include "base/test/task_environment.h"
#include "chrome/grit/generated_resources.h"
#include "testing/gtest/include/gtest/gtest.h"
#include "ui/accessibility/ax_enums.mojom.h"
#include "ui/base/resource/resource_bundle.h"
#include "ui/views/accessibility/view_accessibility.h"
#include "ui/views/test/views_test_base.h"
#include "third_party/skia/include/core/SkBitmap.h"
#include "ui/gfx/image/image_skia.h"
#include "ui/gfx/image/image_unittest_util.h"
#include "ui/views/controls/image_view.h"
#include "ui/views/controls/label.h"
#include "ui/views/view.h"
#include "ui/views/view_utils.h"
#include "ui/views/widget/widget.h"
#include "url/gurl.h"

namespace ahoi {

namespace {

// All label texts in `view`'s subtree, depth first.
void CollectLabels(const views::View* view, std::vector<std::u16string>& out) {
  if (const auto* label = views::AsViewClass<views::Label>(view)) {
    out.emplace_back(label->GetText());
  }
  for (const views::View* child : view->children()) {
    CollectLabels(child, out);
  }
}

bool HasImageOfSize(const views::View* view, const gfx::Size& size) {
  if (const auto* image = views::AsViewClass<views::ImageView>(view);
      image && image->GetImageModel().IsImage() &&
      image->GetImageBounds().size() == size) {
    return true;
  }
  return std::ranges::any_of(view->children(), [&size](const views::View* c) {
    return HasImageOfSize(c, size);
  });
}

CommandBarSuggestion PageRow(CommandItemType type, std::string id) {
  const GURL url("https://fuchs.example/");
  return {.kind = CommandBarSuggestionKind::kLocalItem,
          .title = u"Fuchs",
          .item = CommandItem{.type = type, .stable_id = std::move(id),
                              .title = u"Fuchs", .url = url},
          .destination_url = url};
}

CommandBarSuggestion GuessRow() {
  return {.kind = CommandBarSuggestionKind::kWebGuessedSite,
          .title = u"schnaeppchenfuchs.de",
          .destination_url = GURL("https://schnaeppchenfuchs.de/")};
}

CommandBarSuggestion QueryRow() {
  return {.kind = CommandBarSuggestionKind::kWebQuery,
          .title = u"schnäppchenfuchs leasing"};
}

CommandBarSuggestion SearchRow() {
  return {.kind = CommandBarSuggestionKind::kInputFallback,
          .title = u"schnäppchenfuchs"};
}

class CommandBarPreviewTest : public views::ViewsTestBase {
 public:
  CommandBarPreviewTest()
      : views::ViewsTestBase(
            base::test::TaskEnvironment::TimeSource::MOCK_TIME) {}

  void SetUp() override {
    views::ViewsTestBase::SetUp();
    ui::ResourceBundle::GetSharedInstance().OverrideLocaleStringResource(
        IDS_AHOI_COMMAND_BAR_PREVIEW_NO_THUMBNAIL,
        u"Noch nicht geöffnet – kein Vorschaubild");
    widget_ = CreateTestWidget(views::Widget::InitParams::CLIENT_OWNS_WIDGET);
    widget_->SetContentsView(std::make_unique<views::View>());
    widget_->SetBounds(gfx::Rect(100, 100, 640, 400));
    row_a_ = widget_->GetContentsView()->AddChildView(
        std::make_unique<views::View>());
    row_a_->SetBounds(0, 60, 600, 46);
    row_b_ = widget_->GetContentsView()->AddChildView(
        std::make_unique<views::View>());
    row_b_->SetBounds(0, 110, 600, 46);
    widget_->Show();
    preview_ = std::make_unique<CommandBarPreview>(base::BindRepeating(
        &CommandBarPreviewTest::Resolve, base::Unretained(this)));
  }

  void TearDown() override {
    preview_.reset();
    widget_.reset();
    views::ViewsTestBase::TearDown();
  }

 protected:
  std::optional<CommandBarPreviewData> Resolve(
      const CommandBarSuggestion& suggestion) {
    ++resolve_count_;
    if (!resolvable_) {
      return std::nullopt;
    }
    CommandBarPreviewData data{.title = suggestion.title,
                               .address = u"fuchs.example",
                               .detail = u"Nie besucht"};
    data.thumbnail = thumbnail_;
    data.awaiting_thumbnail = awaiting_thumbnail_;
    return data;
  }

  void WaitForDelay() {
    task_environment()->FastForwardBy(CommandBarPreview::kOpenDelay);
  }

  std::unique_ptr<views::Widget> widget_;
  raw_ptr<views::View> row_a_ = nullptr;
  raw_ptr<views::View> row_b_ = nullptr;
  std::unique_ptr<CommandBarPreview> preview_;
  bool resolvable_ = true;
  int resolve_count_ = 0;
  gfx::ImageSkia thumbnail_;
  bool awaiting_thumbnail_ = false;
};

}  // namespace

TEST(CommandBarPreviewKindTest, RowTypesDecideTheCard) {
  EXPECT_EQ(GetCommandBarPreviewKind(PageRow(CommandItemType::kOpenTab, "t"),
                                     /*has_live_tab=*/true),
            CommandBarPreviewKind::kThumbnail);
  EXPECT_EQ(GetCommandBarPreviewKind(PageRow(CommandItemType::kSavedPage, "s"),
                                     true),
            CommandBarPreviewKind::kThumbnail);
  EXPECT_EQ(GetCommandBarPreviewKind(PageRow(CommandItemType::kSavedPage, "s"),
                                     false),
            CommandBarPreviewKind::kInfoCard);
  EXPECT_EQ(GetCommandBarPreviewKind(PageRow(CommandItemType::kHistory, "h"),
                                     false),
            CommandBarPreviewKind::kInfoCard);
  EXPECT_EQ(GetCommandBarPreviewKind(GuessRow(), false),
            CommandBarPreviewKind::kInfoCard);
  CommandBarSuggestion navigation = GuessRow();
  navigation.kind = CommandBarSuggestionKind::kWebNavigation;
  EXPECT_EQ(GetCommandBarPreviewKind(navigation, false),
            CommandBarPreviewKind::kInfoCard);
  // Query and search rows never preview.
  EXPECT_EQ(GetCommandBarPreviewKind(QueryRow(), true),
            CommandBarPreviewKind::kNone);
  EXPECT_EQ(GetCommandBarPreviewKind(SearchRow(), true),
            CommandBarPreviewKind::kNone);
  EXPECT_EQ(GetCommandBarPreviewKind(
                PageRow(CommandItemType::kBrowserCommand, "c"), true),
            CommandBarPreviewKind::kNone);
  EXPECT_EQ(GetCommandBarPreviewKind(PageRow(CommandItemType::kFolder, "f"),
                                     true),
            CommandBarPreviewKind::kNone);
}

TEST(CommandBarPreviewBoundsTest, RightOfTheBarElseAboveNeverOverTheList) {
  const gfx::Size card(visual_style::kCommandBarPreviewWidth, 260);
  const gfx::Rect bar(400, 200, 600, 500);
  const gfx::Rect row(410, 300, 580, 40);
  // Room on the right: next to the bar, top-aligned with the row.
  auto bounds =
      ComputeCommandBarPreviewBounds(bar, row, gfx::Rect(0, 0, 1600, 1000),
                                     card);
  ASSERT_TRUE(bounds);
  EXPECT_EQ(bounds->x(), bar.right() + visual_style::kCommandBarPreviewGap);
  EXPECT_EQ(bounds->y(), row.y() - visual_style::kCommandBarPreviewRowOffset);
  EXPECT_FALSE(bounds->Intersects(bar));
  // Clamped into the work area at the bottom.
  bounds = ComputeCommandBarPreviewBounds(
      bar, gfx::Rect(410, 900, 580, 40), gfx::Rect(0, 0, 1600, 1000), card);
  ASSERT_TRUE(bounds);
  EXPECT_EQ(bounds->bottom(), 1000);
  // No room on the right: above the bar.
  bounds = ComputeCommandBarPreviewBounds(bar, row,
                                          gfx::Rect(0, -400, 1200, 1400), card);
  ASSERT_TRUE(bounds);
  EXPECT_EQ(bounds->bottom(), bar.y() - visual_style::kCommandBarPreviewGap);
  EXPECT_FALSE(bounds->Intersects(bar));
  // Neither fits: no card rather than one over the list.
  EXPECT_FALSE(ComputeCommandBarPreviewBounds(bar, row,
                                              gfx::Rect(0, 0, 1200, 1000),
                                              card));
}

TEST_F(CommandBarPreviewTest, ShowsAfterTheDelayAndHidesWhenLeft) {
  const CommandBarSuggestion guess = GuessRow();
  preview_->OnSelectionChanged(&guess, row_a_);
  EXPECT_TRUE(preview_->is_pending_for_testing());
  EXPECT_FALSE(preview_->is_showing_for_testing());
  task_environment()->FastForwardBy(CommandBarPreview::kOpenDelay / 2);
  EXPECT_FALSE(preview_->is_showing_for_testing());
  task_environment()->FastForwardBy(CommandBarPreview::kOpenDelay / 2);
  ASSERT_TRUE(preview_->is_showing_for_testing());
  // A tooltip-like description, not a focus stop.
  views::View* const card = preview_->card_for_testing();
  ASSERT_TRUE(card);
  EXPECT_EQ(card->GetViewAccessibility().GetCachedRole(),
            ax::mojom::Role::kTooltip);
  EXPECT_FALSE(card->GetWidget()->CanActivate());
  EXPECT_FALSE(card->IsFocusable());

  // Leaving every previewable row hides it.
  preview_->OnSelectionChanged(nullptr, nullptr);
  EXPECT_FALSE(preview_->is_showing_for_testing());
  EXPECT_FALSE(preview_->target_for_testing());
}

TEST_F(CommandBarPreviewTest, QueryAndSearchRowsNeverPreview) {
  const CommandBarSuggestion query = QueryRow();
  const CommandBarSuggestion search = SearchRow();
  preview_->OnSelectionChanged(&query, row_a_);
  WaitForDelay();
  preview_->OnSelectionChanged(&search, row_b_);
  WaitForDelay();
  EXPECT_FALSE(preview_->is_showing_for_testing());
  EXPECT_EQ(resolve_count_, 0);

  // Moving from a previewable row onto a query row hides the card.
  const CommandBarSuggestion history = PageRow(CommandItemType::kHistory, "h");
  preview_->OnSelectionChanged(&history, row_a_);
  WaitForDelay();
  ASSERT_TRUE(preview_->is_showing_for_testing());
  preview_->OnSelectionChanged(&query, row_b_);
  EXPECT_FALSE(preview_->is_showing_for_testing());
}

TEST_F(CommandBarPreviewTest, MovingBetweenRowsUpdatesTheOpenCard) {
  const CommandBarSuggestion guess = GuessRow();
  const CommandBarSuggestion history = PageRow(CommandItemType::kHistory, "h");
  preview_->OnSelectionChanged(&guess, row_a_);
  WaitForDelay();
  ASSERT_TRUE(preview_->is_showing_for_testing());
  preview_->OnSelectionChanged(&history, row_b_);
  // No second delay once the card is open.
  EXPECT_FALSE(preview_->is_pending_for_testing());
  EXPECT_TRUE(preview_->is_showing_for_testing());
  EXPECT_EQ(preview_->target_for_testing()->kind,
            CommandBarSuggestionKind::kLocalItem);
}

TEST_F(CommandBarPreviewTest, NothingToShowOrRowGoneHides) {
  const CommandBarSuggestion guess = GuessRow();
  resolvable_ = false;
  preview_->OnSelectionChanged(&guess, row_a_);
  WaitForDelay();
  EXPECT_FALSE(preview_->is_showing_for_testing());

  resolvable_ = true;
  preview_->OnSelectionChanged(&guess, row_a_);
  WaitForDelay();
  ASSERT_TRUE(preview_->is_showing_for_testing());
  // The row is rebuilt away (typing): the next refresh hides the card.
  widget_->GetContentsView()->RemoveChildViewT(row_a_.ExtractAsDangling());
  preview_->Refresh();
  EXPECT_FALSE(preview_->is_showing_for_testing());
  preview_->Hide();
  EXPECT_FALSE(preview_->is_pending_for_testing());
}

TEST_F(CommandBarPreviewTest, CardShowsThumbnailOrIconWithCaption) {
  const CommandBarSuggestion tab = PageRow(CommandItemType::kOpenTab, "t");
  // A live tab's thumbnail fills the area (aspect-fit 1600x900 -> 296x166).
  thumbnail_ = gfx::ImageSkia::CreateFrom1xBitmap(
      gfx::test::CreateBitmap(1600, 900, SK_ColorBLUE));
  preview_->OnSelectionChanged(&tab, row_a_);
  WaitForDelay();
  ASSERT_TRUE(preview_->card_for_testing());
  views::View* card = preview_->card_for_testing();
  card->GetWidget()->LayoutRootViewIfNecessary();
  EXPECT_TRUE(HasImageOfSize(card, gfx::Size(296, 166)));
  std::vector<std::u16string> labels;
  CollectLabels(card, labels);
  EXPECT_EQ(std::ranges::count(labels,
                               u"Noch nicht geöffnet – kein Vorschaubild"),
            0);
  EXPECT_EQ(std::ranges::count(labels, u"Fuchs"), 1);
  EXPECT_EQ(std::ranges::count(labels, u"fuchs.example"), 1);

  // No thumbnail: the large icon and the caption, never an empty card.
  thumbnail_ = gfx::ImageSkia();
  const CommandBarSuggestion history = PageRow(CommandItemType::kHistory, "h");
  preview_->OnSelectionChanged(&history, row_b_);
  labels.clear();
  CollectLabels(preview_->card_for_testing(), labels);
  EXPECT_EQ(std::ranges::count(labels,
                               u"Noch nicht geöffnet – kein Vorschaubild"),
            1);
  EXPECT_EQ(std::ranges::count(labels, u"Nie besucht"), 1);

  // A thumbnail still being copied: the icon without the caption.
  awaiting_thumbnail_ = true;
  preview_->Refresh();
  labels.clear();
  CollectLabels(preview_->card_for_testing(), labels);
  EXPECT_EQ(std::ranges::count(labels,
                               u"Noch nicht geöffnet – kein Vorschaubild"),
            0);
}

}  // namespace ahoi
