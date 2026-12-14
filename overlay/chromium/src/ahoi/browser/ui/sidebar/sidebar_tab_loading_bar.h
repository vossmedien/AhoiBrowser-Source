// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#ifndef AHOI_BROWSER_UI_SIDEBAR_SIDEBAR_TAB_LOADING_BAR_H_
#define AHOI_BROWSER_UI_SIDEBAR_SIDEBAR_TAB_LOADING_BAR_H_

#include <memory>
#include <string>
#include <string_view>

namespace gfx {
class Rect;
}

namespace views {
class ProgressBar;
}

namespace ahoi::sidebar {

// P403: a thin accent bar along the bottom of a tab row while its page loads.
// It moves indeterminately and stands still when the system asks for reduced
// motion; it never takes pointer events.
std::unique_ptr<views::ProgressBar> CreateSidebarTabLoadingBar();
void UpdateSidebarTabLoadingBar(views::ProgressBar* bar,
                                bool loading,
                                const gfx::Rect& row_bounds);

// Tab-list texts in the browser's language, like the shortcut catalog.
std::u16string SidebarTabListText(std::u16string_view german,
                                  std::u16string_view english);

}  // namespace ahoi::sidebar

#endif  // AHOI_BROWSER_UI_SIDEBAR_SIDEBAR_TAB_LOADING_BAR_H_
