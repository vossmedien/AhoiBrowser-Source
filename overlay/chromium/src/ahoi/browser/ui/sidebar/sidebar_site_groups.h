// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#ifndef AHOI_BROWSER_UI_SIDEBAR_SIDEBAR_SITE_GROUPS_H_
#define AHOI_BROWSER_UI_SIDEBAR_SIDEBAR_SITE_GROUPS_H_

#include <map>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "ahoi/browser/ui/site_groups/site_group_controller.h"
#include "ahoi/browser/ui/site_groups/site_group_core.h"
#include "ahoi/browser/ui/site_groups/site_group_rows.h"
#include "base/functional/callback.h"
#include "base/memory/raw_ptr.h"
#include "base/memory/weak_ptr.h"
#include "base/uuid.h"
#include "components/prefs/pref_change_registrar.h"
#include "ui/menus/simple_menu_model.h"
#include "ui/views/context_menu_controller.h"
#include "ui/views/view.h"

class PrefService;
class Profile;

namespace tabs {
class TabInterface;
}

namespace ui {
class DialogModel;
}

namespace views {
class MenuRunner;
}

namespace ahoi::sidebar {

// SITEGROUPS T4: shows the open tabs of one sidebar collected by website, under
// a colored line of text per group. Only the order of the rows changes. The tab
// strip, the synced order and the saved tree stay as they are, so turning the
// feature off gives every tab its old place back and two devices with different
// rules never reorder each other's tabs (docs/decisions/0016).
class SidebarSiteGroups final : public ui::SimpleMenuModel::Delegate,
                                public views::ContextMenuController {
 public:
  struct Host {
    Host();
    Host(Host&&);
    ~Host();

    // The shown Workspace.
    base::RepeatingCallback<std::optional<base::Uuid>()> workspace;
    // Presents the rows again, soon and outside the current event.
    base::RepeatingClosure refresh;
    base::RepeatingClosure open_settings;
    // Closes open tabs and pages that are open on other devices only.
    base::RepeatingCallback<void(std::vector<base::WeakPtr<tabs::TabInterface>>,
                                 std::vector<base::Uuid>)>
        close;
    base::RepeatingCallback<void(std::unique_ptr<ui::DialogModel>)> show_dialog;
  };

  // `rows` holds the open tab rows as direct children and outlives this.
  SidebarSiteGroups(views::View* rows, Profile* profile, Host host);
  SidebarSiteGroups(const SidebarSiteGroups&) = delete;
  SidebarSiteGroups& operator=(const SidebarSiteGroups&) = delete;
  ~SidebarSiteGroups() override;

  // Takes the headers out again. The host rebuilds or reorders its rows only
  // between Clear() and Arrange().
  void Clear();
  // Sorts the finished rows into groups. A search shows the plain list.
  void Arrange(bool searching, const tabs::TabInterface* active);
  // A closed group keeps showing the active tab.
  void OnActiveTabChanged(const tabs::TabInterface* active);
  // SG-O3: a tab dropped among the ungrouped ones stays there until it shows
  // another website; dropped into a group it follows the rules again.
  void OnTabDropped(int source_handle, tabs::TabInterface* target);

  // The open tabs from top to bottom with whether their row is visible, for
  // the keyboard; empty while nothing is grouped.
  std::vector<std::pair<int, bool>> ShownTabs() const;

  // "Website-Gruppe ›" of a tab's menu, or null when it has nothing to offer.
  std::unique_ptr<ui::SimpleMenuModel> CreateTabMenu(tabs::TabInterface* tab);

 private:
  // The rules are one list for all Profiles, kept by the main one (D2).
  PrefService& prefs() const;
  site_groups::SiteGroupRow RowFor(views::View* row);
  void Toggle(const std::string& key);
  void UpdateVisibility(const tabs::TabInterface* active);
  // Stores the result of one edit and presents it.
  void Edit(
      base::OnceCallback<std::string(site_groups::SiteGroupSettings&)> change);
  void CloseGroup(const std::string& key);
  void AskForName(const std::string& key);

  // views::ContextMenuController:
  void ShowContextMenuForViewImpl(
      views::View* source,
      const gfx::Point& point,
      ui::mojom::MenuSourceType source_type) override;

  // ui::SimpleMenuModel::Delegate:
  bool IsCommandIdChecked(int command_id) const override;
  bool IsCommandIdEnabled(int command_id) const override;
  void ExecuteCommand(int command_id, int event_flags) override;

  const raw_ptr<views::View> rows_;
  const raw_ptr<Profile> profile_;
  const Host host_;
  PrefChangeRegistrar pref_registrar_;
  // The state of the automatic groups, per Workspace.
  std::map<std::string, site_groups::SiteGroupController> controllers_;
  std::string space_;
  // What Arrange() showed last.
  std::map<int, std::string> group_of_tab_;
  // Tabs the user dragged out, with the website they showed then.
  std::map<int, std::string> dragged_out_;
  // The header that had the keyboard focus when Clear() removed it.
  std::optional<std::string> focused_key_;
  base::WeakPtr<tabs::TabInterface> active_;
  bool writing_ = false;

  // The open menu: of a group, or of a tab.
  std::string menu_key_;
  std::string menu_domain_;
  std::vector<std::string> menu_rules_;
  std::unique_ptr<ui::SimpleMenuModel> menu_;
  std::unique_ptr<views::MenuRunner> menu_runner_;
  base::WeakPtrFactory<SidebarSiteGroups> weak_ptr_factory_{this};
};

}  // namespace ahoi::sidebar

#endif  // AHOI_BROWSER_UI_SIDEBAR_SIDEBAR_SITE_GROUPS_H_
