// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#include "ahoi/browser/hooks/ahoi_hooks.h"

namespace ahoi::hooks {

// Constant-initialized: no static initializer, unset until installed.
IsUboClassicEnabledHook g_ahoi_is_ubo_classic_enabled = nullptr;
IsCurrentTabInActiveWorkspaceForNavigationHook
    g_ahoi_is_current_tab_in_active_workspace_for_navigation = nullptr;
IsAhoiShortcutKeyHook g_ahoi_is_ahoi_shortcut_key = nullptr;
TabToActivateAfterClosingHook g_ahoi_tab_to_activate_after_closing = nullptr;
AllowsBackToOpenerHook g_ahoi_allows_back_to_opener = nullptr;
BackToOpenerLabelHook g_ahoi_back_to_opener_label = nullptr;

}  // namespace ahoi::hooks
