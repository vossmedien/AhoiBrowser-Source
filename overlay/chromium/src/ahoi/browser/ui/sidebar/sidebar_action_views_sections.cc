// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#include <memory>
#include <utility>

#include "ahoi/browser/ui/appearance/sidebar_density_views.h"
#include "ahoi/browser/ui/sidebar/sidebar_action_views.h"
#include "ahoi/browser/ui/visual_style.h"
#include "chrome/app/vector_icons/vector_icons.h"
#include "components/vector_icons/vector_icons.h"
#include "ui/base/metadata/metadata_header_macros.h"
#include "ui/base/metadata/metadata_impl_macros.h"
#include "ui/base/models/image_model.h"
#include "ui/gfx/font_list.h"
#include "ui/gfx/geometry/insets.h"
#include "ui/gfx/geometry/rounded_corners_f.h"
#include "ui/gfx/geometry/size.h"
#include "ui/views/background.h"
#include "ui/views/border.h"
#include "ui/views/controls/button/label_button.h"
#include "ui/views/controls/label.h"
#include "ui/views/controls/separator.h"
#include "ui/views/layout/box_layout.h"
#include "ui/views/style/typography.h"
#include "ui/views/view.h"

namespace ahoi::sidebar {
namespace {

class SidebarNewTabRow final : public views::LabelButton {
  METADATA_HEADER(SidebarNewTabRow, views::LabelButton)

 public:
  SidebarNewTabRow(PressedCallback callback, std::u16string name)
      : views::LabelButton(std::move(callback), name) {
    SetImageModel(views::Button::STATE_NORMAL,
                  ui::ImageModel::FromVectorIcon(
                      vector_icons::kAddWeight500CustomIcon,
                      visual_style::kMutedText, visual_style::kSidebarIconSize));
    SetImageLabelSpacing(visual_style::kSidebarNewTabRowIconGap);
    SetHorizontalAlignment(gfx::ALIGN_LEFT);
    SetTextColor(views::Button::STATE_NORMAL, visual_style::kMutedText);
    SetTextColor(views::Button::STATE_HOVERED, visual_style::kText);
    SetTextSubpixelRenderingEnabled(false);
    SetTooltipText(name);
    SetBorder(views::CreateEmptyBorder(
        gfx::Insets::VH(0, visual_style::kSidebarNewTabRowLeadingInset)));
    UpdateSurface();
  }

  gfx::Size CalculatePreferredSize(
      const views::SizeBounds& available_size) const override {
    return {0, appearance::GetSidebarDensityMetricsForView(this).row_height};
  }

  void StateChanged(ButtonState old_state) override {
    views::LabelButton::StateChanged(old_state);
    UpdateSurface();
  }

 private:
  void UpdateSurface() {
    const bool emphasized =
        GetState() == STATE_HOVERED || GetState() == STATE_PRESSED;
    if (!emphasized) {
      SetBackground(nullptr);
      return;
    }
    SetBackground(views::CreateRoundedRectBackground(
        visual_style::kHoverSurface,
        gfx::RoundedCornersF(visual_style::kRowCornerRadius),
        gfx::Insets::VH(
            appearance::GetSidebarDensityMetricsForView(this)
                .row_vertical_inset,
            visual_style::kSidebarTabRowHorizontalInset)));
  }
};

BEGIN_METADATA(SidebarNewTabRow)
END_METADATA

}  // namespace

std::unique_ptr<views::View> CreateSidebarNewTabRow(
    views::Button::PressedCallback callback,
    std::u16string name) {
  return std::make_unique<SidebarNewTabRow>(std::move(callback),
                                            std::move(name));
}

std::unique_ptr<views::View> CreateSidebarSectionDivider(
    views::Button::PressedCallback callback,
    std::u16string action_name,
    std::u16string section_name,
    std::u16string action_tooltip) {
  auto divider = std::make_unique<views::View>();
  divider->SetPreferredSize(gfx::Size(
      0, section_name.empty() ? visual_style::kSidebarSectionDividerHeight
                              : visual_style::kSidebarSectionDividerHeight -
                                    visual_style::kSidebarSectionSpacing));
  auto* layout = divider->SetLayoutManager(std::make_unique<views::BoxLayout>(
      views::BoxLayout::Orientation::kHorizontal, gfx::Insets(),
      visual_style::kSidebarSectionDividerSpacing));
  layout->set_cross_axis_alignment(
      views::BoxLayout::CrossAxisAlignment::kCenter);

  if (section_name.empty()) {
    auto* separator =
        divider->AddChildView(std::make_unique<views::Separator>());
    separator->SetOrientation(views::Separator::Orientation::kHorizontal);
    // The same colour as the "Close all" text beside it (#114).
    separator->SetColorId(visual_style::kMutedText);
    layout->SetFlexForView(separator, 1);
  } else {
    auto* label = divider->AddChildView(
        CreateSidebarSectionLabel(std::move(section_name)));
    layout->SetFlexForView(label, 1);
  }

  if (action_tooltip.empty()) {
    action_tooltip = action_name;
  }
  auto* action = divider->AddChildView(std::make_unique<views::LabelButton>(
      std::move(callback), std::move(action_name)));
  action->SetTextColor(views::Button::STATE_NORMAL, visual_style::kMutedText);
  action->SetTextColor(views::Button::STATE_HOVERED, visual_style::kText);
  // An arrow down, as tabs are cleared away (#114), from the Material icon set
  // the menus use (#110), in the text's colours.
  action->SetImageModel(views::Button::STATE_NORMAL,
                        ui::ImageModel::FromVectorIcon(
                            kArrowDownwardIcon, visual_style::kMutedText,
                            visual_style::kSidebarSectionActionIconSize));
  action->SetImageModel(views::Button::STATE_HOVERED,
                        ui::ImageModel::FromVectorIcon(
                            kArrowDownwardIcon, visual_style::kText,
                            visual_style::kSidebarSectionActionIconSize));
  action->SetImageLabelSpacing(visual_style::kSidebarSectionActionIconSpacing);
  action->SetTextSubpixelRenderingEnabled(false);
  action->SetLabelStyle(views::style::STYLE_CAPTION);
  action->SetTooltipText(action_tooltip);
  action->SetBorder(views::CreateEmptyBorder(gfx::Insets::VH(
      0, visual_style::kSidebarSectionDividerActionHorizontalInset)));
  action->SetBackground(nullptr);
  return divider;
}

std::unique_ptr<views::View> CreateSidebarSectionLabel(std::u16string name) {
  auto label = std::make_unique<views::Label>(std::move(name));
  label->SetHorizontalAlignment(gfx::ALIGN_LEFT);
  label->SetEnabledColor(visual_style::kMutedText);
  label->SetFontList(label->font_list().DeriveWithSizeDelta(-1));
  label->SetSubpixelRenderingEnabled(false);
  label->SetBorder(views::CreateEmptyBorder(
      gfx::Insets::VH(0, visual_style::kSidebarSectionSpacing)));
  label->SetPreferredSize(
      gfx::Size(0, visual_style::kSidebarSectionDividerHeight -
                       visual_style::kSidebarSectionSpacing));
  return label;
}

}  // namespace ahoi::sidebar
