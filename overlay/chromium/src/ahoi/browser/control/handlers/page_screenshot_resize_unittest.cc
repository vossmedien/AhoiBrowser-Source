// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#include "ahoi/browser/control/handlers/page_screenshot_resize.h"

#include <cstdint>
#include <optional>
#include <string>
#include <vector>

#include "base/check.h"
#include "third_party/skia/include/core/SkBitmap.h"
#include "testing/gtest/include/gtest/gtest.h"
#include "ui/gfx/codec/png_codec.h"

namespace ahoi::control {
namespace {

std::vector<uint8_t> NoisyPng(int width, int height) {
  SkBitmap bitmap;
  CHECK(bitmap.tryAllocN32Pixels(width, height));
  uint32_t state = 0x9e3779b9;
  for (int y = 0; y < height; ++y) {
    for (int x = 0; x < width; ++x) {
      state = state * 1664525u + 1013904223u;
      *bitmap.getAddr32(x, y) = 0xFF000000u | (state & 0x00FFFFFFu);
    }
  }
  std::optional<std::vector<uint8_t>> encoded =
      gfx::PNGCodec::EncodeBGRASkBitmap(bitmap, /*discard_transparency=*/false);
  CHECK(encoded.has_value());
  return std::move(*encoded);
}

TEST(PageScreenshotResizeTest, LeavesAPreboundedPngByteForByte) {
  const std::vector<uint8_t> source = NoisyPng(64, 32);
  ASSERT_LT(source.size(), kMaxPageScreenshotBytes);

  std::string error;
  std::optional<ProcessedPageScreenshot> result = ProcessPageScreenshotPng(
      source, PageScreenshotOptions(), &error);

  ASSERT_TRUE(result.has_value()) << error;
  EXPECT_EQ(source, result->png);
  EXPECT_EQ(64, result->width);
  EXPECT_EQ(32, result->height);
}

TEST(PageScreenshotResizeTest, ReducesLargeRetinaPngWithoutCropping) {
  const std::vector<uint8_t> source = NoisyPng(1600, 1200);
  ASSERT_GT(source.size(), kMaxPageScreenshotBytes);

  std::string error;
  std::optional<ProcessedPageScreenshot> result = ProcessPageScreenshotPng(
      source, PageScreenshotOptions(), &error);

  ASSERT_TRUE(result.has_value()) << error;
  EXPECT_LE(result->png.size(), kMaxPageScreenshotBytes);
  EXPECT_LT(result->width, 1600);
  EXPECT_LT(result->height, 1200);
  EXPECT_NEAR(static_cast<double>(result->width) / result->height,
              1600.0 / 1200.0, 0.01);
}

TEST(PageScreenshotResizeTest, WidthLimitKeepsTheWholeFrame) {
  std::string error;
  PageScreenshotOptions options;
  options.max_width = 100;
  std::optional<ProcessedPageScreenshot> result = ProcessPageScreenshotPng(
      NoisyPng(400, 200), options, &error);

  ASSERT_TRUE(result.has_value()) << error;
  EXPECT_EQ(100, result->width);
  EXPECT_EQ(50, result->height);
}

TEST(PageScreenshotResizeTest, InvalidPngIsRejectedBeforeDecode) {
  std::string error;
  EXPECT_FALSE(ProcessPageScreenshotPng({0x89, 0x50, 0x4e, 0x47},
                                        PageScreenshotOptions(), &error));
  EXPECT_EQ("the screenshot has invalid or excessively large dimensions", error);
}

TEST(PageScreenshotResizeTest, LimitsMustFitTheProtocolBudget) {
  ControlParams params;
  params.Set("maxBytes", 3'000'001);
  PageScreenshotOptions options;
  std::optional<ControlResult> error =
      ReadPageScreenshotOptions(params, &options);
  ASSERT_TRUE(error.has_value());
  EXPECT_EQ("invalid_params", error->error_code);
}

}  // namespace
}  // namespace ahoi::control
