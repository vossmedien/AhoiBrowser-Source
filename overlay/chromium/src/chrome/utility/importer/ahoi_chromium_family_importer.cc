// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#include "chrome/utility/importer/ahoi_chromium_family_importer.h"

#include <string>
#include <vector>

#include "ahoi/browser/importer/chromium/chromium_profile_reader.h"
#include "base/strings/string_util.h"
#include "chrome/common/importer/importer_bridge.h"
#include "chrome/grit/generated_resources.h"
#include "components/user_data_importer/common/imported_bookmark_entry.h"
#include "components/user_data_importer/common/importer_data_types.h"
#include "components/user_data_importer/common/importer_url_row.h"

AhoiChromiumFamilyImporter::AhoiChromiumFamilyImporter() = default;

AhoiChromiumFamilyImporter::~AhoiChromiumFamilyImporter() = default;

void AhoiChromiumFamilyImporter::StartImport(
    const user_data_importer::SourceProfile& source_profile,
    uint16_t items,
    ImporterBridge* bridge) {
  bridge_ = bridge;
  bridge_->NotifyStarted();

  if ((items & user_data_importer::HISTORY) && !cancelled()) {
    bridge_->NotifyItemStarted(user_data_importer::HISTORY);
    std::vector<user_data_importer::ImporterURLRow> rows =
        ahoi::importer::chromium::ReadChromiumHistory(
            source_profile.source_path);
    if (!rows.empty() && !cancelled()) {
      bridge_->SetHistoryItems(
          rows, user_data_importer::VISIT_SOURCE_CHROMIUM_IMPORTED);
    }
    bridge_->NotifyItemEnded(user_data_importer::HISTORY);
  }

  if ((items & user_data_importer::FAVORITES) && !cancelled()) {
    bridge_->NotifyItemStarted(user_data_importer::FAVORITES);
    std::vector<user_data_importer::ImportedBookmarkEntry> bookmarks =
        ahoi::importer::chromium::ReadChromiumBookmarks(
            source_profile.source_path);
    if (!bookmarks.empty() && !cancelled()) {
      const std::u16string folder_name = base::ReplaceStringPlaceholders(
          bridge_->GetLocalizedString(IDS_AHOI_BOOKMARK_GROUP_FROM_BROWSER),
          source_profile.importer_name, /*offset=*/nullptr);
      bridge_->AddBookmarks(bookmarks, folder_name);
    }
    bridge_->NotifyItemEnded(user_data_importer::FAVORITES);
  }

  bridge_->NotifyEnded();
}
