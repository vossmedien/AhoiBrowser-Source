// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#ifndef AHOI_BROWSER_COMMAND_BAR_COMMAND_BAR_PREVIEW_H_
#define AHOI_BROWSER_COMMAND_BAR_COMMAND_BAR_PREVIEW_H_

#include <memory>
#include <optional>
#include <string>

#include "ahoi/browser/command_bar/command_bar_types.h"
#include "base/functional/callback.h"
#include "base/memory/raw_ptr.h"
#include "base/memory/weak_ptr.h"
#include "base/time/time.h"
#include "base/timer/timer.h"
#include "ui/base/models/image_model.h"
#include "ui/gfx/geometry/rect.h"
#include "ui/gfx/geometry/size.h"
#include "ui/gfx/image/image_skia.h"
#include "ui/views/view_tracker.h"

namespace views {
class BubbleDialogDelegate;
class View;
class Widget;
}  // namespace views

namespace ahoi {

// What the card next to the command bar shows for a row (design A,
// 7 November 2026).
enum class CommandBarPreviewKind {
  // Searches, engine queries, commands, folders and Workspaces.
  kNone,
  // An open tab, or a saved page with a live tab: its real thumbnail.
  kThumbnail,
  // History, a saved page without a live tab, a website suggestion or the
  // guessed website: large icon, title, address and the last visit.
  kInfoCard,
};

CommandBarPreviewKind GetCommandBarPreviewKind(
    const CommandBarSuggestion& suggestion,
    bool has_live_tab);

struct CommandBarPreviewData {
  std::u16string title;
  std::u16string address;
  // "Zuletzt besucht vor 3 Tagen", "Nie besucht · Website-Vorschlag", ...
  std::u16string detail;
  ui::ImageModel icon;
  // Empty for an info card: the large icon and "Noch nicht geöffnet – kein
  // Vorschaubild" fill the thumbnail area.
  gfx::ImageSkia thumbnail;
  // An open tab whose thumbnail is still being copied: the large icon only,
  // without the "not opened" caption, until the image arrives.
  bool awaiting_thumbnail = false;
  // A live, scaled-down rendering of a page the browser has no thumbnail
  // for (8 November 2026). When set, it fills the thumbnail area.
  base::RepeatingCallback<std::unique_ptr<views::View>()> live_view;
};

// Where the card goes: right of the bar and top-aligned with the selected
// row when the work area has room, otherwise above the bar, never over the
// list. Nothing when neither fits.
std::optional<gfx::Rect> ComputeCommandBarPreviewBounds(
    const gfx::Rect& bar_in_screen,
    const gfx::Rect& row_in_screen,
    const gfx::Rect& work_area,
    const gfx::Size& card_size);

// The one passive preview card of a command bar. It follows the row the user
// hovers or selects with the keyboard after the sidebar's preview delay, never
// takes focus or pointer input, and loads nothing itself: all data comes from
// `resolve`, which reads only what the browser already has.
class CommandBarPreview final {
 public:
  // Same delay as the sidebar's tab preview (SidebarTabPreviewController).
  static constexpr base::TimeDelta kOpenDelay = base::Milliseconds(320);

  using ResolveCallback =
      base::RepeatingCallback<std::optional<CommandBarPreviewData>(
          const CommandBarSuggestion&)>;

  explicit CommandBarPreview(ResolveCallback resolve);
  CommandBarPreview(const CommandBarPreview&) = delete;
  CommandBarPreview& operator=(const CommandBarPreview&) = delete;
  ~CommandBarPreview();

  // The user hovered or keyboard-selected `suggestion` shown by `row`, or
  // left every previewable row (nullptr).
  void OnSelectionChanged(const CommandBarSuggestion* suggestion,
                          views::View* row);
  // Fresher data (a thumbnail, a visit time) for the current target.
  void Refresh();
  void Hide();

  bool is_pending_for_testing() const { return show_timer_.IsRunning(); }
  bool is_showing_for_testing() const { return !!widget_; }
  const std::optional<CommandBarSuggestion>& target_for_testing() const {
    return target_;
  }
  views::View* card_for_testing() const { return card_; }

 private:
  void Show();
  void UpdateCard(const CommandBarPreviewData& data);
  void CloseWidget();
  void OnWidgetClosed();

  const ResolveCallback resolve_;
  std::optional<CommandBarSuggestion> target_;
  views::ViewTracker row_tracker_;
  base::OneShotTimer show_timer_;
  raw_ptr<views::View> card_ = nullptr;
  std::unique_ptr<views::BubbleDialogDelegate> delegate_;
  std::unique_ptr<views::Widget> widget_;
  base::WeakPtrFactory<CommandBarPreview> weak_ptr_factory_{this};
};

}  // namespace ahoi

#endif  // AHOI_BROWSER_COMMAND_BAR_COMMAND_BAR_PREVIEW_H_
