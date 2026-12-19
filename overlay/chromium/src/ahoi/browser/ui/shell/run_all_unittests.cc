// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#include "base/check.h"
#include "base/files/file_path.h"
#include "base/path_service.h"
#include "mojo/core/embedder/embedder.h"
#include "ui/base/resource/resource_bundle.h"
#include "ui/base/resource/resource_scale_factor.h"
#include "ui/views/views_test_suite.h"

namespace {

// The domain pill labels its copy control with a Chrome string, so the suite
// loads the generated en-US pack next to Views' test resources (as the
// privacy mode suite does).
class NavigationSurfaceViewsTestSuite final : public views::ViewsTestSuite {
 public:
  using views::ViewsTestSuite::ViewsTestSuite;

 protected:
  void Initialize() override {
    views::ViewsTestSuite::Initialize();
    base::FilePath executable_dir;
    CHECK(base::PathService::Get(base::DIR_EXE, &executable_dir));
    ui::ResourceBundle::GetSharedInstance().AddDataPackFromPath(
        executable_dir.AppendASCII("gen/chrome/generated_resources_en-US.pak"),
        ui::kScaleFactorNone);
  }
};

}  // namespace

// Same as Chromium's views_unittests main: since M155 the compositor test
// paths reach Mojo, which must be initialized before the suite starts.
int main(int argc, char** argv) {
  mojo::core::Init();
  return NavigationSurfaceViewsTestSuite(argc, argv).RunTests();
}
