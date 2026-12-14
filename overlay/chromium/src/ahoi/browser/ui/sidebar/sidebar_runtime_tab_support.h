// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#ifndef AHOI_BROWSER_UI_SIDEBAR_SIDEBAR_RUNTIME_TAB_SUPPORT_H_
#define AHOI_BROWSER_UI_SIDEBAR_SIDEBAR_RUNTIME_TAB_SUPPORT_H_

#include <string>

namespace tabs {
class TabInterface;
}

namespace gfx {
class Canvas;
class Rect;
}

namespace views {
class View;
}

namespace ahoi::sidebar::internal {

bool IsNewTabPage(tabs::TabInterface* tab);
std::u16string StableTabTitle(tabs::TabInterface* tab);
void SetOpenTabAccessibility(views::View* row,
                            const std::u16string& title,
                            bool sleeping,
                            const std::u16string& status_text);

// Typed bridge into the private runtime-row implementation. The public tree
// traversal lives in the support translation unit and never assumes that a
// composite split child is itself a row.
void ClearOpenTabRowDropTargetPresentationForView(views::View* view);

// The crescent shown for a sleeping (discarded) tab in its status slot.
void PaintSleepingTabStatus(gfx::Canvas* canvas,
                            const views::View& row,
                            const gfx::Rect& status_bounds);

// The unread count of a page ("3", "99+") as a pill in the row's status
// slot. A wide count tightens its padding to stay in the slot and otherwise
// grows towards the title, never past the row's end.
void PaintUnreadTabBadge(gfx::Canvas* canvas,
                         const views::View& row,
                         const gfx::Rect& status_bounds,
                         const std::u16string& text);

// Keyboard and reveal focus of an open tab row, visible like the favorite
// tile's ring: the rounded row surface, or the flat cell of a split segment.
void PaintOpenTabFocusOutline(gfx::Canvas* canvas,
                              const views::View& row,
                              bool split_segment);

}  // namespace ahoi::sidebar::internal

#endif  // AHOI_BROWSER_UI_SIDEBAR_SIDEBAR_RUNTIME_TAB_SUPPORT_H_
