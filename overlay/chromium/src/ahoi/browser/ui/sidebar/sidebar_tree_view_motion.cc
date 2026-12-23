// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#include <algorithm>
#include <optional>

#include "ahoi/browser/ui/sidebar/sidebar_tree_view.h"
#include "ahoi/browser/ui/motion/motion_tokens.h"
#include "ahoi/browser/ui/motion/motion_trace.h"
#include "base/functional/bind.h"
#include "base/location.h"
#include "base/task/sequenced_task_runner.h"
#include "ui/gfx/animation/animation.h"
#include "ui/views/accessibility/view_accessibility.h"
#include "ui/views/widget/widget.h"

namespace ahoi::sidebar {
namespace {

const char* TreeTransition(base::TimeDelta duration) {
  return duration < motion::kNormal ? "sidebar-tree-close" : "sidebar-tree";
}

}  // namespace

void SidebarTreeView::OnFolderExpansionChanging(const base::Uuid& node_id,
                                                bool expanded) {
  pending_folder_reveal_.reset();
  const auto* folder = GetMaterializedRowForTesting(node_id);
  const bool native_drag =
      std::ranges::any_of(materialized_rows_, [](const auto& entry) {
        return entry.second && entry.second->is_native_drag_in_progress();
      });
  if (folder && !folder->bounds().IsEmpty() && !native_drag &&
      CanAnimateRows()) {
    ConfigureRowMotion(/*closing=*/!expanded);
    pending_folder_reveal_ =
        FolderReveal{node_id, expanded, folder->bounds().bottom()};
  }
}

void SidebarTreeView::PrepareFolderExit(size_t first_row, size_t count) {
  const bool closing_folder =
      pending_folder_reveal_ && !pending_folder_reveal_->expanded;
  // Single rows that go away shrink where they are.
  if (!closing_folder && (pending_folder_reveal_ || count > kMaxGrowingRows ||
                          !CanAnimateRows())) {
    return;
  }
  // The splice has removed model rows but the last materialized indices still
  // describe them. Retain only this bounded visible set, never hidden children.
  for (const auto& [id, row] : materialized_rows_) {
    if (!row || exiting_rows_.contains(id) || row->row_index() < first_row ||
        row->row_index() - first_row >= count ||
        row->is_native_drag_in_progress() ||
        row->is_dragging_for_presentation()) {
      continue;
    }
    exiting_rows_.insert(id);
    row->SetExiting(true);
    row->set_drag_controller(nullptr);
    gfx::Rect target = row->bounds();
    if (closing_folder) {
      target.set_y(pending_folder_reveal_->origin_y);
    }
    target.set_height(0);
    row_bounds_animator_.AnimateViewTo(row, target);
  }
  for (const auto& group : materialized_split_clip_groups_) {
    if (std::ranges::all_of(group,
                            [this](const base::Uuid& id) {
                              return exiting_rows_.contains(id);
                            }) &&
        std::ranges::find(exiting_split_clip_groups_, group) ==
            exiting_split_clip_groups_.end()) {
      exiting_split_clip_groups_.push_back(group);
    }
  }
}

std::optional<int> SidebarTreeView::FolderEntryOrigin(size_t row_index) const {
  if (!pending_folder_reveal_ || !pending_folder_reveal_->expanded ||
      !pending_folder_reveal_->splice_ready) {
    return std::nullopt;
  }
  const auto& row = model().rows()[row_index];
  const tab_tree::TreeNode* node = model().GetNode(row.node_id);
  for (size_t level = 0; node && node->parent_id && level <= row.depth;
       ++level) {
    if (*node->parent_id == pending_folder_reveal_->folder_id) {
      return pending_folder_reveal_->origin_y;
    }
    node = model().GetNode(*node->parent_id);
  }
  return std::nullopt;
}

void SidebarTreeView::ScheduleExitedRowCleanup() {
  if (exiting_rows_.empty() || exited_row_cleanup_pending_) {
    return;
  }
  exited_row_cleanup_pending_ = true;
  base::SequencedTaskRunner::GetCurrentDefault()->PostTask(
      FROM_HERE, base::BindOnce(&SidebarTreeView::CleanupExitedRows,
                                weak_ptr_factory_.GetWeakPtr()));
}

void SidebarTreeView::CleanupExitedRows() {
  exited_row_cleanup_pending_ = false;
  const auto completed = exiting_rows_;
  for (const base::Uuid& id : completed) {
    auto* row = GetMaterializedRowForTesting(id);
    if (!row) {
      exiting_rows_.erase(id);
    } else if (!row_bounds_animator_.IsAnimating(row) &&
               !model().GetRowForNode(id).has_value()) {
      RecycleRow(id);
    }
  }
  std::erase_if(exiting_split_clip_groups_, [this](const auto& group) {
    return std::ranges::none_of(group, [this](const base::Uuid& id) {
      return exiting_rows_.contains(id);
    });
  });
}

void SidebarTreeView::HandleVisualLayoutChanged() {
  const int target_height = GetVisualRowsHeight(BuildVisualRows());
  row_bounds_animation_pending_ = target_height != last_visual_height_ &&
                                  CanAnimateRows();
  if (!pending_folder_reveal_) {
    ConfigureRowMotion(/*closing=*/false);
  }
  if (in_batch_update_) {
    if (!pending_animation_from_height_.has_value()) {
      pending_animation_from_height_ = last_visual_height_;
    }
  } else {
    StartPreferredHeightAnimation(last_visual_height_, target_height);
  }
  last_visual_height_ = target_height;
}

void SidebarTreeView::StartPreferredHeightAnimation(int from_height,
                                                    int to_height) {
  const int current_height =
      preferred_height_animation_active_ ? GetAnimatedHeight() : from_height;
  // Reset synchronously cancels an in-flight animation and clears active_ in
  // AnimationCanceled(). Establish the replacement state only afterwards, and
  // start at the displayed intermediate height rather than the previous target.
  preferred_height_animation_.Reset(0.0);
  preferred_height_animation_active_ = false;
  animated_height_from_ = current_height;
  animated_height_to_ = to_height;
  if (const auto hold = motion::HoldValue(); hold && CanAnimateRows()) {
    preferred_height_animation_.Reset(*hold);
    // Keep measuring the held height without scheduling animation ticks.
    preferred_height_animation_active_ = true;
    motion::RecordFrame(TreeTransition(preferred_height_animation_.GetSlideDuration()),
                        motion::Token::kNormal,
                        preferred_height_animation_.GetSlideDuration(), *hold);
    PreferredSizeChanged();
    InvalidateLayout();
    return;
  }
  if (animated_height_from_ == animated_height_to_ ||
      !CanAnimateRows()) {
    preferred_height_animation_.Reset(1.0);
    preferred_height_animation_active_ = false;
    PreferredSizeChanged();
    return;
  }
  preferred_height_animation_active_ = true;
  preferred_height_throughput_trace_.Start(
      GetWidget() ? GetWidget()->GetCompositor() : nullptr,
      TreeTransition(preferred_height_animation_.GetSlideDuration()),
      motion::Token::kNormal, preferred_height_animation_.GetSlideDuration());
  preferred_height_animation_.Show();
}

void SidebarTreeView::AnimationProgressed(const gfx::Animation* animation) {
  if (animation == &preferred_height_animation_) {
    motion::RecordFrame(TreeTransition(preferred_height_animation_.GetSlideDuration()),
                        motion::Token::kNormal,
                        preferred_height_animation_.GetSlideDuration(),
                        animation->GetCurrentValue());
    PreferredSizeChanged();
    InvalidateLayout();
  }
}

void SidebarTreeView::AnimationEnded(const gfx::Animation* animation) {
  if (animation == &preferred_height_animation_) {
    preferred_height_throughput_trace_.Stop();
    preferred_height_animation_active_ = false;
    PreferredSizeChanged();
    InvalidateLayout();
    MaybeScheduleSelectionReveal();
  }
}

void SidebarTreeView::AnimationCanceled(const gfx::Animation* animation) {
  AnimationEnded(animation);
}

void SidebarTreeView::OnBoundsAnimatorProgressed(views::BoundsAnimator*) {
  UpdateAnimatedSplitClips();
}

void SidebarTreeView::OnBoundsAnimatorDone(views::BoundsAnimator*) {
  UpdateAnimatedSplitClips();
  // Never remove children from inside BoundsAnimator's container iteration.
  ScheduleExitedRowCleanup();
  MaybeScheduleSelectionReveal();
}

void SidebarTreeView::UpdateAnimatedSplitClips() {
  // BoundsAnimator notifies after every row in its shared container has moved.
  // Use that same current geometry for the group bubble, never its end
  // position.
  const auto update_group = [this](const auto& group, bool exiting) {
    gfx::Rect group_bounds;
    for (const base::Uuid& id : group) {
      if (exiting && !exiting_rows_.contains(id)) {
        continue;
      }
      if (auto* row = GetMaterializedRowForTesting(id)) {
        group_bounds.Union(row->bounds());
      }
    }
    for (const base::Uuid& id : group) {
      if (exiting && !exiting_rows_.contains(id)) {
        continue;
      }
      if (auto* row = GetMaterializedRowForTesting(id)) {
        row->SetSplitGroupClipBounds(group_bounds);
      }
    }
  };
  for (const auto& group : materialized_split_clip_groups_) {
    update_group(group, false);
  }
  for (const auto& group : exiting_split_clip_groups_) {
    update_group(group, true);
  }
}

void SidebarTreeView::ConfigureRowMotion(bool closing) {
  // Retarget rows and the scroll extent on the same timeline.
  const auto curve = closing ? motion::kEaseIn : motion::kEaseOut;
  const auto direction = closing ? motion::Direction::kExit
                                 : motion::Direction::kEnter;
  const auto duration = motion::Resolve(motion::Token::kNormal, direction,
                                        /*reduced_motion=*/false);
  row_bounds_animator_.set_tween_type(curve);
  row_bounds_animator_.SetAnimationDuration(duration);
  preferred_height_animation_.SetTweenType(curve);
  preferred_height_animation_.SetSlideDuration(duration);
}

bool SidebarTreeView::CanAnimateRows() const {
  return !reduced_motion_ && gfx::Animation::ShouldRenderRichAnimation();
}

void SidebarTreeView::SetReducedMotion(bool reduced_motion) {
  if (reduced_motion_ == reduced_motion) {
    return;
  }
  reduced_motion_ = reduced_motion;
  if (reduced_motion_) {
    selection_slide_.Move(nullptr, nullptr, false);
    pending_folder_reveal_.reset();
    row_bounds_animation_pending_ = false;
    InvalidateLayout();
  }
}

void SidebarTreeView::PositionRow(SidebarTreeRowView* row,
                                  const gfx::Rect& target,
                                  bool animate,
                                  bool was_materialized,
                                  std::optional<int> entry_origin) {
  // A viewport change is layout, not a fold. BoundsAnimator interpolates
  // from its original rectangle even after SetTargetBounds. Rebase once at
  // the displayed height and y so a resize cannot replay the old width.
  bool moving = row_bounds_animator_.IsAnimating(row);
  const gfx::Rect current = row->bounds();
  if (was_materialized && (current.x() != target.x() ||
                           current.width() != target.width())) {
    if (moving) {
      row_bounds_animator_.StopAnimatingView(row);
      moving = false;
      animate = true;
    }
    row->SetBounds(target.x(), current.y(), target.width(), current.height());
  }
  if (moving) {
    if (row_bounds_animator_.GetTargetBounds(row) != target) {
      if (animate) {
        row_bounds_animator_.AnimateViewTo(row, target);
      } else {
        row_bounds_animator_.SetTargetBounds(row, target);
      }
    }
    return;
  }
  if (!animate || (!was_materialized && !entry_origin)) {
    row->SetBoundsRect(target);
    return;
  }
  if (!was_materialized) {
    row->SetBounds(target.x(), *entry_origin, target.width(), 0);
  }
  if (row->bounds() != target) {
    row_bounds_animator_.AnimateViewTo(row, target);
  }
}

}  // namespace ahoi::sidebar
