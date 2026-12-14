// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#include "ahoi/browser/importer/chromium/browser_import_sources.h"

#import <AppKit/AppKit.h>

#include <string>

#include "base/strings/sys_string_conversions.h"

namespace ahoi::importer::chromium {

bool IsApplicationInstalled(std::string_view bundle_id) {
  @autoreleasepool {
    NSString* identifier = base::SysUTF8ToNSString(std::string(bundle_id));
    return [NSWorkspace.sharedWorkspace
               URLForApplicationWithBundleIdentifier:identifier] != nil;
  }
}

}  // namespace ahoi::importer::chromium
