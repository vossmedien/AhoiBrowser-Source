// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#include "ahoi/browser/ui/sidebar/sidebar_open_row_motion.h"

#include <algorithm>
#include <utility>

#include "ahoi/browser/ui/motion/motion_tokens.h"
#include "ahoi/browser/ui/motion/motion_trace.h"
#include "ahoi/browser/ui/sidebar/sidebar_remote_tab_views.h"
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

}  // namespace

bool SidebarOpenRowMotion::Key::Matches(const Key& other) const {
  return (tab && tab == other.tab) || (page && page == other.page);
}

SidebarOpenRowMotion::SidebarOpenRowMotion(views::View& rows,
                                           PageOfTab page_of_tab)
    : rows_(rows),
      page_of_tab_(std::move(page_of_tab)),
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

  const auto listed = [](const std::vector<Row>& rows, const Row& row) {
    return std::ranges::any_of(
        rows, [&](const Row& other) { return other.key.Matches(row.key); });
  };
  // Rows of another device come and go with its reports and never move the
  // list by themselves.
  std::vector<Row> added;
  for (const Row& row : now) {
    if (row.key.tab && row.height > 0 && !listed(before, row)) {
      added.push_back(row);
    }
  }
  std::vector<Row> gaps;
  size_t removed = 0;
  int gap = 0;
  for (const Row& row : before) {
    if (row.height == 0) {
      continue;
    }
    if (listed(now, row)) {
      if (gap > 0) {
        gaps.push_back({row.key, std::exchange(gap, 0)});
      }
    } else if (row.key.tab) {
      gap += row.height;
      ++removed;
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

std::optional<SidebarOpenRowMotion::Key> SidebarOpenRowMotion::KeyOf(
    views::View* row) const {
  if (const auto tab = GetOpenTabForView(row)) {
    return Key{.tab = tab->GetHandle().raw_value(),
               .page = page_of_tab_.Run(tab.get())};
  }
  if (const auto remote = GetRemoteTabForView(row)) {
    return Key{.page = remote->tree_node_id};
  }
  for (views::View* const child : row->children()) {
    if (const auto key = KeyOf(child)) {
      return key;
    }
  }
  return std::nullopt;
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
  const auto find = [](const std::vector<Row>& rows, const Key& key) {
    return std::ranges::find_if(
        rows, [&](const Row& row) { return row.key.Matches(key); });
  };
  for (views::View* const child : rows_->children()) {
    const auto key = KeyOf(child);
    if (!key) {
      continue;
    }
    if (const auto row = find(growing_, *key); row != growing_.end()) {
      child->SetPreferredSize(
          gfx::Size(child->GetPreferredSize().width(),
                    base::ClampRound(row->height * progress)));
    }
    if (const auto gap = find(gaps_, *key); gap != gaps_.end()) {
      child->SetProperty(
          views::kMarginsKey,
          gfx::Insets::TLBR(base::ClampRound(gap->height * (1.0 - progress)), 0,
                            0, 0));
    }
  }
  rows_->InvalidateLayout();
}

}  // namespace ahoi::sidebar
