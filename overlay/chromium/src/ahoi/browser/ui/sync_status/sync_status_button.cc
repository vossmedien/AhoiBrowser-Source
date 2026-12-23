// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#include "ahoi/browser/ui/sync_status/sync_status_button.h"

#include <iterator>
#include <string>
#include <utility>

#include "ahoi/browser/sync/cloudkit_sync_configuration_mac.h"
#include "ahoi/browser/sync/profile_sync_service.h"
#include "ahoi/browser/sync/profile_sync_service_factory.h"
#include "ahoi/browser/ui/sync_status/sync_status_panel.h"
#include "ahoi/browser/ui/sync_status/sync_status_summary.h"
#include "ahoi/browser/ui/visual_style.h"
#include "base/functional/bind.h"
#include "base/functional/callback_helpers.h"
#include "base/memory/raw_ptr.h"
#include "base/memory/weak_ptr.h"
#include "base/scoped_observation.h"
#include "base/strings/strcat.h"
#include "base/task/single_thread_task_runner.h"
#include "base/time/time.h"
#include "chrome/browser/profiles/profile.h"
#include "chrome/browser/ui/browser_window/public/browser_window_interface.h"
#include "chrome/browser/ui/chrome_pages.h"
#include "chrome/browser/ui/color/chrome_color_id.h"
#include "chrome/browser/ui/views/toolbar/toolbar_button.h"
#include "components/vector_icons/cc_macros.h"
#include "ui/base/metadata/metadata_header_macros.h"
#include "ui/base/metadata/metadata_impl_macros.h"
#include "ui/base/mojom/dialog_button.mojom.h"
#include "ui/color/color_provider.h"
#include "ui/compositor/layer.h"
#include "ui/gfx/canvas.h"
#include "ui/gfx/geometry/insets.h"
#include "ui/gfx/geometry/rect_f.h"
#include "ui/gfx/vector_icon_types.h"
#include "ui/views/accessibility/view_accessibility.h"
#include "ui/views/bubble/bubble_border.h"
#include "ui/views/bubble/bubble_dialog_delegate_view.h"
#include "ui/views/view_class_properties.h"
#include "ui/views/widget/widget.h"

#define DECLARE_VECTOR_COMMAND(x) using gfx::x;
DECLARE_VECTOR_COMMANDS

namespace ahoi {
namespace {

// The outline of a cloud. Chromium only has clouds with an arrow or a line
// through them.
VECTOR_ICON_REP_TEMPLATE(kCloudPath,
                         CANVAS_DIMENSIONS,
                         20,
                         MOVE_TO,
                         5.02f,
                         16.17f,
                         CUBIC_TO,
                         3.85f,
                         16.17f,
                         2.87f,
                         15.76f,
                         2.06f,
                         14.96f,
                         CUBIC_TO,
                         1.26f,
                         14.14f,
                         0.85f,
                         13.15f,
                         0.85f,
                         12,
                         CUBIC_TO,
                         0.85f,
                         10.9f,
                         1.21f,
                         9.96f,
                         1.92f,
                         9.17f,
                         CUBIC_TO,
                         2.64f,
                         8.36f,
                         3.54f,
                         7.92f,
                         4.63f,
                         7.85f,
                         CUBIC_TO,
                         4.97f,
                         6.66f,
                         5.64f,
                         5.69f,
                         6.63f,
                         4.96f,
                         CUBIC_TO,
                         7.63f,
                         4.21f,
                         8.75f,
                         3.83f,
                         10,
                         3.83f,
                         CUBIC_TO,
                         11.5f,
                         3.83f,
                         12.81f,
                         4.31f,
                         13.92f,
                         5.27f,
                         CUBIC_TO,
                         15.03f,
                         6.22f,
                         15.6f,
                         7.41f,
                         15.65f,
                         8.85f,
                         CUBIC_TO,
                         16.63f,
                         8.9f,
                         17.46f,
                         9.27f,
                         18.13f,
                         9.98f,
                         CUBIC_TO,
                         18.81f,
                         10.67f,
                         19.15f,
                         11.51f,
                         19.15f,
                         12.5f,
                         CUBIC_TO,
                         19.15f,
                         13.51f,
                         18.78f,
                         14.38f,
                         18.06f,
                         15.1f,
                         CUBIC_TO,
                         17.35f,
                         15.81f,
                         16.49f,
                         16.17f,
                         15.48f,
                         16.17f,
                         CLOSE,
                         MOVE_TO,
                         15.48f,
                         14.44f,
                         CUBIC_TO,
                         16.02f,
                         14.44f,
                         16.48f,
                         14.25f,
                         16.85f,
                         13.88f,
                         CUBIC_TO,
                         17.23f,
                         13.5f,
                         17.42f,
                         13.04f,
                         17.42f,
                         12.5f,
                         CUBIC_TO,
                         17.42f,
                         11.96f,
                         17.23f,
                         11.5f,
                         16.85f,
                         11.13f,
                         CUBIC_TO,
                         16.48f,
                         10.75f,
                         16.02f,
                         10.56f,
                         15.48f,
                         10.56f,
                         H_LINE_TO,
                         13.92f,
                         V_LINE_TO,
                         8.98f,
                         CUBIC_TO,
                         13.92f,
                         7.99f,
                         13.53f,
                         7.18f,
                         12.75f,
                         6.54f,
                         CUBIC_TO,
                         11.97f,
                         5.89f,
                         11.05f,
                         5.56f,
                         9.98f,
                         5.56f,
                         CUBIC_TO,
                         8.92f,
                         5.56f,
                         8.03f,
                         5.96f,
                         7.29f,
                         6.75f,
                         CUBIC_TO,
                         6.57f,
                         7.53f,
                         6.13f,
                         8.47f,
                         5.98f,
                         9.56f,
                         H_LINE_TO,
                         5.02f,
                         CUBIC_TO,
                         4.34f,
                         9.56f,
                         3.76f,
                         9.81f,
                         3.29f,
                         10.29f,
                         CUBIC_TO,
                         2.82f,
                         10.76f,
                         2.58f,
                         11.33f,
                         2.58f,
                         12,
                         CUBIC_TO,
                         2.58f,
                         12.68f,
                         2.82f,
                         13.26f,
                         3.29f,
                         13.73f,
                         CUBIC_TO,
                         3.76f,
                         14.2f,
                         4.34f,
                         14.44f,
                         5.02f,
                         14.44f,
                         CLOSE)
VECTOR_ICON_TEMPLATE_CC(kCloudRepList, kCloudIcon, {kCloudPath})

constexpr int kDotSize = 9;
constexpr int kPanelWidth = 320;
// A click on the button first closes the open panel.
constexpr base::TimeDelta kClosedByThisClick = base::Milliseconds(150);

// Colored by state, with a rim in the color of the toolbar.
class StatusDot final : public views::View {
  METADATA_HEADER(StatusDot, views::View)

 public:
  StatusDot() {
    SetCanProcessEventsWithinSubtree(false);
    SetProperty(views::kViewIgnoredByLayoutKey, true);
    GetViewAccessibility().SetIsIgnored(true);
    // The button paints its image into a layer while it is hovered.
    SetPaintToLayer();
    layer()->SetFillsBoundsOpaquely(false);
  }

  void SetTone(sync_status::Tone tone) {
    if (tone_ != tone) {
      tone_ = tone;
      SchedulePaint();
    }
  }

  // views::View:
  void OnPaint(gfx::Canvas* canvas) override {
    const gfx::RectF bounds(GetLocalBounds());
    cc::PaintFlags flags;
    flags.setAntiAlias(true);
    flags.setColor(GetColorProvider()->GetColor(kColorToolbar));
    canvas->DrawCircle(bounds.CenterPoint(), bounds.width() / 2, flags);
    flags.setColor(
        GetColorProvider()->GetColor(sync_status::ColorForTone(tone_)));
    canvas->DrawCircle(bounds.CenterPoint(), bounds.width() / 2 - 1.5f, flags);
  }

 private:
  sync_status::Tone tone_ = sync_status::Tone::kReady;
};

BEGIN_METADATA(StatusDot)
END_METADATA

class SyncStatusButton final : public ToolbarButton,
                               public sync::ProfileSyncService::Observer {
  METADATA_HEADER(SyncStatusButton, ToolbarButton)

 public:
  SyncStatusButton(BrowserWindowInterface* browser,
                   sync::ProfileSyncService* service)
      : ToolbarButton(base::BindRepeating(&SyncStatusButton::TogglePanel,
                                          base::Unretained(this))),
        browser_(browser),
        service_(service) {
    SetVectorIcon(kCloudIcon);
    GetViewAccessibility().SetHasPopup(ax::mojom::HasPopup::kDialog);
    dot_ = AddChildView(std::make_unique<StatusDot>());
    observation_.Observe(service);
    Update();
  }

  ~SyncStatusButton() override {
    // The panel's buttons point here.
    if (panel_widget_) {
      panel_ = nullptr;
      panel_widget_->CloseNow();
    }
  }

  // ToolbarButton:
  bool OnMousePressed(const ui::MouseEvent& event) override {
    closes_panel_ = panel_widget_ || base::TimeTicks::Now() - panel_closed_at_ <
                                         kClosedByThisClick;
    return ToolbarButton::OnMousePressed(event);
  }

  void OnBoundsChanged(const gfx::Rect& previous_bounds) override {
    ToolbarButton::OnBoundsChanged(previous_bounds);
    // At the lower right of the cloud.
    const gfx::Point center = GetLocalBounds().CenterPoint();
    dot_->SetBounds(GetMirroredXWithWidthInView(center.x() + 3, kDotSize),
                    center.y() + 1, kDotSize, kDotSize);
  }

 private:
  // sync::ProfileSyncService::Observer:
  void OnAhoiDeviceTabsChanged(
      const sync::DeviceTabsSnapshot& snapshot) override {
    if (panel_) {
      Update();
    }
  }
  void OnAhoiSyncStatusChanged(
      const sync::SyncTransportStatus& status) override {
    Update();
  }
  void OnAhoiSharedTabSyncStateChanged(
      const sync::SharedTabSyncState& state) override {
    Update();
  }

  void Update() {
    const sync::SyncStatusPresentation status = sync::DescribeSyncStatus(
        service_->transport_status(),
        sync::CloudKitSyncConfigurationMac::FromMainBundle().has_value(),
        service_->shared_tab_sync_state().issue);
    const sync_status::Tone tone = sync_status::ToneFor(status.reason);
    SetVisible(tone != sync_status::Tone::kOff);
    dot_->SetTone(tone);
    const std::u16string label =
        base::StrCat({u"Ahoi Sync: ", sync_status::StatusText(status.reason)});
    SetTooltipText(label);
    GetViewAccessibility().SetName(label);
    if (panel_) {
      const base::Time now = base::Time::Now();
      panel_->Update(
          status,
          sync_status::DevicesToShow(service_->snapshot(),
                                     service_->local_device_id(), now),
          now);
    }
  }

  void TogglePanel(const ui::Event& event) {
    const bool closes = event.IsMouseEvent()
                            ? std::exchange(closes_panel_, false)
                            : panel_widget_ != nullptr;
    if (panel_widget_) {
      panel_widget_->Close();
    }
    if (!closes) {
      ShowPanel();
    }
  }

  void ShowPanel() {
    auto panel = std::make_unique<sync_status::SyncStatusPanel>(
        base::BindRepeating(&SyncStatusButton::SyncNow, base::Unretained(this)),
        base::BindRepeating(&SyncStatusButton::OpenSettings,
                            base::Unretained(this)));
    panel_ = panel.get();
    Update();
    auto delegate = std::make_unique<views::BubbleDialogDelegate>(
        this, views::BubbleBorder::TOP_RIGHT,
        views::BubbleBorder::DIALOG_SHADOW, /*autosize=*/true);
    delegate->SetButtons(static_cast<int>(ui::mojom::DialogButton::kNone));
    delegate->SetShowCloseButton(false);
    delegate->SetShowTitle(false);
    delegate->SetAccessibleTitle(u"Ahoi Sync");
    delegate->set_fixed_width(kPanelWidth);
    delegate->set_margins(gfx::Insets(visual_style::kDeveloperToolkitInset));
    delegate->set_use_round_corners(true);
    delegate->set_corner_radius(visual_style::kPanelCornerRadius);
    delegate->SetBackgroundColor(visual_style::kChromeSurface);
    delegate->set_close_on_deactivate(true);
    delegate->SetInitiallyFocusedView(panel->settings_button());
    delegate->SetContentsView(std::move(panel));
    panel_widget_ = views::BubbleDialogDelegate::CreateBubble(
        delegate.get(),
        base::IgnoreArgs<views::Widget::ClosedReason>(base::BindOnce(
            &SyncStatusButton::OnPanelClosed, weak_ptr_factory_.GetWeakPtr())));
    if (!panel_widget_) {
      panel_ = nullptr;
      return;
    }
    panel_delegate_ = std::move(delegate);
    panel_widget_->Show();
  }

  void OnPanelClosed() {
    panel_ = nullptr;
    panel_closed_at_ = base::TimeTicks::Now();
    // Not from within the widget's own call.
    auto runner = base::SingleThreadTaskRunner::GetCurrentDefault();
    runner->DeleteSoon(FROM_HERE, std::move(panel_widget_));
    runner->DeleteSoon(FROM_HERE, std::move(panel_delegate_));
  }

  void SyncNow() { service_->SyncNowFromUser(); }

  void OpenSettings() {
    if (panel_widget_) {
      panel_widget_->Close();
    }
    chrome::ShowSettingsSubPage(browser_, "ahoi");
  }

  const raw_ptr<BrowserWindowInterface> browser_;
  const raw_ptr<sync::ProfileSyncService> service_;
  raw_ptr<StatusDot> dot_ = nullptr;
  std::unique_ptr<views::BubbleDialogDelegate> panel_delegate_;
  std::unique_ptr<views::Widget> panel_widget_;
  raw_ptr<sync_status::SyncStatusPanel> panel_ = nullptr;
  base::TimeTicks panel_closed_at_;
  bool closes_panel_ = false;
  base::ScopedObservation<sync::ProfileSyncService,
                          sync::ProfileSyncService::Observer>
      observation_{this};
  base::WeakPtrFactory<SyncStatusButton> weak_ptr_factory_{this};
};

BEGIN_METADATA(SyncStatusButton)
END_METADATA

}  // namespace

std::unique_ptr<views::View> CreateSyncStatusButton(
    BrowserWindowInterface* browser) {
  Profile* const profile = browser ? browser->GetProfile() : nullptr;
  sync::ProfileSyncService* const service =
      profile && !profile->IsOffTheRecord()
          ? sync::ProfileSyncServiceFactory::GetForProfile(profile)
          : nullptr;
  return service ? std::make_unique<SyncStatusButton>(browser, service)
                 : nullptr;
}

}  // namespace ahoi
