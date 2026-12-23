// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#ifndef AHOI_BROWSER_UI_SIDEBAR_SIDEBAR_OPEN_ROW_MOTION_H_
#define AHOI_BROWSER_UI_SIDEBAR_SIDEBAR_OPEN_ROW_MOTION_H_

#include <map>
#include <optional>
#include <vector>

#include "base/memory/raw_ref.h"
#include "base/uuid.h"
#include "ui/gfx/animation/animation_delegate.h"
#include "ui/gfx/animation/linear_animation.h"

namespace views {
class View;
}

namespace ahoi::sidebar {

// Lets a new open tab's row grow into the list and closes the gap a closed one
// leaves. The host replaces every row on each refresh, so the motion is kept
// by tab and applied to whichever row shows it. Rows have their final state
// for input from the first frame; only heights and gaps move.
class SidebarOpenRowMotion final : public gfx::AnimationDelegate {
 public:
  // `rows` lays its children out vertically and outlives this object.
  explicit SidebarOpenRowMotion(views::View& rows);
  SidebarOpenRowMotion(const SidebarOpenRowMotion&) = delete;
  SidebarOpenRowMotion& operator=(const SidebarOpenRowMotion&) = delete;
  ~SidebarOpenRowMotion() override;

  // Call after the rows were rebuilt. Another `workspace`, a filtered list or
  // a bulk change is shown at once.
  void OnRowsRebuilt(const std::optional<base::Uuid>& workspace, bool filtered);

  bool is_animating() const { return animation_.is_animating(); }
  gfx::LinearAnimation* animation_for_testing() { return &animation_; }

 private:
  // The tab handle of a row; a split row goes by its first pane.
  using Key = int;
  struct Row {
    Key key;
    int height;
  };

  // gfx::AnimationDelegate:
  void AnimationProgressed(const gfx::Animation* animation) override;
  void AnimationEnded(const gfx::Animation* animation) override;

  std::vector<Row> ReadRows() const;
  void Finish();
  void Apply();

  const raw_ref<views::View> rows_;
  std::optional<base::Uuid> workspace_;
  bool comparable_ = false;
  std::vector<Row> shown_;
  // Rows that grow, with their full height.
  std::map<Key, int> growing_;
  // Gaps that close, by the row below them.
  std::map<Key, int> gaps_;
  // Stop() reports an end; a stop before the next change is none.
  bool finishing_ = false;
  gfx::LinearAnimation animation_;
};

}  // namespace ahoi::sidebar

#endif  // AHOI_BROWSER_UI_SIDEBAR_SIDEBAR_OPEN_ROW_MOTION_H_
