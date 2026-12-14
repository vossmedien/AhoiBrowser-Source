// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#include "ahoi/browser/control/handlers/window_snapshot.h"

#include <cstdint>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "base/base64.h"
#include "base/functional/bind.h"
#include "build/build_config.h"
#include "testing/gtest/include/gtest/gtest.h"
#include "third_party/skia/include/core/SkBitmap.h"
#include "third_party/skia/include/core/SkColor.h"
#include "ui/gfx/codec/png_codec.h"

namespace ahoi::control {
namespace {

// Every error path before the copy request answers on the calling stack, so the
// result is there when WindowSnapshot returns.
std::optional<ControlResult> Snapshot(const ControlParams& params) {
  std::optional<ControlResult> answer;
  WindowSnapshot(nullptr, params,
                 base::BindOnce(
                     [](std::optional<ControlResult>* out,
                        ControlResult result) { *out = std::move(result); },
                     &answer));
  return answer;
}

SkBitmap SolidBitmap(int width, int height, SkColor color) {
  SkBitmap bitmap;
  bitmap.allocN32Pixels(width, height);
  bitmap.eraseColor(color);
  return bitmap;
}

TEST(WindowSnapshotTest, PngIsTheOnlyFormat) {
  EXPECT_FALSE(ValidateWindowSnapshotParams(ControlParams()));

  ControlParams png;
  png.Set("format", "png");
  png.Set("windowId", "5b0d7b1e-6f0f-4d0c-9d5e-0c7f3f1f5a11");
  EXPECT_FALSE(ValidateWindowSnapshotParams(png));

  ControlParams jpeg;
  jpeg.Set("format", "jpeg");
  std::optional<ControlResult> rejected = ValidateWindowSnapshotParams(jpeg);
  ASSERT_TRUE(rejected);
  EXPECT_FALSE(rejected->ok);
  EXPECT_EQ("invalid_params", rejected->error_code);

  ControlParams numeric_format;
  numeric_format.Set("format", 1);
  rejected = ValidateWindowSnapshotParams(numeric_format);
  ASSERT_TRUE(rejected);
  EXPECT_EQ("invalid_params", rejected->error_code);
}

// A `windowId` of the wrong type must not fall back to the caller's window.
TEST(WindowSnapshotTest, AWindowIdOfTheWrongTypeIsRejected) {
  ControlParams params;
  params.Set("windowId", 7);
  std::optional<ControlResult> rejected = ValidateWindowSnapshotParams(params);
  ASSERT_TRUE(rejected);
  EXPECT_EQ("invalid_params", rejected->error_code);
}

TEST(WindowSnapshotTest, AMissingWindowIsNotFound) {
  std::optional<ControlResult> answer = Snapshot(ControlParams());
  ASSERT_TRUE(answer);
  EXPECT_FALSE(answer->ok);
  EXPECT_EQ("not_found", answer->error_code);
}

TEST(WindowSnapshotTest, AParameterErrorIsReportedBeforeTheWindow) {
  ControlParams params;
  params.Set("format", "jpeg");
  std::optional<ControlResult> answer = Snapshot(params);
  ASSERT_TRUE(answer);
  EXPECT_EQ("invalid_params", answer->error_code);
}

TEST(WindowSnapshotTest, ARasterBecomesThePublishedResult) {
  const ControlResult result = BuildWindowSnapshotResult(
      "window-a", SolidBitmap(4, 3, SK_ColorBLUE));
  ASSERT_TRUE(result.ok) << result.error_message;
  ASSERT_TRUE(result.value.FindString("windowId"));
  EXPECT_EQ("window-a", *result.value.FindString("windowId"));
  EXPECT_EQ(4, result.value.FindInt("width"));
  EXPECT_EQ(3, result.value.FindInt("height"));
#if BUILDFLAG(IS_MAC)
  // #93: the native material below the compositor is not in the picture, and
  // the answer says so.
  ASSERT_TRUE(result.value.FindString("nativeMaterial"));
  EXPECT_EQ("omitted", *result.value.FindString("nativeMaterial"));
  EXPECT_EQ(5u, result.value.size());
#else
  // Exactly the four published members.
  EXPECT_EQ(4u, result.value.size());
#endif

  const std::string* encoded = result.value.FindString("dataBase64");
  ASSERT_TRUE(encoded);
  std::optional<std::vector<uint8_t>> png = base::Base64Decode(*encoded);
  ASSERT_TRUE(png);
  const SkBitmap decoded = gfx::PNGCodec::Decode(*png);
  ASSERT_FALSE(decoded.isNull());
  EXPECT_EQ(4, decoded.width());
  EXPECT_EQ(3, decoded.height());
  EXPECT_EQ(SK_ColorBLUE, decoded.getColor(2, 1));
}

TEST(WindowSnapshotTest, NoPixelsIsAFailedJob) {
  const ControlResult result =
      BuildWindowSnapshotResult("window-a", SkBitmap());
  EXPECT_FALSE(result.ok);
  EXPECT_EQ("job_failed", result.error_code);
}

// A picture the protocol cannot carry in one message is an error, never a
// truncated or silently scaled answer.
TEST(WindowSnapshotTest, APictureBeyondTheMessageLimitIsAFailedJob) {
  SkBitmap noise;
  noise.allocN32Pixels(1200, 1200);
  uint32_t state = 0x2545f491u;
  for (int y = 0; y < noise.height(); ++y) {
    for (int x = 0; x < noise.width(); ++x) {
      // xorshift32: every byte of the opaque pixel is incompressible.
      state ^= state << 13;
      state ^= state >> 17;
      state ^= state << 5;
      *noise.getAddr32(x, y) = state | 0xff000000u;
    }
  }
  const ControlResult result = BuildWindowSnapshotResult("window-a", noise);
  EXPECT_FALSE(result.ok);
  EXPECT_EQ("job_failed", result.error_code);
  EXPECT_TRUE(result.value.empty());
}

}  // namespace
}  // namespace ahoi::control
