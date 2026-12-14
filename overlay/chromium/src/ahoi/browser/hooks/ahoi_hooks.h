// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#ifndef AHOI_BROWSER_HOOKS_AHOI_HOOKS_H_
#define AHOI_BROWSER_HOOKS_AHOI_HOOKS_H_

// Hook seams between Chromium-owned code and the Ahoi overlay (F3/P9, #70).
//
// A patched Chromium file calls one of the inline functions below instead of
// an overlay module. Each one reads a function pointer that
// `InstallBrowserHooks()` (browser_hooks_install.h) sets in the browser
// process. While a pointer is unset the function returns the value that keeps
// Chromium's own behaviour, so the Chromium side of a seam needs no Ahoi
// module to build or to run. The signatures live only here: a changed overlay
// signature is a compile error at the install site, not at every caller.
//
// The pointers live in the `//ahoi/browser/hooks` component so a component
// build has exactly one copy of each.

#include <optional>
#include <string>

#include "base/component_export.h"

class BrowserWindowInterface;

namespace content {
class WebContents;
}  // namespace content

namespace tabs {
class TabInterface;
}  // namespace tabs

namespace ui {
class Accelerator;
}  // namespace ui

namespace ahoi::hooks {

using IsUboClassicEnabledHook = bool (*)();
using IsCurrentTabInActiveWorkspaceForNavigationHook =
    std::optional<bool> (*)(BrowserWindowInterface* browser,
                            content::WebContents* contents);
using IsAhoiShortcutKeyHook = bool (*)(BrowserWindowInterface* browser,
                                       const ui::Accelerator& accelerator);
using TabToActivateAfterClosingHook =
    tabs::TabInterface* (*)(tabs::TabInterface* closing);
using AllowsBackToOpenerHook = bool (*)(content::WebContents* contents);
using BackToOpenerLabelHook =
    std::u16string (*)(const std::u16string& opener_title);

COMPONENT_EXPORT(AHOI_HOOKS)
extern IsUboClassicEnabledHook g_ahoi_is_ubo_classic_enabled;
COMPONENT_EXPORT(AHOI_HOOKS)
extern IsCurrentTabInActiveWorkspaceForNavigationHook
    g_ahoi_is_current_tab_in_active_workspace_for_navigation;
COMPONENT_EXPORT(AHOI_HOOKS)
extern IsAhoiShortcutKeyHook g_ahoi_is_ahoi_shortcut_key;
COMPONENT_EXPORT(AHOI_HOOKS)
extern TabToActivateAfterClosingHook g_ahoi_tab_to_activate_after_closing;
COMPONENT_EXPORT(AHOI_HOOKS)
extern AllowsBackToOpenerHook g_ahoi_allows_back_to_opener;
COMPONENT_EXPORT(AHOI_HOOKS)
extern BackToOpenerLabelHook g_ahoi_back_to_opener_label;

// Whether uBlock Origin Classic is offered (`0014`). Unset: false, so the
// browser shows no uBO entry, as Chromium does.
inline bool IsUboClassicEnabled() {
  return g_ahoi_is_ubo_classic_enabled && g_ahoi_is_ubo_classic_enabled();
}

// Whether `contents` belongs to the browser's active Ahoi workspace (`0097`).
// Unset: std::nullopt ("no workspace information"), so callers keep the
// native active tab, as Chromium does.
inline std::optional<bool> IsCurrentTabInActiveWorkspaceForNavigation(
    BrowserWindowInterface* browser,
    content::WebContents* contents) {
  if (!g_ahoi_is_current_tab_in_active_workspace_for_navigation) {
    return std::nullopt;
  }
  return g_ahoi_is_current_tab_in_active_workspace_for_navigation(browser,
                                                                  contents);
}

// Whether `accelerator` is the user's current key for a rebindable command of
// Ahoi's shortcut catalog in `browser`'s Profile (`0261`, #100). The macOS key
// dispatch then lets the views focus manager, where BrowserView resolves the
// catalog first, see a key that Chromium would otherwise take for a shortcut
// that is not in the main menu (⌥⌘←/→: previous/next tab). Unset: false, so
// Chromium keeps the key, as it does upstream.
inline bool IsAhoiShortcutKey(BrowserWindowInterface* browser,
                              const ui::Accelerator& accelerator) {
  return g_ahoi_is_ahoi_shortcut_key &&
         g_ahoi_is_ahoi_shortcut_key(browser, accelerator);
}

// The tab TabStripModel activates when its active tab `closing` closes
// (`0280`, #117 K4): the tab used before it in its Workspace. Unset or null:
// Chromium's own choice (opened-by, opener, neighbour).
inline tabs::TabInterface* TabToActivateAfterClosing(
    tabs::TabInterface* closing) {
  return g_ahoi_tab_to_activate_after_closing
             ? g_ahoi_tab_to_activate_after_closing(closing)
             : nullptr;
}

// Whether Back on the first page of `contents` may close it and return to its
// opener (`0280`, #117 K2/K3). Unset: true, Chromium's back-to-opener rule.
inline bool AllowsBackToOpener(content::WebContents* contents) {
  return !g_ahoi_allows_back_to_opener ||
         g_ahoi_allows_back_to_opener(contents);
}

// "Close and go back to “title”" in Ahoi's language, for the Back button's
// tooltip and the back menu (`0280`, #117 K2). Unset: empty, Chromium's own
// string.
inline std::u16string BackToOpenerLabel(const std::u16string& opener_title) {
  return g_ahoi_back_to_opener_label ? g_ahoi_back_to_opener_label(opener_title)
                                     : std::u16string();
}

}  // namespace ahoi::hooks

#endif  // AHOI_BROWSER_HOOKS_AHOI_HOOKS_H_
