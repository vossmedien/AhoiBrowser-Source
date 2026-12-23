// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#include "ahoi/browser/live_preview/tab_picture_capturer.h"
#include "testing/gtest/include/gtest/gtest.h"

namespace ahoi::live_preview {
namespace {

TEST(TabPictureSizeTest, KeepsProportionsAndNeverEnlarges) {
  EXPECT_EQ(gfx::Size(800, 600), PictureSizeFor(gfx::Size(800, 600)));
  EXPECT_EQ(gfx::Size(1920, 1200), PictureSizeFor(gfx::Size(3840, 2400)));
  EXPECT_EQ(gfx::Size(1920, 960), PictureSizeFor(gfx::Size(3840, 1920)));
  EXPECT_TRUE(PictureSizeFor(gfx::Size()).IsEmpty());
}

}  // namespace
}  // namespace ahoi::live_preview
