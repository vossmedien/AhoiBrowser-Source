// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#include "ahoi/browser/ui/appearance/space_theme_draft.h"

#include <algorithm>
#include <utility>

namespace ahoi::appearance {

SpaceThemeDraft::SpaceThemeDraft(const std::optional<themes::SpaceTheme>& theme,
                                 std::optional<uint32_t> accent_argb) {
  if (const std::optional<themes::SpaceTheme> stored =
          themes::StoredSpaceTheme(theme, accent_argb)) {
    colors_ = stored->stops;
    grain_percent_ = stored->grain_percent;
  } else if (accent_argb.has_value()) {
    colors_ = themes::SpaceThemeFromAccent(*accent_argb).stops;
  }
}

SpaceThemeDraft::SpaceThemeDraft(const SpaceThemeDraft&) = default;
SpaceThemeDraft& SpaceThemeDraft::operator=(const SpaceThemeDraft&) = default;
SpaceThemeDraft::~SpaceThemeDraft() = default;

bool SpaceThemeDraft::CanAddColor() const {
  return !colors_.empty() && colors_.size() < themes::kMaxSpaceThemeStops;
}

void SpaceThemeDraft::SelectSlot(size_t slot) {
  if (slot < colors_.size()) {
    active_slot_ = slot;
  }
}

void SpaceThemeDraft::Pick(std::optional<SkColor> color) {
  if (!color.has_value()) {
    if (active_slot_ == 0) {
      colors_.clear();
      grain_percent_ = 0;
    } else if (active_slot_ < colors_.size()) {
      colors_.erase(colors_.begin() + active_slot_);
      active_slot_ = std::min(active_slot_, colors_.size() - 1);
    }
    return;
  }
  const SkColor opaque = SkColorSetA(*color, SK_AlphaOPAQUE);
  if (colors_.empty()) {
    colors_.push_back(opaque);
    active_slot_ = 0;
    return;
  }
  colors_[active_slot_] = opaque;
}

void SpaceThemeDraft::AddColor(SkColor color) {
  if (!CanAddColor()) {
    return;
  }
  colors_.push_back(SkColorSetA(color, SK_AlphaOPAQUE));
  active_slot_ = colors_.size() - 1;
}

void SpaceThemeDraft::SetGrainPercent(int grain_percent) {
  grain_percent_ =
      std::clamp(grain_percent, 0, themes::kMaxSpaceThemeGrainPercent);
}

std::optional<themes::SpaceTheme> SpaceThemeDraft::ToTheme() const {
  // Grain is kept with one colour too, as StoredSpaceTheme keeps it, so
  // editing only the name never drops a stored theme.
  return themes::NormalizeSpaceTheme(
      themes::SpaceTheme(colors_, grain_percent_));
}

std::optional<uint32_t> SpaceThemeDraft::AccentArgb() const {
  return themes::EffectiveAccentArgb(ToTheme(), std::nullopt);
}

}  // namespace ahoi::appearance
