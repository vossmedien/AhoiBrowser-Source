// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#ifndef AHOI_BROWSER_UI_STARTUP_FIRST_RUN_FLOW_H_
#define AHOI_BROWSER_UI_STARTUP_FIRST_RUN_FLOW_H_

#include <array>
#include <optional>
#include <string>
#include <string_view>

// The first-run setup without any UI or browser dependency: who sees it, the
// order of its steps, and what each previous browser maps to. See
// FIRST_RUN_CONCEPT.md. This file uses the standard library only so the rules
// stay testable on their own.

namespace ahoi::startup {

// The browser the user comes from, in the order the first step offers them.
enum class FirstRunSource {
  kArc,
  kChrome,
  kBrave,
  kVivaldi,
  kEdge,
  kSafari,
  kFirefox,
  kZen,
};

inline constexpr std::array<FirstRunSource, 8> kFirstRunSources = {
    FirstRunSource::kArc,     FirstRunSource::kChrome,
    FirstRunSource::kBrave,   FirstRunSource::kVivaldi,
    FirstRunSource::kEdge,    FirstRunSource::kSafari,
    FirstRunSource::kFirefox, FirstRunSource::kZen,
};

// Two sets of defaults: one for people used to a sidebar browser, one for
// people used to a classic tab strip.
enum class FirstRunPresetKind {
  kArcLike,
  kClassic,
};

// The settings a preset writes. FIRST_RUN_CONCEPT.md documents each value.
struct FirstRunPreset {
  // Bookmarks section of the sidebar.
  bool sidebar_bookmarks_visible = true;
  // True: every start continues the last session. False: the product default
  // (ask at start) is left untouched.
  bool continue_last_session = false;
  // A link leaving a saved page opens as a preview.
  bool auto_peek_from_saved_pages = true;
  // Shift-click previews a link instead of opening a new window.
  bool peek_on_shift_click = true;

  friend bool operator==(const FirstRunPreset&,
                         const FirstRunPreset&) = default;
};

// The existing importer that handles a source. All of them are reached
// through the standard import surface, chrome://settings/importData.
enum class FirstRunImporter {
  // importer/arc: preview, then two confirmations.
  kArc,
  // importer/chromium: bookmarks and history of Chrome, Brave, Vivaldi, Edge.
  kChromiumFamily,
  // importer/zen.
  kZen,
  // Chromium's own Safari and Firefox importers.
  kChromiumBuiltIn,
};

struct FirstRunSourceInfo {
  FirstRunSource source;
  // Stable ASCII key; the `ahoiSource` query value of the import page.
  std::string_view key;
  // Brand name, not translated. For the Chromium family it equals the name
  // importer/chromium gives the source (first_run_sources_unittest.cc).
  std::u16string_view name;
  FirstRunPresetKind preset;
  FirstRunImporter importer;
};

const FirstRunSourceInfo& GetFirstRunSourceInfo(FirstRunSource source);
FirstRunPreset GetFirstRunPreset(FirstRunPresetKind kind);
FirstRunPreset GetFirstRunPreset(FirstRunSource source);

// The import page with the chosen source preselected.
std::string GetFirstRunImportUrl(FirstRunSource source);

struct FirstRunEligibility {
  // Chromium found no first-run sentinel: the data directory was empty.
  bool is_first_run = false;
  // The browser process is starting, not opening a later window.
  bool is_process_startup = false;
  // The profile directory was created by this launch.
  bool is_new_profile = false;
  // Not incognito, guest or a system profile.
  bool is_regular_profile = false;
  // The launch names what to open (a URL, a file, an app). It gets exactly
  // that, without a setup dialog in front.
  bool has_explicit_command_line_intent = false;
};

// The setup appears once, for the first window of an empty data directory.
bool ShouldShowFirstRun(const FirstRunEligibility& eligibility);

enum class FirstRunStep {
  // 1: which browser did you use?
  kSource,
  // 2: apply the defaults matching that browser?
  kPreset,
  // 3: open the import for that browser?
  kImport,
  kDone,
};

inline constexpr int kFirstRunStepCount = 3;

// The order of the steps. Every step can be skipped; dismissing a step ends
// the whole setup. A transition that does not belong to the current step
// changes nothing and returns false.
class FirstRunFlow {
 public:
  FirstRunFlow() = default;

  FirstRunStep step() const { return step_; }
  // 1-based number of the current step; 0 once the setup is done.
  int step_number() const;

  // Step 1 answered.
  bool ChooseSource(FirstRunSource source);
  // Step 2 accepted: the caller applies `GetFirstRunPreset(*source())`.
  bool AcceptPreset();
  // Step 3 accepted: the caller opens `GetFirstRunImportUrl(*source())`.
  bool AcceptImport();
  // Skips the current step. Skipping the first step ends the setup, because
  // the later steps have nothing to work with.
  bool Skip();
  // The step was closed or its window went away: nothing further happens.
  bool Dismiss();

  std::optional<FirstRunSource> source() const { return source_; }
  bool preset_accepted() const { return preset_accepted_; }
  bool import_accepted() const { return import_accepted_; }

 private:
  FirstRunStep step_ = FirstRunStep::kSource;
  std::optional<FirstRunSource> source_;
  bool preset_accepted_ = false;
  bool import_accepted_ = false;
};

}  // namespace ahoi::startup

#endif  // AHOI_BROWSER_UI_STARTUP_FIRST_RUN_FLOW_H_
