// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#include "ahoi/browser/ui/sidebar/sidebar_recent_links_view.h"

#include <algorithm>
#include <memory>
#include <optional>
#include <string>
#include <utility>

#include "ahoi/browser/ui/sidebar/sidebar_action_views.h"
#include "ahoi/browser/ui/visual_style.h"
#include "base/check.h"
#include "base/functional/bind.h"
#include "base/i18n/case_conversion.h"
#include "base/i18n/icubridge/default_icu_locale.h"
#include "base/memory/raw_ptr.h"
#include "base/strings/utf_string_conversions.h"
#include "chrome/grit/generated_resources.h"
#include "components/vector_icons/vector_icons.h"
#include "ui/accessibility/ax_enums.mojom.h"
#include "ui/base/l10n/l10n_util.h"
#include "ui/base/l10n/time_format.h"
#include "ui/base/metadata/metadata_impl_macros.h"
#include "ui/color/color_id.h"
#include "ui/gfx/geometry/insets.h"
#include "ui/gfx/geometry/rect.h"
#include "ui/gfx/geometry/size.h"
#include "ui/views/accessibility/view_accessibility.h"
#include "ui/views/background.h"
#include "ui/views/border.h"
#include "ui/views/bubble/bubble_border.h"
#include "ui/views/bubble/bubble_dialog_delegate_view.h"
#include "ui/views/controls/button/button.h"
#include "ui/views/controls/button/md_text_button.h"
#include "ui/views/controls/focus_ring.h"
#include "ui/views/controls/image_view.h"
#include "ui/views/controls/label.h"
#include "ui/views/controls/textfield/textfield.h"
#include "ui/views/controls/textfield/textfield_controller.h"
#include "ui/views/layout/box_layout.h"
#include "ui/views/view.h"
#include "ui/views/view_utils.h"

namespace ahoi::sidebar {

namespace {

constexpr int kRecentLinkRowHeight = 44;
constexpr int kSectionSpacing = 6;

std::u16string Text(const char16_t* de, const char16_t* en) {
  return base::i18n::GetDefaultIcuLocale().language_subtag() == "de" ? de : en;
}

class RecentGroupLinkRowView final : public views::Button {
  METADATA_HEADER(RecentGroupLinkRowView, views::Button)

 public:
  RecentGroupLinkRowView(PressedCallback callback,
                         const RecentGroupLink& link,
                         std::u16string relative_time)
      : views::Button(std::move(callback)), url_(link.url) {
    SetFocusBehavior(FocusBehavior::ALWAYS);
    SetHasInkDropActionOnClick(false);
    SetShowInkDropWhenHotTracked(false);
    SetPreferredSize(gfx::Size(244, kRecentLinkRowHeight));
    SetAccessibleName(link.title + u", " + relative_time);

    auto* layout = SetLayoutManager(std::make_unique<views::BoxLayout>(
        views::BoxLayout::Orientation::kHorizontal, gfx::Insets::VH(4, 8), 9));
    layout->set_cross_axis_alignment(
        views::BoxLayout::CrossAxisAlignment::kCenter);

    UpdateFavicon(link.favicon);

    auto text_stack = std::make_unique<views::View>();
    auto* text_layout =
        text_stack->SetLayoutManager(std::make_unique<views::BoxLayout>(
            views::BoxLayout::Orientation::kVertical));
    text_layout->set_cross_axis_alignment(
        views::BoxLayout::CrossAxisAlignment::kStretch);
    auto* title = text_stack->AddChildView(std::make_unique<views::Label>(
        link.title.empty() ? base::UTF8ToUTF16(link.url.host()) : link.title));
    title->SetSubpixelRenderingEnabled(false);
    title->SetHorizontalAlignment(gfx::ALIGN_LEFT);
    title->SetElideBehavior(gfx::ELIDE_TAIL);
    title->SetEnabledColor(visual_style::kText);
    title->GetViewAccessibility().SetIsIgnored(true);
    auto* time = text_stack->AddChildView(
        std::make_unique<views::Label>(std::move(relative_time)));
    time->SetSubpixelRenderingEnabled(false);
    time->SetHorizontalAlignment(gfx::ALIGN_LEFT);
    time->SetElideBehavior(gfx::ELIDE_TAIL);
    time->SetEnabledColor(visual_style::kMutedText);
    time->GetViewAccessibility().SetIsIgnored(true);
    auto* raw_text_stack = AddChildView(std::move(text_stack));
    raw_text_stack->SetCanProcessEventsWithinSubtree(false);
    layout->SetFlexForView(raw_text_stack, 1);
    UpdateBackground();
  }

  const GURL& url() const { return url_; }

  void UpdateFavicon(ui::ImageModel image) {
    if (icon_) {
      views::View* old_icon = icon_.get();
      icon_ = nullptr;
      RemoveChildViewT(old_icon);
    }
    if (image.IsEmpty()) {
      icon_ = AddChildViewAt(CreatePageFallbackIconView(false, false), 0);
      icon_->SetPreferredSize(gfx::Size(18, 18));
    } else {
      auto* favicon = AddChildViewAt(std::make_unique<views::ImageView>(), 0);
      favicon->SetImage(image);
      favicon->SetImageSize(gfx::Size(18, 18));
      icon_ = favicon;
    }
    icon_->SetCanProcessEventsWithinSubtree(false);
    icon_->GetViewAccessibility().SetIsIgnored(true);
  }

  void StateChanged(ButtonState old_state) override {
    views::Button::StateChanged(old_state);
    UpdateBackground();
  }

 private:
  void UpdateBackground() {
    const bool highlighted = GetState() == ButtonState::STATE_HOVERED ||
                             GetState() == ButtonState::STATE_PRESSED;
    SetBackground(highlighted ? views::CreateRoundedRectBackground(
                                    visual_style::kHoverSurface,
                                    visual_style::kControlCornerRadius)
                              : nullptr);
  }

  const GURL url_;
  raw_ptr<views::View> icon_ = nullptr;
};

BEGIN_METADATA(RecentGroupLinkRowView)
END_METADATA

class GroupRecentLinksView final : public views::View,
                                   public views::TextfieldController {
  METADATA_HEADER(GroupRecentLinksView, views::View)

 public:
  using ActivateCallback = base::RepeatingCallback<void(const base::Uuid&)>;
  using HoverCallback = base::RepeatingCallback<void(bool)>;

  GroupRecentLinksView(std::vector<RecentGroupLink> links,
                       ActivateCallback activate_callback,
                       HoverCallback hover_callback,
                       RecentGroupLinkIconCallback icon_callback,
                       gfx::Size maximum_size)
      : links_(std::move(links)),
        maximum_size_(maximum_size),
        activate_callback_(std::move(activate_callback)),
        hover_callback_(std::move(hover_callback)),
        icon_callback_(std::move(icon_callback)) {
    SetNotifyEnterExitOnChild(true);
    auto* layout = SetLayoutManager(std::make_unique<views::BoxLayout>(
        views::BoxLayout::Orientation::kVertical, gfx::Insets(),
        kSectionSpacing));
    layout->set_cross_axis_alignment(
        views::BoxLayout::CrossAxisAlignment::kStretch);

    auto search_surface = std::make_unique<views::View>();
    search_surface->SetBackground(views::CreateRoundedRectBackground(
        visual_style::kRaisedSurface, visual_style::kControlCornerRadius));
    search_surface->SetBorder(views::CreateRoundedRectBorder(
        1, visual_style::kControlCornerRadius, visual_style::kDivider));
    auto* search_layout =
        search_surface->SetLayoutManager(std::make_unique<views::BoxLayout>(
            views::BoxLayout::Orientation::kHorizontal, gfx::Insets::VH(5, 9),
            7));
    search_layout->set_cross_axis_alignment(
        views::BoxLayout::CrossAxisAlignment::kCenter);
    auto* search_icon = search_surface->AddChildView(
        std::make_unique<views::ImageView>(ui::ImageModel::FromVectorIcon(
            vector_icons::kSearchIcon, visual_style::kMutedText, 17)));
    search_icon->SetCanProcessEventsWithinSubtree(false);
    search_icon->GetViewAccessibility().SetIsIgnored(true);
    search_field_ =
        search_surface->AddChildView(std::make_unique<views::Textfield>());
    const std::u16string placeholder =
        l10n_util::GetStringUTF16(IDS_AHOI_GROUP_RECENT_SEARCH);
    search_field_->SetPlaceholderText(placeholder);
    search_field_->SetAccessibleName(placeholder);
    search_field_->SetController(this);
    search_field_->SetFocusBehavior(views::View::FocusBehavior::ALWAYS);
    search_field_->SetBorder(views::CreateEmptyBorder(
        gfx::Insets::VH(0, visual_style::kSidebarSearchTextHorizontalInset)));
    search_field_->SetBackgroundColor(visual_style::kRaisedSurface);
    search_field_->RemoveHoverEffect();
    views::FocusRing::Install(search_field_);
    views::FocusRing::Get(search_field_)->SetOutsetFocusRingDisabled(true);
    search_layout->SetFlexForView(search_field_, 1);
    AddChildView(std::move(search_surface));

    results_container_ = AddChildView(std::make_unique<views::View>());
    auto* results_layout =
        results_container_->SetLayoutManager(std::make_unique<views::BoxLayout>(
            views::BoxLayout::Orientation::kVertical));
    results_layout->set_cross_axis_alignment(
        views::BoxLayout::CrossAxisAlignment::kStretch);

    auto* pager = AddChildView(std::make_unique<views::View>());
    auto* pager_layout = pager->SetLayoutManager(
        std::make_unique<views::BoxLayout>(
            views::BoxLayout::Orientation::kHorizontal, gfx::Insets(), 6));
    previous_ = pager->AddChildView(std::make_unique<views::MdTextButton>(
        base::BindRepeating(&GroupRecentLinksView::ChangePage,
                            base::Unretained(this), -1),
        Text(u"Zurück", u"Previous")));
    page_status_ = pager->AddChildView(std::make_unique<views::Label>());
    page_status_->GetViewAccessibility().SetRole(ax::mojom::Role::kStatus);
    pager_layout->SetFlexForView(page_status_, 1);
    next_ = pager->AddChildView(std::make_unique<views::MdTextButton>(
        base::BindRepeating(&GroupRecentLinksView::ChangePage,
                            base::Unretained(this), 1),
        Text(u"Weiter", u"Next")));
    const int controls_height =
        search_field_->parent()->GetPreferredSize({}).height() +
        pager->GetPreferredSize({}).height() + 2 * kSectionSpacing;
    page_size_ = static_cast<size_t>(std::clamp(
        (maximum_size_.height() - controls_height) / kRecentLinkRowHeight, 1, 4));
    RebuildResults();
  }

  GroupRecentLinksView(const GroupRecentLinksView&) = delete;
  GroupRecentLinksView& operator=(const GroupRecentLinksView&) = delete;
  ~GroupRecentLinksView() override = default;

  gfx::Size CalculatePreferredSize(
      const views::SizeBounds& available_size) const override {
    gfx::Size preferred = views::View::CalculatePreferredSize(available_size);
    preferred.set_width(maximum_size_.width());
    preferred.set_height(std::max(preferred.height(), 100));
    return preferred;
  }

  void UpdateFavicon(const GURL& url, ui::ImageModel favicon) {
    for (RecentGroupLink& link : links_) {
      if (link.url == url) {
        link.favicon = favicon;
      }
    }
    // Preserve keyboard focus while an asynchronous favicon arrives.
    for (views::View* child : results_container_->children()) {
      auto* row = views::AsViewClass<RecentGroupLinkRowView>(child);
      if (row && row->url() == url) {
        row->UpdateFavicon(favicon);
      }
    }
  }

  void OnMouseEntered(const ui::MouseEvent& event) override {
    views::View::OnMouseEntered(event);
    hover_callback_.Run(true);
  }

  void OnMouseExited(const ui::MouseEvent& event) override {
    views::View::OnMouseExited(event);
    hover_callback_.Run(false);
  }

  // views::TextfieldController:
  void ContentsChanged(views::Textfield* sender,
                       const std::u16string&) override {
    if (sender == search_field_) {
      page_ = 0;
      RebuildResults();
    }
  }

 private:
  void ChangePage(int direction, const ui::Event&) {
    page_ = direction < 0 ? (page_ == 0 ? 0 : page_ - 1) : page_ + 1;
    RebuildResults();
  }

  void RebuildResults() {
    results_container_->RemoveAllChildViews();
    const std::u16string filter =
        base::i18n::FoldCase(search_field_->GetText());
    // All nodes remain searchable, but at most four native rows and favicon
    // requests are materialized. Paging keeps a 10,000-page folder bounded.
    std::vector<const RecentGroupLink*> matches;
    for (const RecentGroupLink& link : links_) {
      const std::u16string searchable = base::i18n::FoldCase(
          link.title + u" " + base::UTF8ToUTF16(link.url.spec()));
      if (!filter.empty() && searchable.find(filter) == std::u16string::npos) {
        continue;
      }
      matches.push_back(&link);
    }
    const size_t page_count = std::max(size_t{1},
                                      (matches.size() + page_size_ - 1) /
                                          page_size_);
    page_ = std::min(page_, page_count - 1);
    previous_->SetEnabled(page_ > 0);
    next_->SetEnabled(page_ + 1 < page_count);
    page_status_->SetText(base::UTF8ToUTF16(
        std::to_string(page_ + 1) + " / " + std::to_string(page_count)));
    previous_->parent()->SetVisible(page_count > 1);
    // Reserve the same result slots on every page. Otherwise the centered,
    // autosized bubble moves its pager when the last page has fewer rows.
    results_container_->SetPreferredSize(
        page_count > 1
            ? std::make_optional(gfx::Size(
                  0, static_cast<int>(page_size_) * kRecentLinkRowHeight))
            : std::nullopt);
    const size_t end = std::min(matches.size(), (page_ + 1) * page_size_);
    for (size_t index = page_ * page_size_; index < end; ++index) {
      RecentGroupLink link = *matches[index];
      if (icon_callback_) {
        link.favicon = icon_callback_.Run(link);
      }
      const base::TimeDelta elapsed =
          std::max(base::TimeDelta(), base::Time::Now() - link.last_visit);
      const std::u16string relative_time = link.last_visit.is_null()
          ? base::UTF8ToUTF16(link.url.host().empty() ? link.url.scheme()
                                                     : link.url.host())
          : ui::TimeFormat::SimpleWithMonthAndYear(
                ui::TimeFormat::FORMAT_ELAPSED, ui::TimeFormat::LENGTH_LONG,
                elapsed, true);
      results_container_->AddChildView(std::make_unique<RecentGroupLinkRowView>(
          base::BindRepeating([](ActivateCallback callback, base::Uuid node_id,
                                 const ui::Event&) { callback.Run(node_id); },
                              activate_callback_, link.node_id),
          link, relative_time));
    }
    if (matches.empty()) {
      auto* empty =
          results_container_->AddChildView(std::make_unique<views::Label>(
              Text(u"Keine passenden Seiten", u"No matching pages")));
      empty->SetSubpixelRenderingEnabled(false);
      empty->SetHorizontalAlignment(gfx::ALIGN_LEFT);
      empty->SetEnabledColor(visual_style::kMutedText);
      empty->SetBorder(views::CreateEmptyBorder(gfx::Insets::VH(14, 9)));
    }
    results_container_->InvalidateLayout();
    InvalidateLayout();
    PreferredSizeChanged();
  }

  std::vector<RecentGroupLink> links_;
  const gfx::Size maximum_size_;
  const ActivateCallback activate_callback_;
  const HoverCallback hover_callback_;
  const RecentGroupLinkIconCallback icon_callback_;
  size_t page_ = 0;
  size_t page_size_ = 4;
  raw_ptr<views::MdTextButton> previous_ = nullptr;
  raw_ptr<views::MdTextButton> next_ = nullptr;
  raw_ptr<views::Label> page_status_ = nullptr;
  raw_ptr<views::Textfield> search_field_ = nullptr;
  raw_ptr<views::View> results_container_ = nullptr;
};

BEGIN_METADATA(GroupRecentLinksView)
END_METADATA

// The row stays the anchor View, so the browser keeps painting as active and
// focus can still traverse from the row into the bubble. Only the placement
// is frozen: Views re-asks GetAnchorRect() on every anchor bounds change, and
// a folding folder re-synchronizes its row (viewport width, scrollbar) during
// the motion. Answering with the rect from opening keeps the bubble still.
class PinnedAnchorBubbleDelegate final : public views::BubbleDialogDelegate {
 public:
  PinnedAnchorBubbleDelegate(views::View& anchor,
                             views::BubbleBorder::Arrow arrow)
      : views::BubbleDialogDelegate(&anchor,
                                    arrow,
                                    views::BubbleBorder::DIALOG_SHADOW,
                                    /*autosize=*/true),
        pinned_anchor_rect_(anchor.GetAnchorBoundsInScreen()) {}

  gfx::Rect GetAnchorRect() const override { return pinned_anchor_rect_; }

 private:
  const gfx::Rect pinned_anchor_rect_;
};

}  // namespace

std::unique_ptr<views::View> CreateGroupRecentLinksView(
    std::vector<RecentGroupLink> links,
    ActivateRecentGroupLinkCallback activate_callback,
    RecentGroupLinksHoverCallback hover_callback,
    RecentGroupLinkIconCallback icon_callback,
    gfx::Size maximum_size) {
  return std::make_unique<GroupRecentLinksView>(
      std::move(links), std::move(activate_callback), std::move(hover_callback),
      std::move(icon_callback), maximum_size);
}

std::unique_ptr<views::BubbleDialogDelegate> CreateGroupRecentBubbleDelegate(
    views::View& anchor,
    bool sidebar_on_trailing_edge) {
  CHECK(anchor.GetWidget());
  // #59 K2: the history opens beside the row, towards the page.
  return std::make_unique<PinnedAnchorBubbleDelegate>(
      anchor, sidebar_on_trailing_edge ? views::BubbleBorder::RIGHT_CENTER
                                       : views::BubbleBorder::LEFT_CENTER);
}

void UpdateGroupRecentLinkFavicon(views::View* view,
                                  const GURL& url,
                                  ui::ImageModel favicon) {
  if (auto* recent_links = views::AsViewClass<GroupRecentLinksView>(view)) {
    recent_links->UpdateFavicon(url, std::move(favicon));
  }
}

}  // namespace ahoi::sidebar
