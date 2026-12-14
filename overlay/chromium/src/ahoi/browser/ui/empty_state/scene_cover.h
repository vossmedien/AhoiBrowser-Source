// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#ifndef AHOI_BROWSER_UI_EMPTY_STATE_SCENE_COVER_H_
#define AHOI_BROWSER_UI_EMPTY_STATE_SCENE_COVER_H_

#include <vector>

#include "base/callback_list.h"
#include "base/functional/callback_forward.h"
#include "ui/gfx/geometry/rect.h"

namespace views {
class View;
class Widget;
}  // namespace views

namespace ahoi::empty_state {

// The moving sail scene of the empty state is a native layer above
// everything Views draws in the window (macOS). Views that float over the
// content card (the revealed or floating sidebar card, the navigation row,
// the domain pill, the edge hint, the window level badge) therefore announce
// themselves here once they are in their widget. While such a view is
// drawn, its laid out bounds are left out of the scene, so Views shows it
// there over the still image; the scene keeps moving around it.
void AddSceneCover(views::View* view);

// The parts of `bounds` (in the widget's root view) that drawn covers take.
// The rects may overlap.
std::vector<gfx::Rect> GetSceneCutouts(const views::Widget* widget,
                                       const gfx::Rect& bounds);

// Runs `changed` whenever a cover of `widget` appears, moves or goes away.
base::CallbackListSubscription SubscribeToSceneCovers(
    views::Widget* widget,
    base::RepeatingClosure changed);

// `view`'s laid out bounds in its root view, without layer transforms: a
// card that slides in is left out from the start of its animation.
gfx::Rect GetLayoutBoundsInRoot(const views::View* view);

}  // namespace ahoi::empty_state

#endif  // AHOI_BROWSER_UI_EMPTY_STATE_SCENE_COVER_H_
