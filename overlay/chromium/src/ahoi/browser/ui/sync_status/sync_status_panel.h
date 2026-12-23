// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#ifndef AHOI_BROWSER_UI_SYNC_STATUS_SYNC_STATUS_PANEL_H_
#define AHOI_BROWSER_UI_SYNC_STATUS_SYNC_STATUS_PANEL_H_

#include <vector>

#include "ahoi/browser/sync/sync_status_presentation.h"
#include "ahoi/browser/ui/sync_status/sync_status_summary.h"
#include "base/functional/callback_forward.h"
#include "base/memory/raw_ptr.h"
#include "base/time/time.h"
#include "ui/base/metadata/metadata_header_macros.h"
#include "ui/color/color_id.h"
#include "ui/views/view.h"

namespace views {
class LabelButton;
}

namespace ahoi::sync_status {

ui::ColorId ColorForTone(Tone tone);

// The content of the toolbar's sync panel.
class SyncStatusPanel final : public views::View {
  METADATA_HEADER(SyncStatusPanel, views::View)

 public:
  SyncStatusPanel(base::RepeatingClosure sync_now,
                  base::RepeatingClosure open_settings);
  SyncStatusPanel(const SyncStatusPanel&) = delete;
  SyncStatusPanel& operator=(const SyncStatusPanel&) = delete;
  ~SyncStatusPanel() override;

  // Shows the current state. The buttons stay, so the focus does too.
  void Update(const sync::SyncStatusPresentation& status,
              const std::vector<Device>& devices,
              base::Time now);

  views::LabelButton* sync_now_button() { return sync_now_button_; }
  views::LabelButton* settings_button() { return settings_button_; }

 private:
  raw_ptr<views::View> details_ = nullptr;
  raw_ptr<views::LabelButton> sync_now_button_ = nullptr;
  raw_ptr<views::LabelButton> settings_button_ = nullptr;
};

}  // namespace ahoi::sync_status

#endif  // AHOI_BROWSER_UI_SYNC_STATUS_SYNC_STATUS_PANEL_H_
