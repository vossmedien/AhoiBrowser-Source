// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#include "ahoi/browser/sync/sync_product_settings.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <limits>

#include "ahoi/browser/sync/browser_setting_catalog.h"
#include "ahoi/browser/sync/navigation_setting_values.h"
#include "base/containers/span.h"
#include "base/json/json_reader.h"
#include "base/json/json_writer.h"
#include "base/no_destructor.h"
#include "components/pref_registry/pref_registry_syncable.h"
#include "components/prefs/pref_service.h"

namespace ahoi::sync {
namespace {

std::optional<base::Value> NativeValue(std::string_view id,
                                       const base::Value& value) {
  const auto* descriptor = FindBrowserSetting(id);
  if (!descriptor || value.is_none() ||
      !ValidateBrowserSettingValue(id, value)) {
    return std::nullopt;
  }
  if (descriptor->value_kind == base::Value::Type::INTEGER) {
    const auto number = value.GetIfDouble();
    if (!number || !std::isfinite(*number) || std::trunc(*number) != *number ||
        *number < std::numeric_limits<int>::min() ||
        *number > std::numeric_limits<int>::max()) {
      return std::nullopt;
    }
    return base::Value(static_cast<int>(*number));
  }
  if (descriptor->value_kind == base::Value::Type::DOUBLE) {
    const auto number = value.GetIfDouble();
    if (!number || !std::isfinite(*number)) {
      return std::nullopt;
    }
    return base::Value(*number);
  }
  return value.Clone();
}

}  // namespace

const PermittedSettingIdList& GetPermittedProductSettingIds() {
  static const base::NoDestructor<PermittedSettingIdList> ids([] {
    const auto catalog = GetBrowserSettingCatalog();
    PermittedSettingIdList result;
    result.reserve(catalog.size());
    for (const auto& descriptor : catalog) {
      result.push_back(descriptor.id);
    }
    return result;
  }());
  return *ids;
}

bool IsPermittedProductSettingId(std::string_view setting_id) {
  return FindBrowserSetting(setting_id) != nullptr;
}

bool IsSupportedProductSetting(const PrefService& prefs,
                               std::string_view setting_id) {
  const auto* descriptor = FindBrowserSetting(setting_id);
  if (!descriptor) {
    return false;
  }
  const auto* pref = prefs.FindPreference(setting_id);
  if (!pref || pref->GetType() != descriptor->value_kind) {
    return false;
  }
  constexpr uint32_t kSyncableFlags =
      user_prefs::PrefRegistrySyncable::SYNCABLE_PREF |
      user_prefs::PrefRegistrySyncable::SYNCABLE_PRIORITY_PREF;
  return !descriptor->requires_syncable_flag ||
         (pref->registration_flags() & kSyncableFlags) != 0;
}

std::optional<std::string> EncodePermittedProductSetting(
    const PrefService& prefs,
    std::string_view setting_id,
    bool include_default_reset) {
  if (!IsSupportedProductSetting(prefs, setting_id)) {
    return std::nullopt;
  }
  const base::Value* value = prefs.GetUserPrefValue(setting_id);
  if (!value) {
    return include_default_reset ? std::make_optional(std::string("null"))
                                 : std::nullopt;
  }
  const auto normalized = NativeValue(setting_id, *value);
  if (!normalized) {
    return std::nullopt;
  }
  // The registered native type gives each accepted value one representation:
  // integral enum/delay values are ints, reading scale is always a double.
  return base::WriteJson(*normalized);
}

bool ApplyPermittedProductSetting(PrefService* prefs,
                                  std::string_view setting_id,
                                  std::string_view value_json) {
  if (!prefs || !IsSupportedProductSetting(*prefs, setting_id) ||
      !prefs->IsUserModifiablePreference(setting_id)) {
    return false;
  }
  std::optional<base::Value> value =
      base::JSONReader::Read(value_json, base::JSON_PARSE_RFC);
  if (!value || !ValidateBrowserSettingValue(setting_id, *value)) {
    return false;
  }
  if (value->is_none()) {
    prefs->ClearPref(setting_id);
    return true;
  }
  const auto normalized = NativeValue(setting_id, *value);
  if (!normalized) {
    return false;
  }
  prefs->Set(setting_id, *normalized);
  return true;
}

bool IsBrowserSettingsSelectionDefault(const PrefService& prefs,
                                       const char* selection_pref) {
  const auto* pref = prefs.FindPreference(selection_pref);
  return pref && pref->IsDefaultValue();
}

namespace {

template <typename Supports>
bool ExtendSelectionStep(PrefService* prefs,
                         const char* selection_pref,
                         const char* revision_pref,
                         int target_revision,
                         base::span<const std::string_view> added,
                         base::span<const std::string_view> later,
                         const Supports& supports) {
  prefs->SetInteger(revision_pref, target_revision);
  const base::ListValue& selected = prefs->GetList(selection_pref);
  const auto contains = [&selected](std::string_view id) {
    return std::ranges::any_of(selected, [id](const base::Value& value) {
      return value.is_string() && value.GetString() == id;
    });
  };
  bool any_earlier = false;
  for (std::string_view id : GetPermittedProductSettingIds()) {
    if (std::ranges::contains(added, id) || std::ranges::contains(later, id) ||
        !supports(id)) {
      continue;
    }
    if (!contains(id)) {
      return false;
    }
    any_earlier = true;
  }
  if (!any_earlier) {
    return false;
  }
  base::ListValue updated = selected.Clone();
  bool changed = false;
  for (std::string_view id : added) {
    if (supports(id) && !contains(id)) {
      updated.Append(id);
      changed = true;
    }
  }
  if (changed) {
    prefs->SetList(selection_pref, std::move(updated));
  }
  return changed;
}

}  // namespace

bool ExtendCompletePermittedSelection(PrefService* prefs,
                                      const char* selection_pref,
                                      const char* revision_pref,
                                      ProductSettingSupport is_supported) {
  constexpr int kRevision = 2;
  constexpr std::string_view kAddedInRevision1[] = {
      kLinkRoutingSettingId, kShortcutBindingsSettingId};
  constexpr std::string_view kAddedInRevision2[] = {
      "ahoi.appearance.sidebar_density",
      "ahoi.appearance.bookmark_shelf_visible",
      "ahoi.appearance.favorites_visible",
      "ahoi.appearance.sidebar_unread_badge_enabled",
      "ahoi.appearance.sidebar_position",
      "ahoi.navigation.workspace_swipe.enabled",
      "ahoi.navigation.workspace_swipe.reverse_direction",
      "ahoi.navigation.cmd_scroll.enabled",
      "ahoi.navigation.middle_click_autoscroll.enabled",
      "ahoi.navigation.close_activates_last_used_tab",
      "ahoi.peek.auto_from_saved_pages",
      "ahoi.peek.shift_click",
      "ahoi.command_bar.calculator_enabled",
      "ahoi.command_bar.new_document_shortcuts_enabled",
      "ahoi.command_bar.bangs_enabled",
      "ahoi.command_bar.search_first",
      "ahoi.privacy.global_mode",
      "ahoi.privacy.clean_copied_links",
      "ahoi.session.startup_mode",
      "ahoi.developer_toolkit.enabled",
      "ahoi.developer_toolbar.show_cookie_button",
      "ahoi.developer_toolbar.show_cache_button",
      "ahoi.developer_toolbar.show_toolkit_button",
  };
  const auto supports = [prefs, &is_supported](std::string_view id) {
    return is_supported ? is_supported.Run(id)
                        : IsSupportedProductSetting(*prefs, id);
  };
  // Untouched default profiles inherit the full supported catalogue dynamically
  // without materializing a static list into the user preference store.
  if (IsBrowserSettingsSelectionDefault(*prefs, selection_pref)) {
    if (prefs->GetInteger(revision_pref) < kRevision) {
      prefs->SetInteger(revision_pref, kRevision);
    }
    return false;
  }
  bool changed = false;
  if (prefs->GetInteger(revision_pref) < 1 &&
      std::ranges::all_of(kAddedInRevision1, supports)) {
    changed |= ExtendSelectionStep(prefs, selection_pref, revision_pref, 1,
                                   kAddedInRevision1, kAddedInRevision2,
                                   supports);
  }
  if (prefs->GetInteger(revision_pref) < 2 &&
      std::ranges::any_of(kAddedInRevision2, supports)) {
    changed |= ExtendSelectionStep(prefs, selection_pref, revision_pref, 2,
                                   kAddedInRevision2,
                                   base::span<const std::string_view>(),
                                   supports);
  }
  return changed;
}

}  // namespace ahoi::sync
