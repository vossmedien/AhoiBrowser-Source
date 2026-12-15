// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#ifndef AHOI_TEST_SOURCE_ROOT_H_
#define AHOI_TEST_SOURCE_ROOT_H_

#include "base/files/file_path.h"

namespace ahoi::test {

// The Chromium source root that holds the test data. macOS derives it from the
// executable, which is wrong for our output directory outside the source tree
// and ignores CR_SOURCE_ROOT, so AHOI_TEST_SOURCE_ROOT names it, as in
// browser_tests_main.cc.
base::FilePath SourceRoot();

}  // namespace ahoi::test

#endif  // AHOI_TEST_SOURCE_ROOT_H_
