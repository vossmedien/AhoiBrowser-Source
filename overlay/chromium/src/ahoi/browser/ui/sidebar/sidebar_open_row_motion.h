// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#ifndef AHOI_BROWSER_UI_SIDEBAR_SIDEBAR_OPEN_ROW_MOTION_H_
#define AHOI_BROWSER_UI_SIDEBAR_SIDEBAR_OPEN_ROW_MOTION_H_

#include <optional>
#include <vector>

#include "base/functional/callback.h"
#include "base/memory/raw_ref.h"
#include "base/uuid.h"
#include "ui/gfx/animation/animation_delegate.h"
#include "ui/gfx/animation/linear_animation.h"

namespace tabs {
class TabInterface;
}

namespace views {
class View;
}

namespace ahoi::sidebar {

// Lets a new open tab's row grow into the list and closes the gap a closed one
// leaves. The host replaces every row on each refresh, so the motion is kept
// by tab and applied to whichever row shows it. Rows have their final state
// for input from the first frame; only heights and gaps move. A page that was
// listed from another device and is opened here, or the other way round, keeps
// its place: that is one tab, not a new and a closed one.
class SidebarOpenRowMotion final : public gfx::AnimationDelegate {
 public:
  // The page of a tab that is shared with other devices.
  using PageOfTab = base::RepeatingCallback<std::optional<base::Uuid>(
      const tabs::TabInterface*)>;

  // `rows` lays its children out vertically and outlives this object.
  SidebarOpenRowMotion(views::View& rows, PageOfTab page_of_tab);
  SidebarOpenRowMotion(const SidebarOpenRowMotion&) = delete;
  SidebarOpenRowMotion& operator=(const SidebarOpenRowMotion&) = delete;
  ~SidebarOpenRowMotion() override;

  // Call after the rows were rebuilt. Another `workspace`, a filtered list or
  // a bulk change is shown at once.
  void OnRowsRebuilt(const std::optional<base::Uuid>& workspace, bool filtered);

  bool is_animating() const { return animation_.is_animating(); }
  gfx::LinearAnimation* animation_for_testing() { return &animation_; }

 private:
  // What a row stands for; a split row goes by its first pane.
  struct Key {
    bool Matches(const Key& other) const;

    // Handle of the open tab. Rows of another device have none.
    std::optional<int> tab;
    std::optional<base::Uuid> page;
  };
  struct Row {
    Key key;
    int height;
  };

  // gfx::AnimationDelegate:
  void AnimationProgressed(const gfx::Animation* animation) override;
  void AnimationEnded(const gfx::Animation* animation) override;

  std::optional<Key> KeyOf(views::View* row) const;
  std::vector<Row> ReadRows() const;
  void Finish();
  void Apply();

  const raw_ref<views::View> rows_;
  const PageOfTab page_of_tab_;
  std::optional<base::Uuid> workspace_;
  bool comparable_ = false;
  std::vector<Row> shown_;
  // Rows that grow, with their full height.
  std::vector<Row> growing_;
  // Gaps that close, by the row below them.
  std::vector<Row> gaps_;
  // Stop() reports an end; a stop before the next change is none.
  bool finishing_ = false;
  gfx::LinearAnimation animation_;
};

}  // namespace ahoi::sidebar

#endif  // AHOI_BROWSER_UI_SIDEBAR_SIDEBAR_OPEN_ROW_MOTION_H_
