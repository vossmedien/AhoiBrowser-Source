// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#ifndef AHOI_BROWSER_NAVIGATION_OPEN_LINK_IN_WORKSPACE_MENU_H_
#define AHOI_BROWSER_NAVIGATION_OPEN_LINK_IN_WORKSPACE_MENU_H_

#include <memory>
#include <string>
#include <vector>

#include "ahoi/browser/navigation/open_link_in_workspace.h"
#include "base/memory/weak_ptr.h"
#include "ui/menus/simple_menu_model.h"
#include "url/gurl.h"

class BrowserWindowInterface;

namespace content {
class WebContents;
}

namespace ahoi::navigation {

// ADR 0015 F2 (#67): the submenu "Link in anderem Workspace öffnen" of the
// link context menu (patch 0200). It owns its model and handles its own
// commands, so Chromium's context menu only adds it and enables it.
class OpenLinkInWorkspaceMenu : public ui::SimpleMenuModel::Delegate {
 public:
  // nullptr when `url` cannot open in another Workspace from `source`: not a
  // routable link, an off-the-record page, or no other Workspace a Quick
  // Window can carry.
  static std::unique_ptr<OpenLinkInWorkspaceMenu> Create(
      content::WebContents* source,
      const GURL& url);

  OpenLinkInWorkspaceMenu(const OpenLinkInWorkspaceMenu&) = delete;
  OpenLinkInWorkspaceMenu& operator=(const OpenLinkInWorkspaceMenu&) = delete;
  ~OpenLinkInWorkspaceMenu() override;

  ui::SimpleMenuModel* model() { return &model_; }
  std::u16string label() const;

  // ui::SimpleMenuModel::Delegate:
  void ExecuteCommand(int command_id, int event_flags) override;

 private:
  OpenLinkInWorkspaceMenu(GURL url,
                          std::vector<LinkWorkspaceCandidate> targets,
                          base::WeakPtr<BrowserWindowInterface> source,
                          bool german);

  const GURL url_;
  const std::vector<LinkWorkspaceCandidate> targets_;
  const base::WeakPtr<BrowserWindowInterface> source_;
  const bool german_;
  ui::SimpleMenuModel model_{this};
};

}  // namespace ahoi::navigation

#endif  // AHOI_BROWSER_NAVIGATION_OPEN_LINK_IN_WORKSPACE_MENU_H_
