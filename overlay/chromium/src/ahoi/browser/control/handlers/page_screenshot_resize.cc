// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#include "ahoi/browser/control/handlers/page_screenshot_resize.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <iterator>
#include <string>
#include <utility>

#include "base/base64.h"
#include "base/containers/span.h"
#include "skia/ext/image_operations.h"
#include "third_party/skia/include/core/SkBitmap.h"
#include "ui/gfx/codec/png_codec.h"

namespace ahoi::control {
namespace {

constexpr size_t kMaxSourcePngBytes = 16 * 1024 * 1024;
constexpr uint64_t kMaxSourcePixels = 64ULL * 1024 * 1024;
constexpr int kMaxScreenshotWidth = 16384;
constexpr size_t kMinScreenshotBytes = 1024;
constexpr int kMaxEncodeAttempts = 8;

bool HasSafePixelCount(int width, int height) {
  return width > 0 && height > 0 &&
         static_cast<uint64_t>(width) * height <= kMaxSourcePixels;
}

int ScaleDimension(int dimension, double scale) {
  return std::clamp(static_cast<int>(std::floor(dimension * scale)), 1,
                    dimension);
}

}  // namespace

std::optional<ControlResult> ReadPageScreenshotOptions(
    const ControlParams& params,
    PageScreenshotOptions* options) {
  if (!options) {
    return ControlResult::Error("internal", "screenshot options are unavailable");
  }
  if (params.contains("maxWidth")) {
    const std::optional<int> max_width = params.FindInt("maxWidth");
    if (!max_width || *max_width < 1 || *max_width > kMaxScreenshotWidth) {
      return ControlResult::Error(
          "invalid_params", "maxWidth must be an integer from 1 to 16384");
    }
    options->max_width = *max_width;
  }
  if (params.contains("maxBytes")) {
    const std::optional<int> max_bytes = params.FindInt("maxBytes");
    if (!max_bytes || *max_bytes < static_cast<int>(kMinScreenshotBytes) ||
        *max_bytes > static_cast<int>(kMaxPageScreenshotBytes)) {
      return ControlResult::Error(
          "invalid_params", "maxBytes must be an integer from 1024 to 3000000");
    }
    options->max_bytes = *max_bytes;
  }
  return std::nullopt;
}

std::optional<PageScreenshotSize> ReadPngSize(base::span<const uint8_t> bytes) {
  constexpr uint8_t kPngSignature[] = {0x89, 0x50, 0x4E, 0x47,
                                       0x0D, 0x0A, 0x1A, 0x0A};
  if (bytes.size() < 24 ||
      !std::equal(std::begin(kPngSignature), std::end(kPngSignature),
                  bytes.begin()) ||
      bytes[12] != 'I' || bytes[13] != 'H' || bytes[14] != 'D' ||
      bytes[15] != 'R') {
    return std::nullopt;
  }
  const auto read = [&bytes](size_t offset) {
    return (static_cast<uint32_t>(bytes[offset]) << 24) |
           (static_cast<uint32_t>(bytes[offset + 1]) << 16) |
           (static_cast<uint32_t>(bytes[offset + 2]) << 8) | bytes[offset + 3];
  };
  const uint32_t width = read(16);
  const uint32_t height = read(20);
  if (width == 0 || height == 0 || width > 0x7FFFFFFF ||
      height > 0x7FFFFFFF) {
    return std::nullopt;
  }
  return PageScreenshotSize{static_cast<int>(width), static_cast<int>(height)};
}

std::optional<ProcessedPageScreenshot> ProcessPageScreenshotPng(
    std::vector<uint8_t> png,
    const PageScreenshotOptions& options,
    std::string* error) {
  if (png.empty() || png.size() > kMaxSourcePngBytes) {
    *error = "the screenshot source exceeds the 16 MiB processing limit";
    return std::nullopt;
  }
  const std::optional<PageScreenshotSize> source_size = ReadPngSize(png);
  if (!source_size ||
      !HasSafePixelCount(source_size->width, source_size->height)) {
    *error = "the screenshot has invalid or excessively large dimensions";
    return std::nullopt;
  }
  const bool resize_width =
      options.max_width > 0 && source_size->width > options.max_width;
  if (!resize_width && png.size() <= options.max_bytes) {
    return ProcessedPageScreenshot{std::move(png), source_size->width,
                                   source_size->height};
  }
  SkBitmap bitmap = gfx::PNGCodec::Decode(base::span(png));
  if (bitmap.isNull() || !HasSafePixelCount(bitmap.width(), bitmap.height())) {
    *error = "the screenshot has invalid or excessively large dimensions";
    return std::nullopt;
  }
  if (options.max_width > 0 && bitmap.width() > options.max_width) {
    const double scale = static_cast<double>(options.max_width) / bitmap.width();
    bitmap = skia::ImageOperations::Resize(
        bitmap, skia::ImageOperations::RESIZE_BETTER, options.max_width,
        ScaleDimension(bitmap.height(), scale));
    if (bitmap.isNull()) {
      *error = "screenshot resizing failed";
      return std::nullopt;
    }
  }
  for (int attempt = 0; attempt < kMaxEncodeAttempts; ++attempt) {
    std::optional<std::vector<uint8_t>> encoded =
        gfx::PNGCodec::EncodeBGRASkBitmap(bitmap, /*discard_transparency=*/false);
    if (!encoded || encoded->empty()) {
      *error = "PNG encoding failed";
      return std::nullopt;
    }
    if (encoded->size() <= options.max_bytes) {
      return ProcessedPageScreenshot{std::move(*encoded), bitmap.width(),
                                     bitmap.height()};
    }
    if (bitmap.width() == 1 && bitmap.height() == 1) {
      break;
    }
    // PNG compression varies with page pixels. A conservative square-root
    // reduction preserves the complete frame while converging on the byte cap.
    const double scale = std::min(
        0.9, std::sqrt(static_cast<double>(options.max_bytes) / encoded->size()) *
                 0.95);
    const int width = ScaleDimension(bitmap.width(), scale);
    const int height = ScaleDimension(bitmap.height(), scale);
    if (width == bitmap.width() && height == bitmap.height()) {
      *error = "the screenshot cannot be reduced further within the byte limit";
      return std::nullopt;
    }
    bitmap = skia::ImageOperations::Resize(bitmap,
                                            skia::ImageOperations::RESIZE_BETTER,
                                            width, height);
    if (bitmap.isNull()) {
      *error = "screenshot resizing failed";
      return std::nullopt;
    }
  }
  *error = "the screenshot cannot fit within the requested byte limit";
  return std::nullopt;
}

ControlResult BuildPageScreenshotResult(std::string encoded,
                                        const PageScreenshotOptions& options) {
  if (encoded.size() > ((kMaxSourcePngBytes + 2) / 3) * 4) {
    return ControlResult::Error(
        "job_failed", "source exceeds 16 MiB, use qa.capture with a CSS clip");
  }
  std::optional<std::vector<uint8_t>> png = base::Base64Decode(encoded);
  if (!png || png->empty()) {
    return ControlResult::Error("job_failed", "invalid screenshot base64");
  }
  std::string error;
  std::optional<ProcessedPageScreenshot> processed =
      ProcessPageScreenshotPng(std::move(*png), options, &error);
  if (!processed) {
    return ControlResult::Error("job_failed", std::move(error));
  }
  base::DictValue result;
  result.Set("dataBase64", base::Base64Encode(processed->png));
  result.Set("width", processed->width);
  result.Set("height", processed->height);
  return ControlResult::Success(std::move(result));
}

}  // namespace ahoi::control
