// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#ifndef AHOI_BROWSER_UI_APPEARANCE_SPACE_THEME_DRAFT_H_
#define AHOI_BROWSER_UI_APPEARANCE_SPACE_THEME_DRAFT_H_

#include <cstddef>
#include <cstdint>
#include <optional>
#include <vector>

#include "ahoi/browser/themes/space_theme.h"
#include "third_party/skia/include/core/SkColor.h"

namespace ahoi::appearance {

// The colours a Workspace dialog edits (V8, #39): up to three colour slots,
// one of them active, and the grain. Colour 1 is the Space's accent; from two
// colours on the sidebar shows a gradient. Free of views so the dialog's
// rules are unit-tested on their own.
class SpaceThemeDraft {
 public:
  // Starts from the Workspace's stored theme, or from its accent alone.
  SpaceThemeDraft(const std::optional<themes::SpaceTheme>& theme,
                  std::optional<uint32_t> accent_argb);
  SpaceThemeDraft(const SpaceThemeDraft&);
  SpaceThemeDraft& operator=(const SpaceThemeDraft&);
  ~SpaceThemeDraft();

  const std::vector<SkColor>& colors() const { return colors_; }
  size_t active_slot() const { return active_slot_; }
  int grain_percent() const { return grain_percent_; }
  // A further colour may be added once there is a first one.
  bool CanAddColor() const;

  // Makes `slot` the one the palette edits; out-of-range slots are ignored.
  void SelectSlot(size_t slot);
  // Puts `color` into the active slot (the first one when there is none).
  // `std::nullopt` ("no colour") removes the active slot; on the first slot
  // that clears every colour, because there is no gradient without accent.
  void Pick(std::optional<SkColor> color);
  // Appends `color` as a new slot and makes it active.
  void AddColor(SkColor color);
  void SetGrainPercent(int grain_percent);

  // The theme to store, or none without any colour. Grain is kept while the
  // draft has a single colour, but stored only with a gradient.
  std::optional<themes::SpaceTheme> ToTheme() const;
  // The accent written next to it: the first colour, or none.
  std::optional<uint32_t> AccentArgb() const;

 private:
  std::vector<SkColor> colors_;
  size_t active_slot_ = 0;
  int grain_percent_ = 0;
};

}  // namespace ahoi::appearance

#endif  // AHOI_BROWSER_UI_APPEARANCE_SPACE_THEME_DRAFT_H_
