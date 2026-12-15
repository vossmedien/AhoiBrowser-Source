// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#include "ahoi/browser/ui/sidebar/browser_sidebar_host_workspace_dialog_profile.h"

#include <memory>
#include <optional>
#include <utility>

#include "ahoi/browser/session/isolated_profile_registry.h"
#include "ahoi/browser/session/linked_profile.h"
#include "ahoi/browser/ui/visual_style.h"
#include "base/i18n/icubridge/default_icu_locale.h"
#include "base/strings/strcat.h"
#include "base/strings/string_number_conversions.h"
#include "base/strings/string_util.h"
#include "chrome/browser/browser_process.h"
#include "ui/base/models/simple_combobox_model.h"
#include "ui/gfx/text_constants.h"
#include "ui/views/controls/combobox/combobox.h"
#include "ui/views/controls/label.h"
#include "ui/views/view.h"

namespace ahoi::sidebar {

namespace {

bool IsGerman() {
  return base::StartsWith(base::i18n::GetDefaultIcuLocale().tag_string(), "de",
                          base::CompareCase::INSENSITIVE_ASCII);
}

// "Kunde A (2 Workspaces)", the same in German and English: the count says
// the new Workspace joins others.
std::u16string ProfileItem(const session::LinkableProfile& profile) {
  return base::StrCat(
      {profile.name, u" (", base::NumberToString16(profile.workspace_count),
       profile.workspace_count == 1 ? u" Workspace)" : u" Workspaces)"});
}

}  // namespace

views::Combobox* AddWorkspaceProfileChoice(
    views::View* contents,
    std::vector<std::string>* profile_dirs) {
  profile_dirs->clear();
  const std::vector<session::LinkableProfile> linkable =
      session::LinkableProfiles(session::GetIsolatedProfiles(
          g_browser_process ? g_browser_process->local_state() : nullptr));
  if (linkable.empty()) {
    return nullptr;
  }
  const bool german = IsGerman();
  std::vector<ui::SimpleComboboxModel::Item> items;
  items.emplace_back(german ? u"Neues Profil" : u"New profile");
  profile_dirs->emplace_back();
  for (const session::LinkableProfile& profile : linkable) {
    items.emplace_back(ProfileItem(profile));
    profile_dirs->push_back(profile.profile_dir);
  }
  auto* label = contents->AddChildView(std::make_unique<views::Label>(
      german ? u"Profil für „Vollständig getrennt“"
             : u"Profile for “Fully separated”"));
  label->SetSubpixelRenderingEnabled(false);
  label->SetHorizontalAlignment(gfx::ALIGN_LEFT);
  label->SetEnabledColor(visual_style::kMutedText);
  auto* choice = contents->AddChildView(std::make_unique<views::Combobox>(
      std::make_unique<ui::SimpleComboboxModel>(std::move(items))));
  choice->SetAccessibleName(german ? u"Profil" : u"Profile");
  choice->SetBackgroundColorId(visual_style::kRaisedSurface);
  choice->SetForegroundColorId(visual_style::kText);
  choice->SetBorderColorId(visual_style::kDivider);
  choice->SetSelectedIndex(0);
  auto* explanation = contents->AddChildView(std::make_unique<views::Label>(
      german ? u"In einem vorhandenen Profil teilt der neue Workspace dessen "
               u"Anmeldungen, Verlauf, Passwörter und Erweiterungen mit den "
               u"anderen Workspaces dieses Profils und mit keinem anderen."
             : u"In an existing profile the new Workspace shares its logins, "
               u"history, passwords and extensions with that profile's other "
               u"Workspaces and with no other."));
  explanation->SetSubpixelRenderingEnabled(false);
  explanation->SetMultiLine(true);
  explanation->SetHorizontalAlignment(gfx::ALIGN_LEFT);
  return choice;
}

std::string SelectedWorkspaceProfile(
    const views::Combobox* choice,
    const std::vector<std::string>& profile_dirs) {
  if (!choice) {
    return std::string();
  }
  const std::optional<size_t> index = choice->GetSelectedIndex();
  return index && *index < profile_dirs.size() ? profile_dirs[*index]
                                               : std::string();
}

}  // namespace ahoi::sidebar
