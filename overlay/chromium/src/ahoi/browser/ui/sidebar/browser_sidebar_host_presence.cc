// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#include "ahoi/browser/ui/sidebar/browser_sidebar_host_view.h"

#include <string>
#include <string_view>
#include <utility>

#include "ahoi/browser/sync/profile_sync_service.h"
#include "ahoi/browser/ui/sidebar/sidebar_device_tab_commands.h"
#include "ahoi/browser/ui/visual_style.h"
#include "base/functional/bind.h"
#include "base/i18n/icubridge/default_icu_locale.h"
#include "base/location.h"
#include "base/strings/string_util.h"
#include "base/strings/utf_string_conversions.h"
#include "base/time/time.h"
#include "chrome/app/vector_icons/vector_icons.h"
#include "chrome/grit/generated_resources.h"
#include "components/vector_icons/vector_icons.h"
#include "ui/base/l10n/l10n_util.h"

namespace ahoi::sidebar {
namespace {

std::u16string PresenceText(std::u16string_view german,
                            std::u16string_view english) {
  return std::u16string(
      base::StartsWith(base::i18n::GetDefaultIcuLocale().tag_string(), "de",
                       base::CompareCase::INSENSITIVE_ASCII)
          ? german
          : english);
}

}  // namespace

bool BrowserSidebarHostView::IsRemoteTabSelected(
    const base::Uuid& node_id) const {
  return runtime_refresh_.remote_selected_pages.contains(node_id);
}

void BrowserSidebarHostView::RefreshRemoteTabSelection() {
  runtime_refresh_.remote_selection_expiry.Stop();
  const auto now = base::Time::Now();
  auto selection = CollectRemoteTabSelection(
      device_tabs_snapshot_,
      profile_sync_service_ ? profile_sync_service_->local_device_id()
                            : base::Uuid(),
      now);
  runtime_refresh_.remote_selected_pages = std::move(selection.pages);
  if (!selection.expires_at.is_null()) {
    runtime_refresh_.remote_selection_expiry.Start(
        FROM_HERE, selection.expires_at - now,
        base::BindOnce(&BrowserSidebarHostView::RefreshRemoteTabSelection,
                       weak_ptr_factory_.GetWeakPtr()));
  }
  ScheduleRuntimePresentationRefresh();
}

ui::ImageModel BrowserSidebarHostView::GetSharedTabOriginIcon(
    const base::Uuid& node_id) const {
  if (!profile_sync_service_) {
    return {};
  }
  // The badge identifies the creator. Selection is independent of origin.
  const bool selected = IsRemoteTabSelected(node_id);
  const auto fallback = selected
      ? ui::ImageModel::FromVectorIcon(vector_icons::kDevicesIcon,
                                       visual_style::kAccent, 15)
      : ui::ImageModel();
  const auto origin =
      profile_sync_service_->GetSharedTabProvenance(node_id).creation_device;
  if (!origin || *origin == profile_sync_service_->local_device_id()) {
    return fallback;
  }
  for (const auto& device : device_tabs_snapshot_.devices) {
    if (device.id != *origin || device.tombstone) {
      continue;
    }
    const auto* icon = &vector_icons::kDevicesIcon;
    if (device.type == sync::DeviceType::kMacDesktop) {
      icon = &vector_icons::kDesktopWindowsIcon;
    } else if (device.type == sync::DeviceType::kIPhone) {
      icon = &kSmartphoneRefreshOldIcon;
    } else if (device.type == sync::DeviceType::kIPad) {
      icon = &kTabletFilledIcon;
    }
    return ui::ImageModel::FromVectorIcon(
        *icon, selected ? visual_style::kAccent : visual_style::kMutedText, 15);
  }
  return fallback;
}

std::u16string BrowserSidebarHostView::GetSharedTabOriginText(
    const base::Uuid& node_id,
    bool temporary) const {
  std::u16string text;
  if (temporary) {
    text = PresenceText(u"Temporärer Tab", u"Temporary tab");
    if (profile_sync_service_) {
      const auto creator =
          profile_sync_service_->GetSharedTabProvenance(node_id).creation_device;
      if (creator && *creator != profile_sync_service_->local_device_id()) {
        for (const auto& device : device_tabs_snapshot_.devices) {
          if (device.id == *creator && !device.tombstone) {
            text += PresenceText(u" von ", u" from ") +
                    base::UTF8ToUTF16(device.display_name);
            break;
          }
        }
      }
    }
  }
  if (IsRemoteTabSelected(node_id)) {
    if (!text.empty()) {
      text += u" — ";
    }
    text += PresenceText(u"Auf anderem Gerät aktiv", u"Active on another device");
  }
  return text;
}

std::u16string BrowserSidebarHostView::GetSavedPageStatusText(
    const tab_tree::TreeNode& node) const {
  auto status =
      GetTabAlertStatusText(session_bridge_->FindTabByTreeNodeId(node.id));
  if (node.is_temporary || IsRemoteTabSelected(node.id)) {
    if (!status.empty()) {
      status += u" — ";
    }
    status += GetSharedTabOriginText(node.id, node.is_temporary);
  }
  if (IsSavedPageBookmarked(node)) {
    if (!status.empty()) {
      status += u" — ";
    }
    status +=
        l10n_util::GetStringUTF16(IDS_NTP_MODULES_HISTORY_CLUSTERS_BOOKMARKED);
  }
  return status;
}

}  // namespace ahoi::sidebar
