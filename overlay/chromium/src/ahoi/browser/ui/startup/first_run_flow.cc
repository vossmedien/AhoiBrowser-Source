// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#include "ahoi/browser/ui/startup/first_run_flow.h"

namespace ahoi::startup {

namespace {

// Indexed by FirstRunSource.
constexpr std::array<FirstRunSourceInfo, 8> kSourceInfo = {{
    {FirstRunSource::kArc, "arc", u"Arc", FirstRunPresetKind::kArcLike,
     FirstRunImporter::kArc},
    {FirstRunSource::kChrome, "chrome", u"Google Chrome",
     FirstRunPresetKind::kClassic, FirstRunImporter::kChromiumFamily},
    {FirstRunSource::kBrave, "brave", u"Brave", FirstRunPresetKind::kClassic,
     FirstRunImporter::kChromiumFamily},
    {FirstRunSource::kVivaldi, "vivaldi", u"Vivaldi",
     FirstRunPresetKind::kClassic, FirstRunImporter::kChromiumFamily},
    {FirstRunSource::kEdge, "edge", u"Microsoft Edge",
     FirstRunPresetKind::kClassic, FirstRunImporter::kChromiumFamily},
    {FirstRunSource::kSafari, "safari", u"Safari",
     FirstRunPresetKind::kClassic, FirstRunImporter::kChromiumBuiltIn},
    {FirstRunSource::kFirefox, "firefox", u"Firefox",
     FirstRunPresetKind::kClassic, FirstRunImporter::kChromiumBuiltIn},
    // Zen is a sidebar browser with workspaces, like Arc.
    {FirstRunSource::kZen, "zen", u"Zen", FirstRunPresetKind::kArcLike,
     FirstRunImporter::kZen},
}};

constexpr char kImportPageUrl[] = "chrome://settings/importData";
constexpr char kImportSourceQuery[] = "?ahoiSource=";

}  // namespace

const FirstRunSourceInfo& GetFirstRunSourceInfo(FirstRunSource source) {
  return kSourceInfo[static_cast<size_t>(source)];
}

FirstRunPreset GetFirstRunPreset(FirstRunPresetKind kind) {
  switch (kind) {
    case FirstRunPresetKind::kArcLike:
      return {.sidebar_bookmarks_visible = false,
              .continue_last_session = true,
              .auto_peek_from_saved_pages = true,
              .peek_on_shift_click = true};
    case FirstRunPresetKind::kClassic:
      return {.sidebar_bookmarks_visible = true,
              .continue_last_session = false,
              .auto_peek_from_saved_pages = false,
              .peek_on_shift_click = false};
  }
  return {};
}

FirstRunPreset GetFirstRunPreset(FirstRunSource source) {
  return GetFirstRunPreset(GetFirstRunSourceInfo(source).preset);
}

std::string GetFirstRunImportUrl(FirstRunSource source) {
  std::string url = kImportPageUrl;
  url += kImportSourceQuery;
  url += GetFirstRunSourceInfo(source).key;
  return url;
}

bool ShouldShowFirstRun(const FirstRunEligibility& eligibility) {
  return eligibility.is_first_run && eligibility.is_process_startup &&
         eligibility.is_new_profile && eligibility.is_regular_profile &&
         !eligibility.has_explicit_command_line_intent;
}

int FirstRunFlow::step_number() const {
  switch (step_) {
    case FirstRunStep::kSource:
      return 1;
    case FirstRunStep::kPreset:
      return 2;
    case FirstRunStep::kImport:
      return 3;
    case FirstRunStep::kDone:
      return 0;
  }
  return 0;
}

bool FirstRunFlow::ChooseSource(FirstRunSource source) {
  if (step_ != FirstRunStep::kSource) {
    return false;
  }
  source_ = source;
  step_ = FirstRunStep::kPreset;
  return true;
}

bool FirstRunFlow::AcceptPreset() {
  if (step_ != FirstRunStep::kPreset) {
    return false;
  }
  preset_accepted_ = true;
  step_ = FirstRunStep::kImport;
  return true;
}

bool FirstRunFlow::AcceptImport() {
  if (step_ != FirstRunStep::kImport) {
    return false;
  }
  import_accepted_ = true;
  step_ = FirstRunStep::kDone;
  return true;
}

bool FirstRunFlow::Skip() {
  switch (step_) {
    case FirstRunStep::kSource:
    case FirstRunStep::kImport:
      step_ = FirstRunStep::kDone;
      return true;
    case FirstRunStep::kPreset:
      step_ = FirstRunStep::kImport;
      return true;
    case FirstRunStep::kDone:
      return false;
  }
  return false;
}

bool FirstRunFlow::Dismiss() {
  if (step_ == FirstRunStep::kDone) {
    return false;
  }
  step_ = FirstRunStep::kDone;
  return true;
}

}  // namespace ahoi::startup
