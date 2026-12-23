// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#include "ahoi/browser/ui/sync_status/sync_status_panel.h"

#include <memory>
#include <string>
#include <utility>

#include "ahoi/browser/ui/visual_style.h"
#include "base/functional/bind.h"
#include "base/functional/callback.h"
#include "base/i18n/icubridge/default_icu_locale.h"
#include "chrome/app/vector_icons/vector_icons.h"
#include "components/vector_icons/vector_icons.h"
#include "ui/accessibility/ax_enums.mojom.h"
#include "ui/base/l10n/time_format.h"
#include "ui/base/metadata/metadata_impl_macros.h"
#include "ui/base/models/image_model.h"
#include "ui/base/mojom/dialog_button.mojom.h"
#include "ui/color/color_id.h"
#include "ui/gfx/geometry/insets.h"
#include "ui/gfx/vector_icon_types.h"
#include "ui/views/accessibility/view_accessibility.h"
#include "ui/views/controls/button/md_text_button.h"
#include "ui/views/controls/image_view.h"
#include "ui/views/controls/label.h"
#include "ui/views/controls/separator.h"
#include "ui/views/layout/box_layout.h"
#include "ui/views/style/typography.h"

namespace ahoi::sync_status {
namespace {

constexpr int kRowSpacing = 10;
constexpr int kIconSize = 18;

std::u16string Text(const char16_t* de, const char16_t* en) {
  return base::i18n::GetDefaultIcuLocale().language_subtag() == "de" ? de : en;
}

std::unique_ptr<views::Label> MakeLabel(std::u16string text, bool muted) {
  auto label = std::make_unique<views::Label>(std::move(text));
  label->SetSubpixelRenderingEnabled(false);
  label->SetHorizontalAlignment(gfx::ALIGN_LEFT);
  label->SetEnabledColor(muted ? visual_style::kMutedText
                               : visual_style::kText);
  return label;
}

std::unique_ptr<views::ImageView> MakeIcon(const gfx::VectorIcon& icon,
                                           ui::ColorId color) {
  return std::make_unique<views::ImageView>(
      ui::ImageModel::FromVectorIcon(icon, color, kIconSize));
}

const gfx::VectorIcon& IconFor(sync::DeviceType type) {
  switch (type) {
    case sync::DeviceType::kMacDesktop:
      return vector_icons::kDesktopWindowsIcon;
    case sync::DeviceType::kIPhone:
      return kSmartphoneRefreshOldIcon;
    case sync::DeviceType::kIPad:
      return kTabletFilledIcon;
    case sync::DeviceType::kOther:
      return vector_icons::kDevicesIcon;
  }
}

const gfx::VectorIcon& IconFor(Tone tone) {
  switch (tone) {
    case Tone::kReady:
      return vector_icons::kCheckCircleFilledIcon;
    case Tone::kBusy:
      return vector_icons::kSyncIcon;
    case Tone::kOff:
    case Tone::kAttention:
      return vector_icons::kErrorIcon;
  }
}

std::u16string StateOf(const Device& device, base::Time now) {
  if (device.is_this_device) {
    return Text(u"Dieses Gerät", u"This device");
  }
  if (device.online) {
    return Text(u"Verbunden", u"Connected");
  }
  return ui::TimeFormat::Simple(ui::TimeFormat::FORMAT_ELAPSED,
                                ui::TimeFormat::LENGTH_LONG,
                                now - device.last_seen);
}

views::View* AddRow(views::View* parent) {
  auto* const row = parent->AddChildView(std::make_unique<views::View>());
  row->SetLayoutManager(std::make_unique<views::BoxLayout>(
      views::BoxLayout::Orientation::kHorizontal, gfx::Insets(), kRowSpacing));
  return row;
}

}  // namespace

ui::ColorId ColorForTone(Tone tone) {
  switch (tone) {
    case Tone::kReady:
      return ui::kColorAlertLowSeverity;
    case Tone::kBusy:
      return visual_style::kAccent;
    case Tone::kAttention:
      return ui::kColorAlertMediumSeverityIcon;
    case Tone::kOff:
      return visual_style::kMutedText;
  }
}

SyncStatusPanel::SyncStatusPanel(base::RepeatingClosure sync_now,
                                 base::RepeatingClosure open_settings) {
  auto* const layout = SetLayoutManager(std::make_unique<views::BoxLayout>(
      views::BoxLayout::Orientation::kVertical, gfx::Insets(), kRowSpacing));
  layout->set_cross_axis_alignment(
      views::BoxLayout::CrossAxisAlignment::kStretch);
  GetViewAccessibility().SetRole(ax::mojom::Role::kGroup);
  GetViewAccessibility().SetName(std::u16string(u"Ahoi Sync"));

  auto* const title = AddChildView(std::make_unique<views::Label>(
      u"Ahoi Sync", views::style::CONTEXT_DIALOG_TITLE,
      views::style::STYLE_HEADLINE_4));
  title->SetSubpixelRenderingEnabled(false);
  title->SetHorizontalAlignment(gfx::ALIGN_LEFT);
  title->SetEnabledColor(visual_style::kText);

  details_ = AddChildView(std::make_unique<views::View>());
  details_
      ->SetLayoutManager(std::make_unique<views::BoxLayout>(
          views::BoxLayout::Orientation::kVertical, gfx::Insets(), kRowSpacing))
      ->set_cross_axis_alignment(
          views::BoxLayout::CrossAxisAlignment::kStretch);

  sync_now_button_ = AddChildView(std::make_unique<views::MdTextButton>(
      std::move(sync_now), Text(u"Jetzt synchronisieren", u"Sync now")));
  auto* const settings = AddChildView(std::make_unique<views::MdTextButton>(
      std::move(open_settings),
      Text(u"Sync-Einstellungen öffnen", u"Open sync settings")));
  settings->SetStyle(ui::ButtonStyle::kProminent);
  settings_button_ = settings;
}

SyncStatusPanel::~SyncStatusPanel() = default;

void SyncStatusPanel::Update(const sync::SyncStatusPresentation& status,
                             const std::vector<Device>& devices,
                             base::Time now) {
  details_->RemoveAllChildViews();
  const Tone tone = ToneFor(status.reason);

  views::View* const state = AddRow(details_);
  state->AddChildView(MakeIcon(IconFor(tone), ColorForTone(tone)));
  views::Label* const sentence =
      state->AddChildView(MakeLabel(StatusText(status.reason), false));
  sentence->SetMultiLine(true);
  static_cast<views::BoxLayout*>(state->GetLayoutManager())
      ->SetFlexForView(sentence, 1);

  if (!devices.empty()) {
    details_->AddChildView(std::make_unique<views::Separator>())
        ->SetColorId(visual_style::kDivider);
  }
  for (const Device& device : devices) {
    views::View* const row = AddRow(details_);
    row->AddChildView(MakeIcon(IconFor(device.type), visual_style::kMutedText));
    views::Label* const name = row->AddChildView(MakeLabel(device.name, false));
    name->SetElideBehavior(gfx::ELIDE_TAIL);
    static_cast<views::BoxLayout*>(row->GetLayoutManager())
        ->SetFlexForView(name, 1);
    views::Label* const presence =
        row->AddChildView(MakeLabel(StateOf(device, now), true));
    if (device.online) {
      presence->SetEnabledColor(ColorForTone(Tone::kReady));
    }
  }
  details_->AddChildView(std::make_unique<views::Separator>())
      ->SetColorId(visual_style::kDivider);
  sync_now_button_->SetVisible(status.can_sync_now);
  PreferredSizeChanged();
}

BEGIN_METADATA(SyncStatusPanel)
END_METADATA

}  // namespace ahoi::sync_status
