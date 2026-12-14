// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#ifndef CHROME_UTILITY_IMPORTER_AHOI_CHROMIUM_FAMILY_IMPORTER_H_
#define CHROME_UTILITY_IMPORTER_AHOI_CHROMIUM_FAMILY_IMPORTER_H_

#include <stdint.h>

#include "chrome/utility/importer/importer.h"

// Imports bookmarks and browsing history from one profile of a
// Chromium-family browser (Chrome, Brave, Vivaldi, Edge). The source profile
// is only read; its History database is read from a private copy.
class AhoiChromiumFamilyImporter : public Importer {
 public:
  AhoiChromiumFamilyImporter();
  AhoiChromiumFamilyImporter(const AhoiChromiumFamilyImporter&) = delete;
  AhoiChromiumFamilyImporter& operator=(const AhoiChromiumFamilyImporter&) =
      delete;

  void StartImport(const user_data_importer::SourceProfile& source_profile,
                   uint16_t items,
                   ImporterBridge* bridge) override;

 private:
  ~AhoiChromiumFamilyImporter() override;
};

#endif  // CHROME_UTILITY_IMPORTER_AHOI_CHROMIUM_FAMILY_IMPORTER_H_
