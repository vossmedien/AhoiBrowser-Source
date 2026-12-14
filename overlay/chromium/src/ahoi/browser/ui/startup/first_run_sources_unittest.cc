// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#include <algorithm>
#include <string>

#include "ahoi/browser/importer/chromium/browser_import_sources.h"
#include "ahoi/browser/ui/startup/first_run_flow.h"
#include "testing/gtest/include/gtest/gtest.h"

namespace ahoi::startup {
namespace {

// The first step names a Chromium-family browser exactly as its importer
// does, so the import that opens afterwards is the one for that browser.
TEST(FirstRunSourcesTest, ChromiumFamilyNamesMatchTheImporter) {
  const auto importer_browsers = importer::chromium::ChromiumFamilyBrowsers();
  size_t chromium_family_sources = 0;
  for (const FirstRunSource source : kFirstRunSources) {
    const FirstRunSourceInfo& info = GetFirstRunSourceInfo(source);
    if (info.importer != FirstRunImporter::kChromiumFamily) {
      continue;
    }
    ++chromium_family_sources;
    EXPECT_TRUE(std::ranges::any_of(
        importer_browsers,
        [&info](const importer::chromium::ChromiumFamilyBrowser& browser) {
          return browser.name == info.name;
        }))
        << info.key;
  }
  // Every browser the importer supports is offered in the first step.
  EXPECT_EQ(importer_browsers.size(), chromium_family_sources);
}

}  // namespace
}  // namespace ahoi::startup
