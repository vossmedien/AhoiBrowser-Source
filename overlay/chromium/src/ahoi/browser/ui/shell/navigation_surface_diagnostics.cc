// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#include "ahoi/browser/ui/shell/navigation_surface_diagnostics.h"

#include <cstdint>
#include <optional>
#include <utility>

#include "base/command_line.h"
#include "base/files/file_path.h"
#include "base/files/file_util.h"
#include "base/functional/bind.h"
#include "base/location.h"
#include "base/strings/string_number_conversions.h"
#include "base/task/thread_pool.h"

namespace ahoi {
namespace {

constexpr int64_t kMaximumLogBytes = 256 * 1024;

void AppendOnBlockingSequence(std::string line) {
  const base::FilePath directory = base::GetHomeDir()
                                       .Append("Library")
                                       .Append("Logs")
                                       .Append("AhoiBrowser");
  if (!base::CreateDirectory(directory)) {
    return;
  }
  const base::FilePath file = directory.Append("navigation-surface.log");
  const std::optional<int64_t> size = base::GetFileSize(file);
  if (size && *size > kMaximumLogBytes) {
    base::DeleteFile(file);
  }
  line.push_back('\n');
  base::AppendToFile(file, line);
}

}  // namespace

std::string_view NavigationSurfaceReasonName(
    NavigationSurfaceState::Reason reason) {
  using Reason = NavigationSurfaceState::Reason;
  switch (reason) {
    case Reason::kRevealNotchHover:
      return "hover";
    case Reason::kKeyboardOrOmniboxFocus:
      return "focus";
    case Reason::kToolbarBubble:
      return "toolbar-bubble";
    case Reason::kPermissionPrompt:
      return "permission-prompt";
    case Reason::kAuthPrompt:
      return "modal-prompt";
    case Reason::kActiveDrag:
      return "drag";
    case Reason::kFullscreen:
      return "fullscreen";
    case Reason::kCommandHeld:
      return "command-held";
    case Reason::kCommandToggled:
      return "command-toggled";
    case Reason::kFullscreenShortcut:
      return "fullscreen-shortcut";
    case Reason::kCount:
      break;
  }
  return "unknown";
}

void AppendNavigationSurfaceDiagnostic(std::string line) {
  base::ThreadPool::PostTask(
      FROM_HERE,
      {base::MayBlock(), base::TaskPriority::BEST_EFFORT,
       base::TaskShutdownBehavior::CONTINUE_ON_SHUTDOWN},
      base::BindOnce(&AppendOnBlockingSequence, std::move(line)));
}

bool TracesNavigationMotion() {
  static const bool traces = base::CommandLine::ForCurrentProcess()->HasSwitch(
      kTraceNavigationMotionSwitch);
  return traces;
}

bool TracesCommandKey() {
  static const bool traces =
      base::CommandLine::ForCurrentProcess()->HasSwitch(kTraceCommandKeySwitch);
  return traces;
}

int NavigationMotionSlowdown() {
  static const int slowdown = [] {
    int factor = 1;
    if (!base::StringToInt(
            base::CommandLine::ForCurrentProcess()->GetSwitchValueASCII(
                kNavigationMotionSlowdownSwitch),
            &factor) ||
        factor < 2 || factor > 50) {
      return 1;
    }
    return factor;
  }();
  return slowdown;
}

}  // namespace ahoi
