// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#ifndef AHOI_BROWSER_UI_APPEARANCE_SIDEBAR_PAGE_TINT_H_
#define AHOI_BROWSER_UI_APPEARANCE_SIDEBAR_PAGE_TINT_H_

#include <cstddef>
#include <cstdint>
#include <optional>
#include <vector>

#include "third_party/skia/include/core/SkColor.h"

class SkBitmap;

namespace ahoi::appearance {

// Returns true when `color` satisfies the alpha, saturation, lightness and
// background-separation criteria to drive the sidebar page tint directly.
bool IsUsefulSidebarPageBrandColor(
    SkColor color,
    const std::optional<SkColor>& sidebar_background_color = std::nullopt);

// Extracts a representative color from a favicon that is already available in
// memory. Work is bounded by downsampling before color analysis.
std::optional<SkColor> ExtractSidebarPageColorFromFavicon(
    const SkBitmap& favicon);

// Bounded per-host LRU cache over ExtractSidebarPageColorFromFavicon(), keyed
// by SkBitmap's generation ID and sub-rect geometry so repeated tab switches
// and OnTabChangedAt notifications do not rerun RESIZE_GOOD + KMeans on an
// unchanged favicon bitmap.
class SidebarFaviconColorCache final {
 public:
  static constexpr size_t kMaxEntries = 64;

  SidebarFaviconColorCache();
  SidebarFaviconColorCache(const SidebarFaviconColorCache&) = delete;
  SidebarFaviconColorCache& operator=(const SidebarFaviconColorCache&) = delete;
  ~SidebarFaviconColorCache();

  std::optional<SkColor> Extract(const SkBitmap& favicon);
  void Clear();

  size_t cache_hits_for_testing() const { return cache_hits_; }
  size_t computations_for_testing() const { return computations_; }
  size_t size_for_testing() const { return entries_.size(); }

 private:
  struct CacheKey {
    uint32_t generation_id = 0;
    int width = 0;
    int height = 0;
    int origin_x = 0;
    int origin_y = 0;

    bool operator==(const CacheKey&) const = default;
  };

  struct CacheEntry {
    CacheKey key;
    std::optional<SkColor> color;
  };

  std::vector<CacheEntry> entries_;
  size_t cache_hits_ = 0;
  size_t computations_ = 0;
};

// Resolves a deliberately subtle overlay from the active page's useful brand
// color. A neutral declared theme color does not prevent an already-loaded
// favicon from supplying the color. When the semantic sidebar background is
// available, the overlay alpha is bounded and adapted to remain perceptible
// without reducing the semantic foreground below normal text contrast. Under
// Reduce Transparency the same resolved blend is returned as an opaque color;
// high-contrast mode and the user toggle always win.
std::optional<SkColor> ResolveSidebarPageTint(
    bool enabled,
    bool high_contrast,
    std::optional<SkColor> page_theme_color,
    std::optional<SkColor> favicon_color = std::nullopt,
    std::optional<SkColor> sidebar_background_color = std::nullopt,
    std::optional<SkColor> sidebar_foreground_color = std::nullopt,
    bool reduce_transparency = false,
    std::optional<SkColor> sidebar_muted_foreground_color = std::nullopt);

}  // namespace ahoi::appearance

#endif  // AHOI_BROWSER_UI_APPEARANCE_SIDEBAR_PAGE_TINT_H_
