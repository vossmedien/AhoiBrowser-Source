// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#include "ahoi/browser/ui/settings/site_groups_settings_model.h"

#include <array>
#include <optional>
#include <utility>

#include "ahoi/browser/ui/site_groups/site_group_edit.h"
#include "base/i18n/icubridge/default_icu_locale.h"
#include "base/strings/string_split.h"
#include "base/strings/string_util.h"

namespace ahoi::settings {
namespace {

using site_groups::RuleChange;
using site_groups::SiteGroupRule;
using site_groups::SiteGroupSettings;

std::string Text(const char* de, const char* en) {
  return std::string(
      base::i18n::GetDefaultIcuLocale().language_subtag() == "de" ? de : en);
}

base::DictValue Labels() {
  base::DictValue labels;
  labels.Set("title", Text("Website-Gruppen", "Site groups"));
  labels.Set("enabled", Text("Offene Tabs nach Website gruppieren",
                             "Group open tabs by website"));
  labels.Set(
      "enabledHint",
      Text("Tabs derselben Website stehen in der Seitenleiste zusammen. Die "
           "Reihenfolge deiner Tabs bleibt gespeichert und kommt zurück, wenn "
           "du die Gruppen ausschaltest.",
           "Tabs of the same website appear together in the sidebar. The order "
           "of your tabs is kept and returns when you turn the groups off."));
  labels.Set("threshold", Text("Weitere Websites automatisch gruppieren",
                               "Group other websites automatically"));
  labels.Set("thresholdOff", Text("Aus", "Off"));
  labels.Set("thresholdFrom", Text("Ab $1 Tabs", "From $1 tabs"));
  labels.Set("rules", Text("Gruppen", "Groups"));
  labels.Set("active", Text("Aktiv", "Active"));
  labels.Set("base", Text("Vorgabe", "Built in"));
  labels.Set("name", Text("Name", "Name"));
  labels.Set("domains", Text("Websites, mit Komma getrennt",
                             "Websites, separated by commas"));
  labels.Set("color", Text("Farbe", "Color"));
  labels.Set("spaces", Text("Workspaces", "Workspaces"));
  labels.Set("allSpaces", Text("Alle Workspaces", "All Workspaces"));
  labels.Set("add", Text("Gruppe hinzufügen", "Add group"));
  labels.Set("moveUp", Text("Nach oben", "Move up"));
  labels.Set("moveDown", Text("Nach unten", "Move down"));
  labels.Set("remove", Text("Entfernen", "Remove"));
  labels.Set("restore",
             Text("Vorgaben wiederherstellen", "Restore built-in groups"));
  labels.Set("restoreHint", Text("Deine eigenen Gruppen bleiben erhalten.",
                                 "Your own groups are kept."));
  return labels;
}

base::ListValue Colors() {
  base::ListValue colors;
  const auto add = [&](const char* id, const char* de, const char* en) {
    base::DictValue color;
    color.Set("id", id);
    color.Set("name", Text(de, en));
    colors.Append(std::move(color));
  };
  add("grey", "Grau", "Grey");
  add("blue", "Blau", "Blue");
  add("red", "Rot", "Red");
  add("yellow", "Gelb", "Yellow");
  add("green", "Grün", "Green");
  add("pink", "Pink", "Pink");
  add("purple", "Violett", "Purple");
  add("cyan", "Cyan", "Cyan");
  add("orange", "Orange", "Orange");
  return colors;
}

// False when a present field has the wrong type.
bool ReadChange(const base::DictValue& payload, RuleChange& change) {
  if (const base::Value* name = payload.Find("name")) {
    if (!name->is_string()) {
      return false;
    }
    change.name = name->GetString();
  }
  if (const base::Value* domains = payload.Find("domains")) {
    if (!domains->is_string()) {
      return false;
    }
    change.domains =
        base::SplitString(domains->GetString(), ",; \n\t",
                          base::TRIM_WHITESPACE, base::SPLIT_WANT_NONEMPTY);
  }
  if (const base::Value* color = payload.Find("color")) {
    if (!color->is_string()) {
      return false;
    }
    change.color = color->GetString();
  }
  if (const base::Value* spaces = payload.Find("spaces")) {
    if (!spaces->is_list()) {
      return false;
    }
    std::vector<std::string> ids;
    for (const base::Value& id : spaces->GetList()) {
      if (!id.is_string()) {
        return false;
      }
      ids.push_back(id.GetString());
    }
    change.spaces = std::move(ids);
  }
  if (const base::Value* enabled = payload.Find("enabled")) {
    if (!enabled->is_bool()) {
      return false;
    }
    change.enabled = enabled->GetBool();
  }
  return true;
}

}  // namespace

base::DictValue BuildSiteGroupsState(
    const SiteGroupSettings& settings,
    const std::vector<LinkRoutingWorkspace>& workspaces,
    bool enabled,
    bool can_change) {
  base::DictValue state;
  state.Set("labels", Labels());
  state.Set("colors", Colors());
  state.Set("enabled", enabled);
  state.Set("canChange", can_change);
  state.Set("threshold", settings.threshold);
  base::ListValue rules;
  for (const SiteGroupRule& rule : settings.rules) {
    base::DictValue value;
    value.Set("id", rule.id);
    value.Set("name", rule.name);
    value.Set("domains", base::JoinString(rule.domains, ", "));
    value.Set("color", rule.color);
    value.Set("enabled", rule.enabled);
    value.Set("base", rule.origin == site_groups::RuleOrigin::kBase);
    base::ListValue spaces;
    for (const std::string& space : rule.spaces) {
      spaces.Append(space);
    }
    value.Set("spaces", std::move(spaces));
    rules.Append(std::move(value));
  }
  state.Set("rules", std::move(rules));
  base::ListValue spaces;
  for (const LinkRoutingWorkspace& workspace : workspaces) {
    base::DictValue value;
    value.Set("id", workspace.id.AsLowercaseString());
    value.Set("name", workspace.name);
    spaces.Append(std::move(value));
  }
  state.Set("workspaces", std::move(spaces));
  state.Set("error", "");
  state.Set("errorLabel", "");
  return state;
}

std::string ApplySiteGroupsAction(SiteGroupSettings& settings,
                                  std::string_view action,
                                  const base::DictValue& payload) {
  if (action == "restoreBase") {
    settings = site_groups::RestoreBaseSet(settings);
    return std::string();
  }
  if (action == "setThreshold") {
    const std::optional<int> threshold = payload.FindInt("threshold");
    if (!threshold || !site_groups::IsValidThreshold(*threshold)) {
      return "invalidRequest";
    }
    settings.threshold = *threshold;
    return std::string();
  }
  RuleChange change;
  if (!ReadChange(payload, change)) {
    return "invalidRequest";
  }
  if (action == "addRule") {
    return site_groups::AddRule(settings, change);
  }
  const std::string* const id = payload.FindString("id");
  if (!id) {
    return "invalidRequest";
  }
  if (action == "updateRule") {
    return site_groups::UpdateRule(settings, *id, change);
  }
  if (action == "removeRule") {
    return site_groups::RemoveRule(settings, *id);
  }
  if (action == "moveRule") {
    const std::optional<int> delta = payload.FindInt("delta");
    return delta && (*delta == 1 || *delta == -1)
               ? site_groups::MoveRule(settings, *id, *delta)
               : std::string("invalidRequest");
  }
  return "invalidRequest";
}

std::string SiteGroupsErrorLabel(std::string_view error) {
  if (error.empty()) {
    return std::string();
  }
  if (error == "domainEmpty") {
    return Text(
        "Bitte mindestens eine Website angeben, zum Beispiel "
        "example.com.",
        "Enter at least one website, for example example.com.");
  }
  if (error == "domainPath") {
    return Text(
        "Bitte nur die Website angeben, ohne den Teil nach dem "
        "Schrägstrich.",
        "Enter the website only, without the part after the slash.");
  }
  if (error == "domainInvalid") {
    return Text("Das ist keine gültige Website. Ein Beispiel: example.com.",
                "This is not a valid website. For example: example.com.");
  }
  if (error == "domainTaken") {
    return Text("Diese Website gehört schon zu einer anderen Gruppe.",
                "This website already belongs to another group.");
  }
  if (error == "nameEmpty") {
    return Text("Bitte einen Namen eingeben.", "Enter a name.");
  }
  if (error == "nameTooLong") {
    return Text("Der Name ist zu lang.", "The name is too long.");
  }
  if (error == "tooManyRules") {
    return Text("Mehr als 100 Gruppen sind nicht möglich.",
                "More than 100 groups are not possible.");
  }
  if (error == "unknownRule") {
    return Text("Diese Gruppe gibt es nicht mehr.",
                "This group no longer exists.");
  }
  if (error == "managed") {
    return Text("Diese Einstellung wird von deiner Organisation verwaltet.",
                "This setting is managed by your organization.");
  }
  return Text("Die Änderung wurde nicht gespeichert.",
              "The change was not saved.");
}

}  // namespace ahoi::settings
