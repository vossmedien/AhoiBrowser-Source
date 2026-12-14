// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#include "ahoi/browser/command_bar/command_execution_adapter.h"

#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "ahoi/browser/command_bar/command_execution_adapter_internal.h"
#include "base/check.h"
#include "base/strings/string_util.h"
#include "base/strings/utf_string_conversions.h"
#include "base/uuid.h"
#include "chrome/app/chrome_command_ids.h"
#include "components/omnibox/browser/autocomplete_input.h"
#include "components/omnibox/browser/autocomplete_scheme_classifier.h"
#include "url/url_constants.h"

namespace ahoi {

namespace internal {

std::optional<int> GetAllowlistedBrowserCommand(std::string_view stable_id) {
  if (stable_id == "browser.back") {
    return IDC_BACK;
  }
  if (stable_id == "browser.forward") {
    return IDC_FORWARD;
  }
  if (stable_id == "browser.reload") {
    return IDC_RELOAD;
  }
  if (stable_id == "browser.reload-bypassing-cache") {
    return IDC_RELOAD_BYPASSING_CACHE;
  }
  if (stable_id == "browser.stop") {
    return IDC_STOP;
  }
  if (stable_id == "browser.home") {
    return IDC_HOME;
  }
  if (stable_id == "browser.downloads") {
    return IDC_SHOW_DOWNLOADS;
  }
  if (stable_id == "browser.history") {
    return IDC_SHOW_HISTORY;
  }
  if (stable_id == "browser.devtools") {
    return IDC_DEV_TOOLS;
  }
  if (stable_id == "browser.settings") {
    return IDC_OPTIONS;
  }
  if (stable_id == "browser.clear-browsing-data") {
    return IDC_CLEAR_BROWSING_DATA;
  }
  if (stable_id == "browser.view-source") {
    return IDC_VIEW_SOURCE;
  }
  if (stable_id == "browser.print") {
    return IDC_PRINT;
  }
  if (stable_id == "browser.new-window") {
    return IDC_NEW_WINDOW;
  }
  if (stable_id == "browser.new-incognito-window") {
    return IDC_NEW_INCOGNITO_WINDOW;
  }
  if (stable_id == "browser.open-in-normal-window") {
    return kOpenInNormalWindowCommand;
  }
  if (stable_id == "privacy.open") {
    return kOpenPrivacyModeCommand;
  }
  if (stable_id == "extensions.ubo-classic") {
    return IDC_AHOI_UBO_CLASSIC;
  }
  if (stable_id == "http-auth.switch") {
    return kSwitchHttpAuthAccountCommand;
  }
  if (stable_id == "http-auth.forget") {
    return kForgetHttpAuthRealmCommand;
  }
  if (stable_id == "http-auth.manage") {
    return kManageHttpAuthCredentialsCommand;
  }
  if (stable_id == "page.copy-link") {
    return kCopyActivePageLinkCommand;
  }
  if (stable_id == "page.copy-markdown-link") {
    return kCopyActivePageMarkdownLinkCommand;
  }
  if (stable_id == "browser.tidy-tabs") {
    return kTidyTabsCommand;
  }
  if (stable_id == "page.open-in-browser") {
    return kOpenActivePageInBrowserCommand;
  }
  if (stable_id == "page.reading-mode") {
    return kOpenActivePageInReadingModeCommand;
  }
  return std::nullopt;
}

std::optional<DeveloperAction> GetAllowlistedDeveloperAction(
    std::string_view stable_id) {
  if (stable_id == "developer.clear-site-cache") {
    return DeveloperAction::kClearCache;
  }
  if (stable_id == "developer.toggle-css") {
    return DeveloperAction::kToggleCss;
  }
  if (stable_id == "developer.reveal-passwords") {
    return DeveloperAction::kTogglePasswordFields;
  }
  if (stable_id == "developer.reset-page") {
    return DeveloperAction::kResetDocumentModifications;
  }
  if (stable_id == "developer.toggle-javascript") {
    return DeveloperAction::kToggleJavaScript;
  }
  if (stable_id == "developer.toggle-images") {
    return DeveloperAction::kToggleImages;
  }
  if (stable_id == "developer.screenshot-visible") {
    return DeveloperAction::kCaptureVisibleScreenshot;
  }
  if (stable_id == "developer.screenshot-full-page") {
    return DeveloperAction::kCaptureFullPageScreenshot;
  }
  return std::nullopt;
}

std::vector<CommandItem> BuildMoveToWorkspaceCommands(
    const std::vector<MoveToWorkspaceTarget>& targets,
    bool german) {
  const std::u16string prefix =
      german ? u"In Workspace verschieben: " : u"Move to Workspace: ";
  std::vector<CommandItem> items;
  items.reserve(targets.size());
  for (const MoveToWorkspaceTarget& target : targets) {
    if (!target.id.is_valid() || target.name.empty()) {
      continue;
    }
    items.push_back({
        .type = CommandItemType::kBrowserCommand,
        .stable_id = std::string(kMoveToWorkspaceCommandPrefix) +
                     target.id.AsLowercaseString(),
        .title = prefix + target.name,
        .secondary_text =
            !target.separate_sign_ins ? std::u16string()
            : german                  ? u"Anmeldungen ziehen nicht mit"
                                      : u"Sign-ins don't move along",
        .keywords = {u"in workspace verschieben", u"move to workspace",
                     u"verschieben", u"move", target.name},
        .priority = 180,
    });
  }
  return items;
}

namespace {

std::optional<std::string_view> GetWorkspaceTargetWithPrefix(
    std::string_view stable_id,
    std::string_view prefix) {
  if (!stable_id.starts_with(prefix)) {
    return std::nullopt;
  }
  const std::string_view id = stable_id.substr(prefix.size());
  if (!base::Uuid::ParseLowercase(id).is_valid()) {
    return std::nullopt;
  }
  return id;
}

}  // namespace

std::optional<std::string_view> GetMoveToWorkspaceTarget(
    std::string_view stable_id) {
  return GetWorkspaceTargetWithPrefix(stable_id, kMoveToWorkspaceCommandPrefix);
}

std::vector<CommandItem> BuildMergeWorkspaceCommands(
    const std::vector<MoveToWorkspaceTarget>& targets,
    bool german) {
  // The same words as the Workspace menu's "Zusammenführen mit" submenu.
  const std::u16string prefix =
      german ? u"Zusammenführen mit: " : u"Merge into: ";
  std::vector<CommandItem> items;
  items.reserve(targets.size());
  for (const MoveToWorkspaceTarget& target : targets) {
    if (!target.id.is_valid() || target.name.empty()) {
      continue;
    }
    items.push_back({
        .type = CommandItemType::kBrowserCommand,
        .stable_id = std::string(kMergeWorkspaceCommandPrefix) +
                     target.id.AsLowercaseString(),
        .title = prefix + target.name,
        .keywords = {u"zusammenführen mit", u"merge into",
                     u"workspaces zusammenführen", u"merge workspaces",
                     u"zusammenführen", u"merge", target.name},
        // Below "In Workspace verschieben": moving one folder is the more
        // frequent and the less far-reaching of the two.
        .priority = 170,
    });
  }
  return items;
}

std::optional<std::string_view> GetMergeWorkspaceTarget(
    std::string_view stable_id) {
  return GetWorkspaceTargetWithPrefix(stable_id, kMergeWorkspaceCommandPrefix);
}

}  // namespace internal

bool CommandExecutionDelegate::CanMoveToWorkspace(
    std::string_view /*workspace_id*/) const {
  return false;
}

bool CommandExecutionDelegate::MoveToWorkspace(
    std::string_view /*workspace_id*/) {
  return false;
}

bool CommandExecutionDelegate::CanMergeWorkspaceInto(
    std::string_view /*workspace_id*/) const {
  return false;
}

bool CommandExecutionDelegate::MergeWorkspaceInto(
    std::string_view /*workspace_id*/) {
  return false;
}

std::vector<CommandBarSiteSearchProvider>
CommandBarSearchResolver::GetSiteSearchProviders() const {
  return {};
}

std::optional<ResolvedCommandBarSearch>
CommandBarSearchResolver::ResolveSiteSearch(
    const CommandBarSiteSearchProvider& /*provider*/,
    std::u16string_view /*terms*/) const {
  return std::nullopt;
}

bool CommandExecutionDelegate::CanExecuteShortcutCommand(
    std::string_view /*catalog_id*/) const {
  return false;
}

bool CommandExecutionDelegate::ExecuteShortcutCommand(
    std::string_view /*catalog_id*/) {
  return false;
}

CommandExecutionAdapter::CommandExecutionAdapter(
    CommandService* command_service,
    std::unique_ptr<AutocompleteSchemeClassifier> scheme_classifier,
    std::unique_ptr<CommandBarSearchResolver> search_resolver,
    std::unique_ptr<CommandExecutionDelegate> execution_delegate)
    : command_service_(command_service),
      scheme_classifier_(std::move(scheme_classifier)),
      search_resolver_(std::move(search_resolver)),
      execution_delegate_(std::move(execution_delegate)) {
  CHECK(command_service_);
  CHECK(scheme_classifier_);
  CHECK(search_resolver_);
  CHECK(execution_delegate_);
}

CommandExecutionAdapter::~CommandExecutionAdapter() = default;

std::u16string CommandExecutionAdapter::GetDefaultSearchEngineName() const {
  return search_resolver_->GetEngineName();
}

std::optional<CommandBarSuggestion> CommandExecutionAdapter::PreviewInput(
    std::u16string_view input) const {
  const ParsedCommandInput parsed =
      command_service_->ParseInput(input, *scheme_classifier_);
  if (parsed.kind == CommandInputKind::kEmpty ||
      parsed.kind == CommandInputKind::kLocalOnly) {
    return std::nullopt;
  }

  CommandBarSuggestion suggestion;
  suggestion.kind = CommandBarSuggestionKind::kInputFallback;
  suggestion.title = parsed.text;
  if (parsed.kind == CommandInputKind::kUrl) {
    suggestion.secondary_text = base::UTF8ToUTF16(parsed.url.spec());
    suggestion.destination_url = parsed.url;
    return suggestion;
  }

  const std::optional<ResolvedCommandBarSearch> search =
      search_resolver_->Resolve(parsed.text);
  if (!search.has_value()) {
    return std::nullopt;
  }
  suggestion.secondary_text = search->engine_name;
  return suggestion;
}

std::vector<CommandBarSiteSearchProvider>
CommandExecutionAdapter::GetSiteSearchProviders() const {
  return search_resolver_->GetSiteSearchProviders();
}

std::optional<CommandBarSuggestion> CommandExecutionAdapter::PreviewSiteSearch(
    std::u16string_view input,
    const CommandBarSiteSearchProvider& provider) const {
  const auto terms = base::TrimWhitespace(input, base::TrimPositions::TRIM_ALL);
  const auto search = search_resolver_->ResolveSiteSearch(provider, terms);
  if (!search) {
    return std::nullopt;
  }
  return CommandBarSuggestion{
      .kind = CommandBarSuggestionKind::kSiteSearch,
      .title = std::u16string(terms),
      .secondary_text = search->engine_name,
      .site_search_provider = provider,
  };
}

bool CommandExecutionAdapter::ExecuteSiteSearch(
    std::u16string_view input,
    const CommandBarSiteSearchProvider& provider,
    CommandBarDisposition disposition) {
  const auto terms = base::TrimWhitespace(input, base::TrimPositions::TRIM_ALL);
  // Re-resolve the native provider identity at acceptance. Never execute a
  // cached URL or fall through to another/default engine after removal.
  const auto search = search_resolver_->ResolveSiteSearch(provider, terms);
  return search && execution_delegate_->Navigate(
                       search->url, search->content_type, search->post_data,
                       disposition, /*is_search=*/true);
}

bool CommandExecutionAdapter::CanExecuteItem(const CommandItem& item) const {
  switch (item.type) {
    case CommandItemType::kOpenTab:
    case CommandItemType::kSavedPage:
    case CommandItemType::kHistory:
      return item.url.has_value() && item.url->is_valid() &&
             !item.url->is_empty();
    case CommandItemType::kWorkspace:
      return base::Uuid::ParseLowercase(item.stable_id).is_valid();
    case CommandItemType::kFolder:
      return base::Uuid::ParseLowercase(item.stable_id).is_valid() &&
             execution_delegate_->CanRevealFolder(item.stable_id);
    case CommandItemType::kBrowserCommand:
      if (item.stable_id.starts_with(internal::kMoveToWorkspaceCommandPrefix)) {
        const std::optional<std::string_view> target =
            internal::GetMoveToWorkspaceTarget(item.stable_id);
        return target && execution_delegate_->CanMoveToWorkspace(*target);
      }
      if (item.stable_id.starts_with(internal::kMergeWorkspaceCommandPrefix)) {
        const std::optional<std::string_view> target =
            internal::GetMergeWorkspaceTarget(item.stable_id);
        return target && execution_delegate_->CanMergeWorkspaceInto(*target);
      }
      if (item.stable_id.starts_with(internal::kShortcutCommandPrefix)) {
        return execution_delegate_->CanExecuteShortcutCommand(
            std::string_view(item.stable_id)
                .substr(sizeof(internal::kShortcutCommandPrefix) - 1));
      }
      if (const auto action =
              internal::GetAllowlistedDeveloperAction(item.stable_id)) {
        return execution_delegate_->CanExecuteDeveloperAction(*action);
      }
      return internal::GetAllowlistedBrowserCommand(item.stable_id)
                 .has_value() &&
             execution_delegate_->CanExecuteBrowserCommand(item.stable_id);
    case CommandItemType::kDeviceTab:
      // Device tabs require fresh snapshot revalidation in the native sidebar.
      return false;
  }
  return false;
}

bool CommandExecutionAdapter::ExecuteInput(std::u16string_view input,
                                           CommandBarDisposition disposition) {
  const ParsedCommandInput parsed =
      command_service_->ParseInput(input, *scheme_classifier_);
  if (parsed.kind == CommandInputKind::kUrl) {
    const CommandBarNavigationHints navigation_hints{
        .is_using_https_as_default_scheme =
            !AutocompleteInput::HasHTTPScheme(std::u16string(input)) &&
            !AutocompleteInput::HasHTTPSScheme(std::u16string(input)) &&
            parsed.url.SchemeIs(url::kHttpsScheme),
        .url_typed_with_http_scheme =
            AutocompleteInput::HasHTTPScheme(std::u16string(input)),
    };
    return execution_delegate_->Navigate(parsed.url, /*content_type=*/{},
                                         /*post_data=*/{}, disposition,
                                         /*is_search=*/false, navigation_hints);
  }
  if (parsed.kind == CommandInputKind::kEmpty) {
    return false;
  }
  if (parsed.kind == CommandInputKind::kLocalOnly) {
    return false;
  }

  const std::optional<ResolvedCommandBarSearch> search =
      search_resolver_->Resolve(parsed.text);
  return search.has_value() &&
         execution_delegate_->Navigate(search->url, search->content_type,
                                       search->post_data, disposition,
                                       /*is_search=*/true);
}

CommandInputKind CommandExecutionAdapter::GetInputKind(
    std::u16string_view input) const {
  return command_service_->ParseInput(input, *scheme_classifier_).kind;
}

bool CommandExecutionAdapter::ExecuteWebSuggestion(
    const CommandBarSuggestion& suggestion,
    CommandBarDisposition disposition) {
  if (suggestion.kind == CommandBarSuggestionKind::kWebNavigation ||
      suggestion.kind == CommandBarSuggestionKind::kWebGuessedSite ||
      suggestion.kind == CommandBarSuggestionKind::kNewDocument ||
      suggestion.kind == CommandBarSuggestionKind::kBookmark ||
      suggestion.kind == CommandBarSuggestionKind::kBang) {
    const GURL url = suggestion.destination_url.value_or(GURL());
    if (!url.is_valid() || !url.SchemeIsHTTPOrHTTPS() || url.has_username() ||
        url.has_password()) {
      return false;
    }
    return execution_delegate_->Navigate(url, /*content_type=*/{},
                                         /*post_data=*/{}, disposition,
                                         /*is_search=*/false);
  }
  if ((suggestion.kind != CommandBarSuggestionKind::kWebQuery &&
       suggestion.kind != CommandBarSuggestionKind::kForcedSearch) ||
      suggestion.title.empty()) {
    return false;
  }
  const std::optional<ResolvedCommandBarSearch> search =
      search_resolver_->Resolve(suggestion.title);
  return search.has_value() &&
         execution_delegate_->Navigate(search->url, search->content_type,
                                       search->post_data, disposition,
                                       /*is_search=*/true);
}

bool CommandExecutionAdapter::ExecuteItem(const CommandItem& item,
                                          CommandBarDisposition disposition) {
  if (!CanExecuteItem(item)) {
    return false;
  }

  switch (item.type) {
    case CommandItemType::kOpenTab:
      return execution_delegate_->ActivateOpenTab(item) ||
             execution_delegate_->Navigate(*item.url, /*content_type=*/{},
                                           /*post_data=*/{}, disposition,
                                           /*is_search=*/false);
    case CommandItemType::kSavedPage:
    case CommandItemType::kHistory:
      return execution_delegate_->Navigate(*item.url, /*content_type=*/{},
                                           /*post_data=*/{}, disposition,
                                           /*is_search=*/false);
    case CommandItemType::kWorkspace:
      return execution_delegate_->SwitchWorkspace(item.stable_id);
    case CommandItemType::kFolder:
      return execution_delegate_->RevealFolder(item.stable_id);
    case CommandItemType::kBrowserCommand:
      if (const std::optional<std::string_view> target =
              internal::GetMoveToWorkspaceTarget(item.stable_id)) {
        return execution_delegate_->MoveToWorkspace(*target);
      }
      if (const std::optional<std::string_view> target =
              internal::GetMergeWorkspaceTarget(item.stable_id)) {
        return execution_delegate_->MergeWorkspaceInto(*target);
      }
      if (item.stable_id.starts_with(internal::kShortcutCommandPrefix)) {
        return execution_delegate_->ExecuteShortcutCommand(
            std::string_view(item.stable_id)
                .substr(sizeof(internal::kShortcutCommandPrefix) - 1));
      }
      if (const auto action =
              internal::GetAllowlistedDeveloperAction(item.stable_id)) {
        return execution_delegate_->ExecuteDeveloperAction(*action);
      }
      return execution_delegate_->ExecuteBrowserCommand(item.stable_id);
    case CommandItemType::kDeviceTab:
      return false;
  }
  return false;
}

}  // namespace ahoi
