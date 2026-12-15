// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#include "ahoi/browser/navigation/open_link_in_workspace_menu.h"

#include <optional>
#include <utility>

#include "ahoi/browser/menus/menu_icons.h"
#include "ahoi/browser/navigation/link_routing.h"
#include "ahoi/browser/navigation/link_routing_dispatch.h"
#include "ahoi/browser/session/isolated_workspace_directory.h"
#include "ahoi/browser/session/session_bridge.h"
#include "ahoi/browser/session/session_bridge_factory.h"
#include "base/i18n/icubridge/default_icu_locale.h"
#include "base/memory/ptr_util.h"
#include "base/uuid.h"
#include "chrome/browser/profiles/profile.h"
#include "chrome/browser/ui/browser_window/public/browser_window_interface.h"
#include "components/tabs/public/tab_interface.h"
#include "content/public/browser/web_contents.h"

namespace ahoi::navigation {

// static
std::unique_ptr<OpenLinkInWorkspaceMenu> OpenLinkInWorkspaceMenu::Create(
    content::WebContents* source,
    const GURL& url) {
  if (!source || !IsRoutableUrl(url)) {
    return nullptr;
  }
  Profile* profile = Profile::FromBrowserContext(source->GetBrowserContext());
  Profile* main_profile = session::GetLoadedMainProfile();
  if (!profile || profile->IsOffTheRecord() || !main_profile) {
    return nullptr;
  }
  // The page's own Workspace is the active one of its window.
  BrowserWindowInterface* window = nullptr;
  std::optional<base::Uuid> source_workspace;
  if (SessionBridge* bridge = SessionBridgeFactory::GetForProfile(profile)) {
    if (tabs::TabInterface* tab = bridge->FindTabByWebContents(source)) {
      window = tab->GetBrowserWindowInterface();
    }
    if (window) {
      source_workspace = bridge->GetActiveWorkspaceForWindow(window);
    }
  }
  std::vector<LinkWorkspaceCandidate> targets = LinkWorkspaceMenuTargets(
      CollectLinkWorkspaceCandidates(main_profile), source_workspace);
  if (targets.empty()) {
    return nullptr;
  }
  return base::WrapUnique(new OpenLinkInWorkspaceMenu(
      url, std::move(targets),
      window ? window->GetWeakPtr() : base::WeakPtr<BrowserWindowInterface>(),
      base::i18n::GetDefaultIcuLocale().language_subtag() == "de"));
}

OpenLinkInWorkspaceMenu::OpenLinkInWorkspaceMenu(
    GURL url,
    std::vector<LinkWorkspaceCandidate> targets,
    base::WeakPtr<BrowserWindowInterface> source,
    bool german)
    : url_(std::move(url)),
      targets_(std::move(targets)),
      source_(std::move(source)),
      german_(german) {
  // #110: each Workspace carries its colour and emoji, as in every other
  // Workspace list; the menu has no colour provider of its own.
  constexpr SkColor kNeutralMark = SkColorSetRGB(0x8a, 0x8f, 0x99);
  for (size_t index = 0; index < targets_.size(); ++index) {
    const LinkWorkspaceCandidate& target = targets_[index];
    model_.AddItemWithIcon(
        kOpenLinkInWorkspaceFirstCommandId + static_cast<int>(index),
        LinkWorkspaceMenuLabel(target, german_),
        menus::WorkspaceMenuIcon(target.accent_argb, target.icon, target.name,
                                 kNeutralMark));
  }
}

OpenLinkInWorkspaceMenu::~OpenLinkInWorkspaceMenu() = default;

std::u16string OpenLinkInWorkspaceMenu::label() const {
  return OpenLinkInWorkspaceSubmenuLabel(german_);
}

void OpenLinkInWorkspaceMenu::ExecuteCommand(int command_id,
                                             int event_flags) {
  const int index = command_id - kOpenLinkInWorkspaceFirstCommandId;
  if (index < 0 || static_cast<size_t>(index) >= targets_.size()) {
    return;
  }
  OpenLinkInWorkspaceQuickWindow(url_, targets_[index].workspace_id,
                                 source_.get());
}

}  // namespace ahoi::navigation
