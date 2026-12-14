// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#include "ahoi/browser/hooks/browser_hooks_install.h"

#include "ahoi/browser/extensions/ubo_product_config.h"
#include "ahoi/browser/hooks/ahoi_hooks.h"
#include "build/build_config.h"

#if !BUILDFLAG(IS_ANDROID)
#include "ahoi/browser/session/session_restore_integration.h"
#endif

#if BUILDFLAG(IS_MAC)
#include <optional>
#include <string>

#include "ahoi/browser/navigation/keyboard_shortcuts.h"
#include "chrome/browser/profiles/profile.h"
#include "chrome/browser/ui/browser_window/public/browser_window_interface.h"
#include "ui/base/accelerators/accelerator.h"
#endif

namespace ahoi::hooks {

#if BUILDFLAG(IS_MAC)
namespace {

// The same lookup BrowserView's ShortcutRegistration::CommandFor() makes, read
// from the Profile's prefs so the key dispatch needs no view.
bool IsAhoiShortcutKeyImpl(BrowserWindowInterface* browser,
                           const ui::Accelerator& accelerator) {
  if (!browser || !browser->GetProfile() ||
      ahoi::shortcuts::IsRecordingActive()) {
    return false;
  }
  const std::optional<std::string> id = ahoi::shortcuts::CommandForAccelerator(
      ahoi::shortcuts::ReadOverrides(*browser->GetProfile()->GetPrefs()),
      accelerator);
  const ahoi::shortcuts::ShortcutCommand* command =
      id ? ahoi::shortcuts::FindCommand(*id) : nullptr;
  return command && command->rebindable;
}

}  // namespace
#endif

void InstallBrowserHooks() {
  g_ahoi_is_ubo_classic_enabled = &ahoi::extensions::IsUboClassicEnabled;
#if !BUILDFLAG(IS_ANDROID)
  g_ahoi_is_current_tab_in_active_workspace_for_navigation =
      &ahoi::session::IsCurrentTabInActiveWorkspaceForNavigation;
  g_ahoi_tab_to_activate_after_closing =
      &ahoi::session::GetTabToActivateAfterClosing;
  g_ahoi_allows_back_to_opener = &ahoi::session::AllowsBackToOpener;
#endif
#if BUILDFLAG(IS_MAC)
  g_ahoi_is_ahoi_shortcut_key = &IsAhoiShortcutKeyImpl;
  g_ahoi_back_to_opener_label = &ahoi::shortcuts::CloseAndReturnToLabel;
#endif
}

}  // namespace ahoi::hooks
