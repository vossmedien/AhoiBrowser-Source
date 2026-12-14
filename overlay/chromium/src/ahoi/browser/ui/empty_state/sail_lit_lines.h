// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#ifndef AHOI_BROWSER_UI_EMPTY_STATE_SAIL_LIT_LINES_H_
#define AHOI_BROWSER_UI_EMPTY_STATE_SAIL_LIT_LINES_H_

#include "ahoi/browser/ui/empty_state/sail_scene_geometry.h"
#include "third_party/skia/include/core/SkBitmap.h"
#include "ui/gfx/geometry/rect.h"
#include "ui/gfx/image/image_skia.h"

namespace ahoi::empty_state {

gfx::ImageSkia CreateLitLines(const SkBitmap& drawing,
                              sail::Rgb lit,
                              gfx::Rect* region);

}  // namespace ahoi::empty_state

#endif  // AHOI_BROWSER_UI_EMPTY_STATE_SAIL_LIT_LINES_H_
