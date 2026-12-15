// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#ifndef AHOI_BROWSER_UI_MODAL_OVERLAY_CONTROLLER_H_
#define AHOI_BROWSER_UI_MODAL_OVERLAY_CONTROLLER_H_

#include <cstdint>
#include <memory>
#include <vector>

#include "base/functional/callback.h"
#include "base/memory/raw_ptr.h"
#include "base/memory/ref_counted.h"
#include "base/memory/scoped_refptr.h"
#include "base/memory/weak_ptr.h"
#include "base/scoped_observation.h"
#include "base/time/time.h"
#include "cc/metrics/frame_sequence_metrics.h"
#include "ui/views/focus/focus_manager.h"
#include "ui/views/view_observer.h"
#include "ui/views/view_tracker.h"
#include "ui/views/widget/widget_observer.h"

namespace views {
class View;
class Widget;
}  // namespace views

namespace ui {
class AnimationThroughputReporter;
class Layer;
}  // namespace ui

namespace ahoi {

// Coordinates one browser-window-local modal surface. The panel remains owned
// by its feature controller; this class owns only the full-window scrim,
// animation and focus lifecycle. This lets command bar and sidebar dialogs use
// the same modality without coupling their content or Widget ownership.
class ModalOverlayController final : public views::ViewObserver,
                                     public views::WidgetObserver,
                                     public views::FocusChangeListener {
 public:
  enum class MotionSurface {
    kModal,
    kCommandBar,
  };

  ModalOverlayController(views::View* window_host, views::View* center_anchor);
  ModalOverlayController(const ModalOverlayController&) = delete;
  ModalOverlayController& operator=(const ModalOverlayController&) = delete;
  ~ModalOverlayController() override;

  // Anchor for BubbleBorder::FLOAT panels. It is the browser contents area,
  // deliberately excluding the vertical sidebar.
  views::View* center_anchor() const;

  // Shows `panel_widget`, installs the full-window event-blocking scrim and
  // starts the entrance animation. `request_panel_close` must close the panel
  // Widget when called after the exit animation. Returns false if another
  // panel is still active or any required host has already been destroyed.
  bool ShowPanel(views::Widget* panel_widget,
                 base::RepeatingClosure request_panel_close,
                 MotionSurface motion_surface = MotionSurface::kModal);

  // Requests one controlled close. Repeated requests while closing are
  // consumed without invoking `request_panel_close` more than once.
  bool RequestClose(views::Widget* panel_widget);

  // Called by the panel owner when a Widget closes through another path (for
  // example parent shutdown or a browser command that changes activation).
  void NotifyPanelClosed(views::Widget* panel_widget,
                         bool restore_focus = true);

  // Detaches an owner that is being destroyed. No close callback or focus
  // restoration is performed.
  void DismissPanelImmediately(views::Widget* panel_widget);

  bool IsShowingPanel(const views::Widget* panel_widget) const;

  // Returns whether this browser window currently owns any open or closing
  // Ahoi modal panel. Runtime input gates use this instead of inspecting the
  // always-present scrim view.
  bool IsShowingAnyPanel() const;

  // Runs `callback` once no panel is open or closing: soon when idle, else
  // after the active panel has closed. A panel action that opens another panel
  // (the command bar's "Zusammenführen mit …" opening the merge dialog) uses
  // this, because ShowPanel() refuses while the first panel still fades out.
  // Callbacks run one at a time; when one opens a panel, the rest wait for it.
  void RunWhenIdle(base::OnceClosure callback);

  views::View* scrim_view_for_testing() const;

 private:
  enum class State {
    kIdle,
    kOpen,
    kClosing,
  };

  void UpdateScrimBounds();
  void AnimateOpen();
  // Returns what the transition's animation runs when it ends.
  base::OnceClosure StartThroughputReport(const char* transition,
                                          base::TimeDelta planned,
                                          ui::Layer* layer);
  const char* TransitionName(bool opening) const;
  void OnThroughputReport(
      const char* transition,
      base::TimeDelta planned,
      base::TimeTicks started,
      scoped_refptr<base::RefCountedData<base::TimeTicks>> ended,
      const cc::FrameSequenceMetrics::CustomReportData& data);
  void FinishClose(uint64_t generation);
  void ScheduleFinishClose(uint64_t generation);
  void ResetActivePanel(bool restore_focus);
  void ScheduleFocusRestore();
  void RestoreFocus();
  void OnScrimPressed();
  void ScheduleIdleCallbacks();
  void RunIdleCallbacks();

  // views::ViewObserver:
  void OnViewBoundsChanged(views::View* observed_view) override;
  void OnViewIsDeleting(views::View* observed_view) override;

  // views::WidgetObserver:
  void OnWidgetVisibilityChanged(views::Widget* widget, bool visible) override;
  void OnWidgetDestroyed(views::Widget* widget) override;

  // views::FocusChangeListener:
  void OnDidChangeFocus(views::View* focused_before,
                        views::View* focused_now) override;

  raw_ptr<views::View> window_host_ = nullptr;
  views::ViewTracker center_anchor_tracker_;
  views::ViewTracker scrim_tracker_;
  views::ViewTracker previously_focused_view_tracker_;
  raw_ptr<views::Widget> panel_widget_ = nullptr;
  bool reactivate_host_after_close_ = false;
  base::RepeatingClosure request_panel_close_;
  State state_ = State::kIdle;
  uint64_t close_generation_ = 0;
  int focus_restore_attempts_ = 0;
  MotionSurface motion_surface_ = MotionSurface::kModal;
  std::unique_ptr<ui::AnimationThroughputReporter> throughput_reporter_;
  std::vector<base::OnceClosure> idle_callbacks_;

  base::ScopedObservation<views::View, views::ViewObserver>
      window_host_observation_{this};
  base::ScopedObservation<views::Widget, views::WidgetObserver>
      panel_widget_observation_{this};
  base::ScopedObservation<views::FocusManager, views::FocusChangeListener>
      host_focus_observation_{this};
  base::WeakPtrFactory<ModalOverlayController> weak_ptr_factory_{this};
};

}  // namespace ahoi

#endif  // AHOI_BROWSER_UI_MODAL_OVERLAY_CONTROLLER_H_
