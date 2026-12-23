// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#include "ahoi/browser/ui/sidebar/sidebar_site_groups.h"

#include <algorithm>
#include <set>

#include "ahoi/browser/menus/menu_icons.h"
#include "ahoi/browser/navigation/workspace_service.h"
#include "ahoi/browser/session/isolated_workspace_directory.h"
#include "ahoi/browser/ui/sidebar/sidebar_menu_builders.h"
#include "ahoi/browser/ui/sidebar/sidebar_menu_presence.h"
#include "ahoi/browser/ui/sidebar/sidebar_remote_tab_views.h"
#include "ahoi/browser/ui/sidebar/sidebar_runtime_tab_views.h"
#include "ahoi/browser/ui/sidebar/sidebar_site_group_views.h"
#include "ahoi/browser/ui/site_groups/site_group_edit.h"
#include "ahoi/browser/ui/site_groups/site_group_planner.h"
#include "ahoi/browser/ui/site_groups/site_group_prefs.h"
#include "ahoi/browser/ui/site_groups/site_group_rules.h"
#include "ahoi/browser/ui/visual_style.h"
#include "base/auto_reset.h"
#include "base/functional/bind.h"
#include "base/strings/strcat.h"
#include "base/strings/utf_string_conversions.h"
#include "chrome/app/vector_icons/vector_icons.h"
#include "chrome/browser/profiles/profile.h"
#include "chrome/browser/ui/tabs/tab_group_theme.h"
#include "components/prefs/pref_service.h"
#include "components/tab_groups/tab_group_color.h"
#include "components/tabs/public/tab_interface.h"
#include "components/vector_icons/vector_icons.h"
#include "content/public/browser/web_contents.h"
#include "ui/base/interaction/element_identifier.h"
#include "ui/base/models/dialog_model.h"
#include "ui/base/models/dialog_model_field.h"
#include "ui/color/color_provider.h"
#include "ui/views/controls/menu/menu_runner.h"
#include "ui/views/view_utils.h"
#include "ui/views/widget/widget.h"

namespace ahoi::sidebar {
namespace {

enum Command {
  kRename = 1,
  kMoveUp,
  kMoveDown,
  kKeepRule,
  kRemoveRule,
  kCloseTabs,
  kSettings,
  kOwnGroup,
  kColorBase = 100,
  kAddToRuleBase = 200,
};

DEFINE_LOCAL_ELEMENT_IDENTIFIER_VALUE(kGroupNameField);

// Calls `visit` for every open tab below `view`.
template <typename Visit>
void ForEachOpenTab(views::View* view, const Visit& visit) {
  if (const auto tab = GetOpenTabForView(view)) {
    visit(*tab);
    return;
  }
  for (views::View* child : view->children()) {
    ForEachOpenTab(child, visit);
  }
}

template <typename Visit>
void ForEachRemoteTab(views::View* view, const Visit& visit) {
  if (const auto tab = GetRemoteTabForView(view)) {
    visit(*tab);
    return;
  }
  for (views::View* child : view->children()) {
    ForEachRemoteTab(child, visit);
  }
}

GURL PageOf(const tabs::TabInterface& tab) {
  content::WebContents* const contents = tab.GetContents();
  if (!contents) {
    return GURL();
  }
  const GURL& committed = contents->GetLastCommittedURL();
  return committed.is_empty() ? contents->GetVisibleURL() : committed;
}

std::string SiteOf(const GURL& page) {
  const auto host = site_groups::HostForUrl(page);
  if (!host) {
    return std::string();
  }
  const std::string domain = site_groups::RegistrableDomainForHost(*host);
  return domain.empty() ? *host : domain;
}

std::u16string DisplayName(std::string_view key, std::string_view name) {
  // The one base group whose name is a word (D4).
  return key == "base-ki" && name == "KI" ? SidebarMenuText(u"KI", u"AI")
                                          : base::UTF8ToUTF16(name);
}

}  // namespace

SidebarSiteGroups::Host::Host() = default;
SidebarSiteGroups::Host::Host(Host&&) = default;
SidebarSiteGroups::Host::~Host() = default;

SidebarSiteGroups::SidebarSiteGroups(views::View* rows,
                                     Profile* profile,
                                     Host host)
    : rows_(rows), profile_(profile), host_(std::move(host)) {
  // A separated Workspace reads the main Profile's rules on every refresh. It
  // does not observe that Profile, which may be unloaded first.
  pref_registrar_.Init(profile_->GetPrefs());
  for (const char* const pref : {site_groups::kSiteGroupsEnabledPref,
                                 site_groups::kSiteGroupsSettingsPref,
                                 site_groups::kSiteGroupsCollapsedPref}) {
    if (profile_->GetPrefs()->FindPreference(pref)) {
      pref_registrar_.Add(pref, base::BindRepeating(
                                    [](SidebarSiteGroups* groups) {
                                      if (!groups->writing_) {
                                        groups->host_.refresh.Run();
                                      }
                                    },
                                    base::Unretained(this)));
    }
  }
}

SidebarSiteGroups::~SidebarSiteGroups() = default;

PrefService& SidebarSiteGroups::prefs() const {
  Profile* const main = session::GetLoadedMainProfile();
  return *(main ? main : profile_.get())->GetPrefs();
}

site_groups::SiteGroupRow SidebarSiteGroups::RowFor(views::View* row) {
  site_groups::SiteGroupRow result;
  ForEachOpenTab(row, [&](const tabs::TabInterface& tab) {
    const GURL page = PageOf(tab);
    // A folder of native tabs belongs to the user (SG-X2), and pinned tabs
    // keep their place at the top.
    result.eligible &= !tab.GetGroup().has_value() && !tab.IsPinned();
    if (const auto out = dragged_out_.find(tab.GetHandle().raw_value());
        out != dragged_out_.end()) {
      if (out->second == SiteOf(page)) {
        result.exempt = true;
      } else {
        dragged_out_.erase(out);
      }
    }
    result.pages.push_back(page);
  });
  ForEachRemoteTab(row, [&](const sync::RemoteTabRecord& tab) {
    result.pages.emplace_back(tab.url);
  });
  return result;
}

void SidebarSiteGroups::Clear() {
  const views::View::Views children = rows_->children();
  for (views::View* const child : children) {
    if (auto* header = views::AsViewClass<SidebarSiteGroupHeader>(child)) {
      if (header->HasFocus()) {
        focused_key_ = header->key();
      }
      rows_->RemoveChildViewT(child);
    } else if (views::IsViewClass<SidebarSiteGroupEnd>(child)) {
      rows_->RemoveChildViewT(child);
    } else {
      child->SetVisible(true);
    }
  }
  group_of_tab_.clear();
}

void SidebarSiteGroups::Arrange(bool searching,
                                const tabs::TabInterface* active) {
  const std::optional<std::string> focused =
      std::exchange(focused_key_, std::nullopt);
  const std::optional<base::Uuid> workspace = host_.workspace.Run();
  if (searching || !workspace || !site_groups::AreSiteGroupsEnabled(prefs())) {
    return;
  }
  space_ = workspace->AsLowercaseString();
  std::vector<views::View*> views;
  std::vector<site_groups::SiteGroupRow> rows;
  for (views::View* const child : rows_->children()) {
    views.push_back(child);
    rows.push_back(RowFor(child));
  }
  const site_groups::SiteGroupSettings settings =
      site_groups::GetSiteGroupSettings(prefs());
  const site_groups::RowPlan plan =
      site_groups::PlanRows(controllers_[space_], settings, space_, rows);
  if (plan.groups.empty()) {
    return;
  }
  size_t position = 0;
  for (const site_groups::RowGroup& group : plan.groups) {
    auto* const header = rows_->AddChildViewAt(
        std::make_unique<SidebarSiteGroupHeader>(
            base::BindRepeating(&SidebarSiteGroups::Toggle,
                                weak_ptr_factory_.GetWeakPtr(), group.key),
            group.key, DisplayName(group.key, group.name), group.color,
            group.tab_count,
            site_groups::IsSiteGroupCollapsed(prefs(), space_, group.key)),
        position++);
    header->set_context_menu_controller(this);
    for (const size_t row : group.rows) {
      rows_->ReorderChildView(views[row], position++);
      ForEachOpenTab(views[row], [&](const tabs::TabInterface& tab) {
        group_of_tab_[tab.GetHandle().raw_value()] = group.key;
      });
    }
    if (focused == group.key) {
      header->RequestFocus();
    }
  }
  if (!plan.rest.empty()) {
    rows_->AddChildViewAt(std::make_unique<SidebarSiteGroupEnd>(), position);
  }
  UpdateVisibility(active);
}

void SidebarSiteGroups::OnActiveTabChanged(const tabs::TabInterface* active) {
  if (!group_of_tab_.empty()) {
    UpdateVisibility(active);
  }
}

void SidebarSiteGroups::UpdateVisibility(const tabs::TabInterface* active) {
  bool collapsed = false;
  for (views::View* const child : rows_->children()) {
    if (const auto* header =
            views::AsViewClass<SidebarSiteGroupHeader>(child)) {
      collapsed = header->collapsed();
      continue;
    }
    if (views::IsViewClass<SidebarSiteGroupEnd>(child)) {
      collapsed = false;
      continue;
    }
    bool shows_active = false;
    ForEachOpenTab(child, [&](const tabs::TabInterface& tab) {
      shows_active |= &tab == active;
    });
    child->SetVisible(!collapsed || shows_active);
  }
  active_ =
      active ? const_cast<tabs::TabInterface*>(active)->GetWeakPtr() : nullptr;
}

void SidebarSiteGroups::Toggle(const std::string& key) {
  for (views::View* const child : rows_->children()) {
    auto* const header = views::AsViewClass<SidebarSiteGroupHeader>(child);
    if (!header || header->key() != key) {
      continue;
    }
    header->SetCollapsed(!header->collapsed());
    {
      // This window changes in place, so the header keeps the focus.
      const base::AutoReset<bool> writing(&writing_, true);
      site_groups::SetSiteGroupCollapsed(prefs(), space_, key,
                                         header->collapsed());
    }
    UpdateVisibility(active_.get());
    return;
  }
}

void SidebarSiteGroups::OnTabDropped(int source_handle,
                                     tabs::TabInterface* target) {
  const auto source_group = group_of_tab_.find(source_handle);
  const bool into_group =
      target && group_of_tab_.contains(target->GetHandle().raw_value());
  bool changed = false;
  if (into_group) {
    changed = dragged_out_.erase(source_handle) > 0;
  } else if (source_group != group_of_tab_.end()) {
    if (const tabs::TabInterface* const source =
            tabs::TabHandle(source_handle).Get()) {
      dragged_out_[source_handle] = SiteOf(PageOf(*source));
      changed = true;
    }
  }
  if (changed) {
    host_.refresh.Run();
  }
}

std::vector<std::pair<int, bool>> SidebarSiteGroups::ShownTabs() const {
  std::vector<std::pair<int, bool>> shown;
  if (group_of_tab_.empty()) {
    return shown;
  }
  for (views::View* const child : rows_->children()) {
    ForEachOpenTab(child, [&](const tabs::TabInterface& tab) {
      shown.emplace_back(tab.GetHandle().raw_value(), child->GetVisible());
    });
  }
  return shown;
}

void SidebarSiteGroups::Edit(
    base::OnceCallback<std::string(site_groups::SiteGroupSettings&)> change) {
  site_groups::SiteGroupSettings settings =
      site_groups::GetSiteGroupSettings(prefs());
  if (std::move(change).Run(settings).empty()) {
    const base::AutoReset<bool> writing(&writing_, true);
    site_groups::SetSiteGroupSettings(prefs(), settings);
  }
  host_.refresh.Run();
}

void SidebarSiteGroups::CloseGroup(const std::string& key) {
  std::vector<base::WeakPtr<tabs::TabInterface>> tabs;
  std::vector<base::Uuid> pages;
  bool inside = false;
  for (views::View* const child : rows_->children()) {
    if (const auto* header =
            views::AsViewClass<SidebarSiteGroupHeader>(child)) {
      inside = header->key() == key;
    } else if (views::IsViewClass<SidebarSiteGroupEnd>(child)) {
      inside = false;
    } else if (inside) {
      ForEachOpenTab(child, [&](tabs::TabInterface& tab) {
        tabs.push_back(tab.GetWeakPtr());
      });
      ForEachRemoteTab(child, [&](const sync::RemoteTabRecord& tab) {
        if (tab.tree_node_id) {
          pages.push_back(*tab.tree_node_id);
        }
      });
    }
  }
  if (!tabs.empty() || !pages.empty()) {
    host_.close.Run(std::move(tabs), std::move(pages));
  }
}

void SidebarSiteGroups::AskForName(const std::string& key) {
  const site_groups::SiteGroupSettings settings =
      site_groups::GetSiteGroupSettings(prefs());
  const auto rule =
      std::ranges::find(settings.rules, key, &site_groups::SiteGroupRule::id);
  if (rule == settings.rules.end()) {
    return;
  }
  auto delegate = std::make_unique<ui::DialogModelDelegate>();
  ui::DialogModelDelegate* const dialog = delegate.get();
  host_.show_dialog.Run(
      ui::DialogModel::Builder(std::move(delegate))
          .SetTitle(SidebarMenuText(u"Gruppe umbenennen", u"Rename group"))
          .AddTextfield(kGroupNameField, SidebarMenuText(u"Name", u"Name"),
                        DisplayName(key, rule->name))
          .SetInitiallyFocusedField(kGroupNameField)
          .AddOkButton(base::BindOnce(
              [](base::WeakPtr<SidebarSiteGroups> groups,
                 ui::DialogModelDelegate* dialog, std::string key) {
                if (!groups) {
                  return;
                }
                site_groups::RuleChange change;
                change.name = base::UTF16ToUTF8(
                    dialog->dialog_model()
                        ->GetTextfieldByUniqueId(kGroupNameField)
                        ->text());
                groups->Edit(base::BindOnce(
                    [](std::string key, site_groups::RuleChange change,
                       site_groups::SiteGroupSettings& settings) {
                      return site_groups::UpdateRule(settings, key, change);
                    },
                    std::move(key), std::move(change)));
              },
              weak_ptr_factory_.GetWeakPtr(), base::Unretained(dialog), key))
          .AddCancelButton(base::DoNothing())
          .Build());
}

void SidebarSiteGroups::ShowContextMenuForViewImpl(
    views::View* source,
    const gfx::Point& point,
    ui::mojom::MenuSourceType source_type) {
  const auto* const header = views::AsViewClass<SidebarSiteGroupHeader>(source);
  views::Widget* const widget = rows_->GetWidget();
  if (!header || !widget || menu_runner_) {
    return;
  }
  menu_key_ = header->key();
  menu_domain_.clear();
  const bool automatic =
      std::string_view(menu_key_).starts_with(site_groups::kAutoGroupKeyPrefix);
  const ui::ColorProvider* const colors = rows_->GetColorProvider();
  const SkColor icon_color = colors->GetColor(ui::kColorMenuIcon);
  auto menu = std::make_unique<menus::ActionMenuModel>(this);
  menu->SetDestructive(kCloseTabs);
  if (automatic) {
    menu->AddItemWithIcon(
        kKeepRule,
        SidebarMenuText(u"Als feste Gruppe behalten", u"Keep as a fixed group"),
        menus::MenuIcon(kStarIcon, icon_color));
  } else {
    menu->AddItemWithIcon(kRename, SidebarMenuText(u"Umbenennen…", u"Rename…"),
                          menus::MenuIcon(vector_icons::kEditIcon, icon_color));
    menu->AddSeparator(ui::NORMAL_SEPARATOR);
    for (const auto& [color, label] : tab_groups::GetTabGroupColorLabelMap()) {
      menu->AddRadioItem(kColorBase + static_cast<int>(color), label, 1);
      menu->SetIcon(menu->GetItemCount() - 1,
                    menus::WorkspaceMenuIcon(
                        colors->GetColor(GetTabGroupContextMenuColorId(color)),
                        u"", u"", icon_color));
    }
    menu->AddSeparator(ui::NORMAL_SEPARATOR);
    menu->AddItemWithIcon(kMoveUp, SidebarMenuText(u"Nach oben", u"Move up"),
                          menus::MenuIcon(kArrowUpwardIcon, icon_color));
    menu->AddItemWithIcon(
        kMoveDown, SidebarMenuText(u"Nach unten", u"Move down"),
        menus::MenuIcon(vector_icons::kArrowDownwardIcon, icon_color));
    menu->AddSeparator(ui::NORMAL_SEPARATOR);
    menu->AddItemWithIcon(kRemoveRule,
                          SidebarMenuText(u"Gruppe auflösen", u"Ungroup"),
                          menus::MenuIcon(kUngroupIcon, icon_color));
  }
  menu->AddItemWithIcon(
      kSettings,
      SidebarMenuText(u"Website-Gruppen verwalten…", u"Manage site groups…"),
      menus::MenuIcon(vector_icons::kSettingsIcon, icon_color));
  menu->AddSeparator(ui::NORMAL_SEPARATOR);
  menu->AddItemWithIcon(
      kCloseTabs,
      SidebarMenuText(u"Alle Tabs der Gruppe schließen",
                      u"Close all tabs in the group"),
      menus::MenuIcon(vector_icons::kCloseIcon,
                      colors->GetColor(visual_style::kErrorText)));
  menu_ = std::move(menu);
  menu_runner_ = std::make_unique<views::MenuRunner>(
      menu_.get(),
      views::MenuRunner::HAS_MNEMONICS | views::MenuRunner::CONTEXT_MENU);
  const base::WeakPtr<SidebarSiteGroups> alive = weak_ptr_factory_.GetWeakPtr();
  {
    const ScopedSidebarMenu showing(rows_);
    menu_runner_->RunMenuAt(widget, nullptr, gfx::Rect(point, gfx::Size()),
                            views::MenuAnchorPosition::kTopLeft, source_type);
  }
  if (alive) {
    menu_runner_.reset();
    menu_.reset();
  }
}

std::unique_ptr<ui::SimpleMenuModel> SidebarSiteGroups::CreateTabMenu(
    tabs::TabInterface* tab) {
  if (!tab || !site_groups::AreSiteGroupsEnabled(prefs()) ||
      !site_groups::CanChangeSiteGroups(prefs())) {
    return nullptr;
  }
  const std::string domain = SiteOf(PageOf(*tab));
  if (!site_groups::IsCanonicalDomain(domain)) {
    return nullptr;
  }
  menu_key_.clear();
  menu_domain_ = domain;
  menu_rules_.clear();
  auto menu = std::make_unique<ui::SimpleMenuModel>(this);
  const ui::ColorProvider* const colors = rows_->GetColorProvider();
  const SkColor icon_color = colors->GetColor(ui::kColorMenuIcon);
  const site_groups::SiteGroupSettings settings =
      site_groups::GetSiteGroupSettings(prefs());
  if (!site_groups::FindConflict(domain, site_groups::RuleOrigin::kUser,
                                 settings.rules)) {
    menu->AddItemWithIcon(
        kOwnGroup,
        base::StrCat({SidebarMenuText(u"Eigene Gruppe für ", u"Own group for "),
                      base::UTF8ToUTF16(domain)}),
        menus::MenuIcon(vector_icons::kAddWeight500CustomIcon, icon_color));
    menu->AddSeparator(ui::NORMAL_SEPARATOR);
  }
  for (const site_groups::SiteGroupRule& rule : settings.rules) {
    if (!rule.enabled || std::ranges::contains(rule.domains, domain)) {
      continue;
    }
    menu->AddItemWithIcon(
        kAddToRuleBase + static_cast<int>(menu_rules_.size()),
        base::StrCat({SidebarMenuText(u"Zu „", u"Add to “"),
                      DisplayName(rule.id, rule.name),
                      SidebarMenuText(u"“ hinzufügen", u"”")}),
        menus::MenuIcon(kMoveGroupIcon,
                        SiteGroupColor(*colors, rule.color, icon_color)));
    menu_rules_.push_back(rule.id);
  }
  menu->AddSeparator(ui::NORMAL_SEPARATOR);
  menu->AddItemWithIcon(
      kSettings,
      SidebarMenuText(u"Website-Gruppen verwalten…", u"Manage site groups…"),
      menus::MenuIcon(vector_icons::kSettingsIcon, icon_color));
  return menu;
}

bool SidebarSiteGroups::IsCommandIdChecked(int command_id) const {
  if (command_id < kColorBase || command_id >= kAddToRuleBase) {
    return false;
  }
  const site_groups::SiteGroupSettings settings =
      site_groups::GetSiteGroupSettings(prefs());
  const auto rule = std::ranges::find(settings.rules, menu_key_,
                                      &site_groups::SiteGroupRule::id);
  return rule != settings.rules.end() &&
         static_cast<int>(SiteGroupColorId(rule->color)) ==
             command_id - kColorBase;
}

bool SidebarSiteGroups::IsCommandIdEnabled(int command_id) const {
  if (command_id == kSettings || command_id == kCloseTabs) {
    return true;
  }
  if (!site_groups::CanChangeSiteGroups(prefs())) {
    return false;
  }
  if (command_id == kMoveUp || command_id == kMoveDown) {
    site_groups::SiteGroupSettings settings =
        site_groups::GetSiteGroupSettings(prefs());
    return site_groups::MoveRule(settings, menu_key_,
                                 command_id == kMoveUp ? -1 : 1)
        .empty();
  }
  return true;
}

void SidebarSiteGroups::ExecuteCommand(int command_id, int event_flags) {
  using Settings = site_groups::SiteGroupSettings;
  const std::string key = menu_key_;
  if (command_id == kSettings) {
    host_.open_settings.Run();
  } else if (command_id == kRename) {
    AskForName(key);
  } else if (command_id == kCloseTabs) {
    CloseGroup(key);
  } else if (command_id == kMoveUp || command_id == kMoveDown) {
    Edit(base::BindOnce(
        [](std::string key, int delta, Settings& settings) {
          return site_groups::MoveRule(settings, key, delta);
        },
        key, command_id == kMoveUp ? -1 : 1));
  } else if (command_id == kRemoveRule) {
    Edit(base::BindOnce(
        [](std::string key, Settings& settings) {
          return site_groups::RemoveRule(settings, key);
        },
        key));
  } else if (command_id == kKeepRule || command_id == kOwnGroup) {
    site_groups::RuleChange change;
    change.domains = {
        command_id == kOwnGroup
            ? menu_domain_
            : key.substr(site_groups::kAutoGroupKeyPrefix.size())};
    Edit(base::BindOnce(
        [](site_groups::RuleChange change, Settings& settings) {
          return site_groups::AddRule(settings, change);
        },
        std::move(change)));
  } else if (command_id >= kAddToRuleBase) {
    const size_t index = static_cast<size_t>(command_id - kAddToRuleBase);
    if (index < menu_rules_.size()) {
      Edit(base::BindOnce(
          [](std::string key, std::string domain, Settings& settings) {
            return site_groups::MoveDomainToRule(settings, key, domain);
          },
          menu_rules_[index], menu_domain_));
    }
  } else if (command_id >= kColorBase) {
    site_groups::RuleChange change;
    change.color = std::string(SiteGroupColorName(
        static_cast<tab_groups::TabGroupColorId>(command_id - kColorBase)));
    Edit(base::BindOnce(
        [](std::string key, site_groups::RuleChange change,
           Settings& settings) {
          return site_groups::UpdateRule(settings, key, change);
        },
        key, std::move(change)));
  }
}

}  // namespace ahoi::sidebar
