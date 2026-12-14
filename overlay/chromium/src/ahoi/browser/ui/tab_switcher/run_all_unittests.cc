// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#include "mojo/core/embedder/embedder.h"
#include "ui/views/views_test_suite.h"

// TabSwitcherViewTest shows a widget. Without the views test suite the
// compositor has no GL implementation and the first Show() DCHECKs.
int main(int argc, char** argv) {
  mojo::core::Init();
  return views::ViewsTestSuite(argc, argv).RunTests();
}
