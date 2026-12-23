// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#include "ahoi/browser/ui/sidebar/sidebar_open_row_motion.h"

#include <algorithm>
#include <utility>

#include "ahoi/browser/ui/motion/motion_tokens.h"
#include "ahoi/browser/ui/motion/motion_trace.h"
#include "ahoi/browser/ui/sidebar/sidebar_runtime_tab_views.h"
#include "base/auto_reset.h"
#include "base/numerics/safe_conversions.h"
#include "components/tabs/public/tab_interface.h"
#include "ui/gfx/animation/tween.h"
#include "ui/gfx/geometry/insets.h"
#include "ui/gfx/geometry/size.h"
#include "ui/views/view.h"
#include "ui/views/view_class_properties.h"

namespace ahoi::sidebar {
namespace {

// More rows than this come from a restore or a bulk close.
constexpr size_t kMaxMovingRows = 4;

std::optional<int> KeyOf(views::View* row) {
  if (const auto tab = GetOpenTabForView(row)) {
    return tab->GetHandle().raw_value();
  }
  for (views::View* const child : row->children()) {
    if (const auto key = KeyOf(child)) {
      return key;
    }
  }
  return std::nullopt;
}

}  // namespace

SidebarOpenRowMotion::SidebarOpenRowMotion(views::View& rows)
    : rows_(rows),
      animation_(motion::kNormal,
                 gfx::LinearAnimation::kDefaultFrameRate,
                 this) {}

SidebarOpenRowMotion::~SidebarOpenRowMotion() = default;

void SidebarOpenRowMotion::OnRowsRebuilt(
    const std::optional<base::Uuid>& workspace,
    bool filtered) {
  std::vector<Row> now = ReadRows();
  const std::vector<Row> before = std::exchange(shown_, now);
  const bool comparable = comparable_ && !filtered && workspace == workspace_ &&
                          gfx::Animation::ShouldRenderRichAnimation();
  comparable_ = !filtered;
  workspace_ = workspace;
  if (!comparable) {
    Finish();
    return;
  }

  std::map<Key, int> added;
  for (const Row& row : now) {
    if (row.height > 0 && !std::ranges::contains(before, row.key, &Row::key)) {
      added.emplace(row.key, row.height);
    }
  }
  std::map<Key, int> gaps;
  size_t removed = 0;
  int gap = 0;
  for (const Row& row : before) {
    if (row.height > 0 && !std::ranges::contains(now, row.key, &Row::key)) {
      gap += row.height;
      ++removed;
    } else if (row.height > 0 && gap > 0) {
      gaps.emplace(row.key, std::exchange(gap, 0));
    }
  }
  const size_t changed = added.size() + removed;
  if (changed > kMaxMovingRows) {
    Finish();
    return;
  }
  // The rows were replaced without a change: the new ones go on moving.
  if (changed > 0) {
    Finish();
    growing_ = std::move(added);
    gaps_ = std::move(gaps);
    if (!growing_.empty() || !gaps_.empty()) {
      animation_.Start();
    }
  }
  if (is_animating()) {
    Apply();
  }
}

void SidebarOpenRowMotion::AnimationProgressed(
    const gfx::Animation* animation) {
  motion::RecordFrame("sidebar-open-rows", motion::Token::kNormal,
                      motion::kNormal, animation->GetCurrentValue());
  Apply();
}

void SidebarOpenRowMotion::AnimationEnded(const gfx::Animation* animation) {
  if (!finishing_) {
    Finish();
  }
}

std::vector<SidebarOpenRowMotion::Row> SidebarOpenRowMotion::ReadRows() const {
  std::vector<Row> rows;
  for (views::View* const child : rows_->children()) {
    // A row of a collapsed group is there, but takes no room: folding a group
    // is neither a new tab nor a closed one.
    if (const auto key = KeyOf(child)) {
      rows.push_back(
          {*key, child->GetVisible() ? child->GetPreferredSize().height() : 0});
    }
  }
  return rows;
}

void SidebarOpenRowMotion::Finish() {
  const base::AutoReset<bool> finishing(&finishing_, true);
  animation_.Stop();
  if (growing_.empty() && gaps_.empty()) {
    return;
  }
  Apply();
  growing_.clear();
  gaps_.clear();
}

void SidebarOpenRowMotion::Apply() {
  const double progress =
      is_animating() ? gfx::Tween::CalculateValue(motion::kEaseOut,
                                                  animation_.GetCurrentValue())
                     : 1.0;
  for (views::View* const child : rows_->children()) {
    const auto key = KeyOf(child);
    if (!key) {
      continue;
    }
    if (const auto row = growing_.find(*key); row != growing_.end()) {
      child->SetPreferredSize(
          gfx::Size(child->GetPreferredSize().width(),
                    base::ClampRound(row->second * progress)));
    }
    if (const auto gap = gaps_.find(*key); gap != gaps_.end()) {
      child->SetProperty(
          views::kMarginsKey,
          gfx::Insets::TLBR(base::ClampRound(gap->second * (1.0 - progress)), 0,
                            0, 0));
    }
  }
  rows_->InvalidateLayout();
}

}  // namespace ahoi::sidebar
