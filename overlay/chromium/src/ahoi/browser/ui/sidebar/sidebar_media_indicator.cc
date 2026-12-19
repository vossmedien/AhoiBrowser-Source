// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#include "ahoi/browser/ui/sidebar/sidebar_media_indicator.h"

#include <algorithm>

#include "ahoi/browser/ui/visual_style.h"
#include "components/vector_icons/vector_icons.h"
#include "ui/gfx/geometry/rect.h"

namespace ahoi::sidebar {

ui::ImageModel GetSidebarMediaIndicator(
    std::optional<tabs::TabAlert> alert_state) {
  if (!alert_state.has_value()) {
    return ui::ImageModel();
  }

  const gfx::VectorIcon* icon = nullptr;
  ui::ColorId color = visual_style::kMutedText;
  switch (*alert_state) {
    case tabs::TabAlert::kAudioPlaying:
      icon = &vector_icons::kVolumeUpIcon;
      break;
    case tabs::TabAlert::kAudioMuting:
      icon = &vector_icons::kVolumeOffIcon;
      break;
    case tabs::TabAlert::kPipPlaying:
      icon = &vector_icons::kPictureInPictureIcon;
      break;
    case tabs::TabAlert::kMediaRecording:
      icon = &vector_icons::kRadioButtonCheckedIcon;
      color = ui::kColorSysError;
      break;
    case tabs::TabAlert::kAudioRecording:
      icon = &vector_icons::kMicIcon;
      color = ui::kColorSysError;
      break;
    case tabs::TabAlert::kVideoRecording:
      icon = &vector_icons::kVideocamIcon;
      color = ui::kColorSysError;
      break;
    case tabs::TabAlert::kTabCapturing:
      icon = &vector_icons::kCaptureIcon;
      color = visual_style::kAccent;
      break;
    case tabs::TabAlert::kDesktopCapturing:
      icon = &vector_icons::kScreenShareIcon;
      color = ui::kColorSysError;
      break;
    default:
      return ui::ImageModel();
  }
  return ui::ImageModel::FromVectorIcon(*icon, color, 16);
}

std::optional<tabs::TabAlert> GetSidebarMediaAlertForSession(
    bool playing,
    bool muted,
    bool picture_in_picture,
    bool relevant) {
  if (picture_in_picture) {
    return tabs::TabAlert::kPipPlaying;
  }
  if (muted && relevant) {
    return tabs::TabAlert::kAudioMuting;
  }
  if (playing) {
    return tabs::TabAlert::kAudioPlaying;
  }
  return std::nullopt;
}

SidebarTabTrailingLayout GetSidebarTabTrailingLayout(int width,
                                                     int height,
                                                     bool has_media_indicator,
                                                     bool overlay_hover_action) {
  constexpr int kTitleStart = 40;
  constexpr int kTrailingRightInset = visual_style::kSidebarTabStatusInset;
  constexpr int kSlotWidth = 24;
  constexpr int kSlotGap = 2;
  constexpr int kTitleTrailingGap = 7;
  const gfx::Rect row_bounds(0, 0, std::max(0, width), std::max(0, height));
  const int action_height = std::min(std::max(0, height),
                                     std::max(32, height - 4));
  // Tight split panes reserve separate hit areas for activation, audio and
  // close. Reduce the outside margin and gap before shrinking the slots.
  const int slots = has_media_indicator ? 2 : 1;
  const int slot = std::min(kSlotWidth, row_bounds.width() / (slots + 1));
  const int extra = row_bounds.width() - slots * slot;
  const int gap = has_media_indicator ? std::clamp(extra - 24, 0, kSlotGap) : 0;
  const int inset = std::clamp(extra - gap - 32, 0, kTrailingRightInset);
  const gfx::Rect hover_action(row_bounds.width() - inset - slot,
                               (row_bounds.height() - action_height) / 2,
                               slot, action_height);
  gfx::Rect media_indicator;
  if (has_media_indicator) {
    media_indicator = gfx::Rect(hover_action.x() - gap - slot, 2, slot,
                                std::max(0, height - 4));
    media_indicator.Intersect(row_bounds);
  }
  const int title_end =
      overlay_hover_action && !has_media_indicator
          ? std::max(0, width - kTrailingRightInset)
          : (has_media_indicator ? media_indicator.x() : hover_action.x()) -
                kTitleTrailingGap;
  gfx::Rect title(kTitleStart, 0, std::max(0, title_end - kTitleStart), height);
  title.Intersect(row_bounds);
  return {.title = title,
          .media_indicator = media_indicator,
          .hover_action = hover_action};
}

}  // namespace ahoi::sidebar
