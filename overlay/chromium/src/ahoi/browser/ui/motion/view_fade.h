// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#ifndef AHOI_BROWSER_UI_MOTION_VIEW_FADE_H_
#define AHOI_BROWSER_UI_MOTION_VIEW_FADE_H_

namespace views {
class View;
}

namespace ahoi::motion {

// Crossfades of a view that paints to its own layer. Both start from what is
// on screen, so a change of direction never jumps. Reduced motion keeps the
// crossfade and drops the change of size.

// Shows `view` at once, so it takes part in layout and input from the first
// frame, and fades it in. `start_scale` below 1 lets it grow a little.
void FadeIn(views::View* view, float start_scale = 1.0f);

// Fades `view` out and hides it at the end. A FadeIn() meanwhile keeps it.
void FadeOut(views::View* view);

}  // namespace ahoi::motion

#endif  // AHOI_BROWSER_UI_MOTION_VIEW_FADE_H_
