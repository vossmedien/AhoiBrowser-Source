// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#ifndef AHOI_BROWSER_CONTROL_HANDLERS_PAGE_SCREENSHOT_RESIZE_H_
#define AHOI_BROWSER_CONTROL_HANDLERS_PAGE_SCREENSHOT_RESIZE_H_

#include <cstddef>
#include <optional>
#include <string>
#include <vector>

#include "ahoi/browser/control/control_types.h"
#include "base/containers/span.h"

namespace ahoi::control {

// ACP replies have a 4 MiB frame limit. The base64 representation and response
// envelope need headroom, so page screenshots are bounded below that limit.
constexpr size_t kMaxPageScreenshotBytes = 3'000'000;

struct PageScreenshotOptions {
  int max_width = 0;
  size_t max_bytes = kMaxPageScreenshotBytes;
};

struct PageScreenshotSize {
  int width = 0;
  int height = 0;
};

struct ProcessedPageScreenshot {
  std::vector<uint8_t> png;
  int width = 0;
  int height = 0;
};

// Validates optional page.screenshot limits. `maxWidth` keeps the entire frame
// and `maxBytes` bounds the encoded PNG; neither crops or changes the CDP frame.
std::optional<ControlResult> ReadPageScreenshotOptions(
    const ControlParams& params,
    PageScreenshotOptions* options);

std::optional<PageScreenshotSize> ReadPngSize(base::span<const uint8_t> bytes);

// Decodes a CDP PNG, reduces it only when a requested bound needs it, and
// re-encodes it as PNG. Pure and thread-safe: callers run this off the UI
// sequence after the DevTools reply.
std::optional<ProcessedPageScreenshot> ProcessPageScreenshotPng(
    std::vector<uint8_t> png,
    const PageScreenshotOptions& options,
    std::string* error);

// Encodes the processed PNG for ACP/1 after all image work. The caller can run
// this entirely on the ThreadPool and reply to the client with its result.
ControlResult BuildPageScreenshotResult(std::string encoded,
                                        const PageScreenshotOptions& options);

}  // namespace ahoi::control

#endif  // AHOI_BROWSER_CONTROL_HANDLERS_PAGE_SCREENSHOT_RESIZE_H_
