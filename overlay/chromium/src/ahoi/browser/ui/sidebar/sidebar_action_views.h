// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#ifndef AHOI_BROWSER_UI_SIDEBAR_SIDEBAR_ACTION_VIEWS_H_
#define AHOI_BROWSER_UI_SIDEBAR_SIDEBAR_ACTION_VIEWS_H_

#include <cstdint>
#include <memory>
#include <optional>
#include <string>

#include "ui/views/controls/button/button.h"

class PrefService;

namespace gfx {
struct VectorIcon;
}

namespace views {
class View;
}

namespace ahoi::sidebar {

// Small, reusable sidebar controls. Concrete View types stay private to keep
// BrowserSidebarHostView coupled only to native Views primitives.
std::unique_ptr<views::View> CreatePageFallbackIconView(bool active,
                                                        bool new_tab);
void SetPageFallbackIconActive(views::View* view, bool active);
std::unique_ptr<views::View> CreateTabCloseIconView(bool active);
void SetTabCloseIconActive(views::View* view, bool active);

std::unique_ptr<views::Button> CreateWorkspaceSelectorButton(
    views::Button::PressedCallback callback);
void SetWorkspaceSelectorPresentation(views::Button* button,
                                      const std::u16string& name,
                                      const std::u16string& icon,
                                      std::optional<uint32_t> accent_argb);
// Reuses the selector geometry for private identity without workspace/edit
// semantics. Its callback can expose only the private window's native actions.
void SetWorkspaceSelectorPrivatePresentation(views::Button* button,
                                             const std::u16string& name);
// Width of the selector with the active workspace name unelided.
int GetWorkspaceSelectorPreferredWidth(const views::Button* button);
// Applied by the header layout: shows the full name as a tooltip while elided.
void SetWorkspaceSelectorFit(views::Button* button, bool name_elided);

std::unique_ptr<views::View> CreateSidebarActionButton(
    views::Button::PressedCallback callback,
    const gfx::VectorIcon& icon,
    std::u16string accessible_name);

// Compact header control used for persistent sidebar presentation actions.
// It shares the footer's focus, hover, theme and accessibility behavior while
// fitting beside the workspace selector.
std::unique_ptr<views::View> CreateSidebarHeaderActionButton(
    views::Button::PressedCallback callback,
    const gfx::VectorIcon& icon,
    std::u16string accessible_name);
void SetSidebarHeaderActionToggleState(views::View* button, bool checked);

// Compact separator between saved/remote tabs and temporary local tabs. The
// complete row owns one shared density-aware geometry contract, avoiding
// stacked host and button insets around the subtle clear action. Without a
// section name it paints a tapered translucent 1px hairline; the clear action
// stays quiet at rest, shows a subtle rounded pill on hover, and carries an
// icon plus `action_tooltip` (#114), or its name as tooltip when empty.
std::unique_ptr<views::View> CreateSidebarSectionDivider(
    views::Button::PressedCallback callback,
    std::u16string action_name,
    std::u16string section_name = {},
    std::u16string action_tooltip = {});
std::unique_ptr<views::View> CreateSidebarSectionLabel(std::u16string name);
// "+ Neuer Tab" row above the temporary tabs. It shares the temporary rows'
// geometry (row height, 16dp icon at x=12, hover surface) without being a tab.
std::unique_ptr<views::View> CreateSidebarNewTabRow(
    views::Button::PressedCallback callback,
    std::u16string name,
    PrefService* prefs = nullptr);

std::unique_ptr<views::View> CreateSidebarSplitActionCell(
    views::Button::PressedCallback top_callback,
    const gfx::VectorIcon& top_icon,
    std::u16string top_name,
    views::Button::PressedCallback bottom_callback,
    const gfx::VectorIcon& bottom_icon,
    std::u16string bottom_name);

std::unique_ptr<views::Button> CreateGroupColorSwatchButton(
    views::Button::PressedCallback callback,
    std::optional<uint32_t> color,
    std::u16string accessible_name);
void SetGroupColorSwatchSelected(views::Button* button, bool selected);

}  // namespace ahoi::sidebar

#endif  // AHOI_BROWSER_UI_SIDEBAR_SIDEBAR_ACTION_VIEWS_H_
