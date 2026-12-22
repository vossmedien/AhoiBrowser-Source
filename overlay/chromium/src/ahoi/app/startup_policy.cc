// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#include "ahoi/app/startup_policy.h"

#include <array>
#include <string>
#include <string_view>
#include <vector>

#include "base/base_switches.h"
#include "base/command_line.h"
#include "base/feature_list.h"
#include "base/strings/string_util.h"
#include "build/build_config.h"

namespace ahoi::startup {
namespace {

// AhoiBrowser v1 intentionally has no AI platform. Keep the product policy at
// the earliest startup boundary so Finch, field trials, or hostile command-line
// enables cannot silently reactivate background account/AI traffic.
constexpr auto kProductDisabledFeatures = std::to_array<std::string_view>({
    "AimEnabled",
    "AimServerEligibilityEnabled",
    "AimServerRequestOnStartupEnabled",
    "AimServerRequestOnIdentityChangeEnabled",
    "ContextualTasks",
    "ContextualTasksSidePanel",
    "ContextualTasksContext",
    "OptimizationHints",
    "OptimizationHintsFetchingSRP",
    "OptimizationGuideModelExecution",
    "OptimizationGuideManifestBroker",
    "ModelQualityLogging",
    // M159 can replace these bundled extensions through the component updater.
    "AimEligibilityComponentExtension",
    "NtpComponentExtension",
    // M159 ships the embeddings web API as an origin trial that downloads a
    // Gemma model; the passage embedder is the remaining history-search model.
    "PassageEmbedder",
    "AIEmbeddingsAPI",
    "AIPromptAPI",
    "AIProofreadingAPI",
    "AIRewriterAPI",
    "AISummarizationAPI",
    "AIWriterAPI",
    // Chromium's browser-integrated cloud dictation is separate from macOS
    // Dictation and VoiceOver. Ahoi does not expose it.
    "Dictation",
    "DictationPressAndHold",
    // Gemini in Chrome (Glic), its browser actor and Google's AI Mode
    // workspace control. With them gone Settings no longer offers the
    // "AI innovations" page (user report, 13 October 2026).
    "Glic",
    "GlicRollout",
    "GlicActor",
    // M157 loads the "Gemini in Chrome" component extension whenever its
    // private API is on (enabled by default), independent of "Glic".
    "ApiGlicPrivate",
    "GoogleSearchAiModeWorkspace",
    // M156 Skills (saved Gemini prompts) and its Google skills service; it
    // alone kept the "AI innovations" settings page visible (user report,
    // 25 October 2026).
    "SkillsEnabled",
    "SkillsServiceApi",
    // The AI Mode composebox and Google account bar on the New Tab Page, and
    // the downloaded on-device omnibox model. Google Lens stays available but
    // off by default through the profile pref defaults (decision D1').
    "NtpComposebox",
    "NtpOneGoogleBar",
    "OmniboxOnDeviceHeadProviderIncognito",
    "OmniboxOnDeviceHeadProviderNonIncognito",
});

// Ahoi exposes Chromium's native split-tab surface as a first-class product
// feature. Keep it enabled at the same early boundary as the deny-list above;
// otherwise the toolbar can expose split actions while the underlying tab
// model still runs with the upstream default-disabled feature state.
// UseSCContentSharingPicker lets getDisplayMedia() use the macOS system
// picker, which needs no Screen Recording permission on macOS 15+ (Crest
// b76bdf46); the feature only exists on macOS and is inert elsewhere.
// Chromium's browser-initiated Auto-PiP also supports players without a site's
// enterpictureinpicture handler. Its native media eligibility and per-site
// Ask/Allow/Block setting still govern entry; this grants no permission.
// MenuSimplification turns on Chromium's new macOS menu icon scheme, which is
// what lets native context menus draw the vector icons a model provides at all
// (ui/menus/cocoa/menu_controller.mm only uses them for the new scheme).
constexpr auto kProductEnabledFeatures = std::to_array<std::string_view>({
    "SplitViewHorizontal",
    "UseSCContentSharingPicker",
    "BrowserInitiatedAutomaticPictureInPicture",
    "MenuSimplification",
});

std::string_view FeatureName(std::string_view entry) {
  if (entry.starts_with('*')) {
    entry.remove_prefix(1);
  }
  const size_t separator = entry.find_first_of("<:");
  return entry.substr(0, separator);
}

bool IsProductDisabledFeature(std::string_view entry) {
  const std::string_view name = FeatureName(entry);
  for (std::string_view disabled : kProductDisabledFeatures) {
    if (name == disabled) {
      return true;
    }
  }
  return false;
}

bool IsProductEnabledFeature(std::string_view entry) {
  const std::string_view name = FeatureName(entry);
  for (std::string_view enabled : kProductEnabledFeatures) {
    if (name == enabled) {
      return true;
    }
  }
  return false;
}

std::vector<std::string> ReadFeatureSwitch(
    const base::CommandLine& command_line,
    std::string_view switch_name) {
  std::vector<std::string> result;
  for (std::string_view feature : base::FeatureList::SplitFeatureListString(
           command_line.GetSwitchValueASCII(switch_name))) {
    result.emplace_back(feature);
  }
  return result;
}

void WriteFeatureSwitch(base::CommandLine& command_line,
                        std::string_view switch_name,
                        const std::vector<std::string>& features) {
  command_line.RemoveSwitch(switch_name);
  if (!features.empty()) {
    command_line.AppendSwitchASCII(switch_name,
                                   base::JoinString(features, ","));
  }
}

}  // namespace

bool ApplyEarlyStartupPolicy(base::CommandLine& command_line) {
#if BUILDFLAG(IS_MAC)
  if (!ApplyDevelopmentAcceptanceProfile(command_line)) {
    return false;
  }
#endif
  std::vector<std::string> enabled =
      ReadFeatureSwitch(command_line, switches::kEnableFeatures);
  std::erase_if(enabled, [](std::string_view entry) {
    return IsProductDisabledFeature(entry) || IsProductEnabledFeature(entry);
  });
  for (std::string_view feature : kProductEnabledFeatures) {
    enabled.emplace_back(feature);
  }
  WriteFeatureSwitch(command_line, switches::kEnableFeatures, enabled);

  std::vector<std::string> disabled =
      ReadFeatureSwitch(command_line, switches::kDisableFeatures);
  std::erase_if(disabled, [](std::string_view entry) {
    return IsProductDisabledFeature(entry) || IsProductEnabledFeature(entry);
  });
  for (std::string_view feature : kProductDisabledFeatures) {
    disabled.emplace_back(feature);
  }
  WriteFeatureSwitch(command_line, switches::kDisableFeatures, disabled);
  return true;
}

}  // namespace ahoi::startup
