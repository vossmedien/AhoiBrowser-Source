// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#include "ahoi/test/source_root.h"

#include "base/base_paths.h"
#include "base/check.h"
#include "base/environment.h"
#include "base/path_service.h"

namespace ahoi::test {

base::FilePath SourceRoot() {
  if (const auto root =
          base::Environment::Create()->GetVar("AHOI_TEST_SOURCE_ROOT")) {
    const base::FilePath path(*root);
    CHECK(path.IsAbsolute());
    return path;
  }
  return base::PathService::CheckedGet(base::DIR_SRC_TEST_DATA_ROOT);
}

}  // namespace ahoi::test
