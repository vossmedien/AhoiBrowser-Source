// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#ifndef AHOI_BROWSER_UI_SHELL_WINDOW_LEVEL_BADGE_H_
#define AHOI_BROWSER_UI_SHELL_WINDOW_LEVEL_BADGE_H_

#include <memory>
#include <string>

namespace gfx {
class Rect;
}
namespace views {
class View;
}

namespace ahoi::window_level {

// The visible mark of a window kept in front (issue #81 criterion 1): a small
// pill "Im Vordergrund" at the top right of the content card. It shows only
// while its own widget floats and follows every change made through
// window_level.h. It takes no events, so it never blocks the page below; the
// Window menu item releases the window. It does not depend on the floating
// navigation, so it stays visible while that is hidden.
std::unique_ptr<views::View> CreateWindowLevelBadge();

// Where the badge sits inside `content_card_bounds` (same coordinates).
gfx::Rect WindowLevelBadgeBounds(const gfx::Rect& content_card_bounds,
                                 const views::View& badge);

// Label and accessible name in the browser's language (German or English).
std::u16string WindowLevelBadgeLabel(bool german);
std::u16string WindowLevelBadgeTooltip(bool german);

}  // namespace ahoi::window_level

#endif  // AHOI_BROWSER_UI_SHELL_WINDOW_LEVEL_BADGE_H_
