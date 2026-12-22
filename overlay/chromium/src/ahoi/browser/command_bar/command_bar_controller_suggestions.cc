// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

// Ranked local rows, their icons and explicit palette scopes. Kept apart from
// the controller lifecycle so command-palette growth stays independently
// reviewable.

#include "ahoi/browser/command_bar/command_bar_controller.h"

#include <optional>
#include <string_view>
#include <utility>
#include <vector>

#include "ahoi/browser/command_bar/command_bar_view.h"
#include "ahoi/browser/command_bar/command_execution_adapter.h"
#include "ahoi/browser/command_bar/command_execution_adapter_internal.h"
#include "ahoi/browser/navigation/command_service.h"
#include "ahoi/browser/session/session_bridge.h"
#include "ahoi/browser/session/session_bridge_factory.h"
#include "ahoi/browser/ui/visual_style.h"
#include "base/strings/strcat.h"
#include "base/strings/utf_string_conversions.h"
#include "base/time/time.h"
#include "chrome/browser/profiles/profile.h"
#include "chrome/browser/ui/browser_window/public/browser_window_interface.h"
#include "chrome/browser/ui/tabs/tab_strip_model.h"
#include "chrome/grit/generated_resources.h"
#include "components/favicon/content/content_favicon_driver.h"
#include "components/strings/grit/components_strings.h"
#include "components/tabs/public/tab_interface.h"
#include "components/vector_icons/vector_icons.h"
#include "content/public/browser/web_contents.h"
#include "ui/base/l10n/l10n_util.h"
#include "ui/base/l10n/time_format.h"
#include "ui/base/models/image_model.h"

namespace ahoi {

namespace {

constexpr size_t kMaximumSuggestions = 5u;
constexpr size_t kMaximumIndexedCandidates = 64u;

bool IsPageItem(CommandItemType type) {
  return type == CommandItemType::kOpenTab ||
         type == CommandItemType::kSavedPage ||
         type == CommandItemType::kHistory;
}

void PresentPageItem(const CommandItem& item,
                     CommandBarSuggestion& suggestion) {
  if (!IsPageItem(item.type)) {
    return;
  }
  std::u16string domain;
  if (item.url.has_value() && item.url->SchemeIsHTTPOrHTTPS()) {
    std::string_view host = item.url->host();
    if (host.starts_with("www.")) {
      host.remove_prefix(4u);
    }
    domain = base::UTF8ToUTF16(host);
  }
  const base::TimeDelta age = base::Time::Now() - item.last_used;
  if (item.type == CommandItemType::kHistory && !item.last_used.is_null() &&
      age.is_positive()) {
    suggestion.subtitle = ui::TimeFormat::Simple(
        ui::TimeFormat::FORMAT_ELAPSED, ui::TimeFormat::LENGTH_LONG, age);
  } else if (!domain.empty()) {
    suggestion.subtitle = std::move(domain);
  } else {
    suggestion.subtitle = item.secondary_text;
  }
  suggestion.secondary_text =
      l10n_util::GetStringUTF16(item.type == CommandItemType::kOpenTab
                                    ? IDS_AHOI_COMMAND_BAR_KIND_OPEN_TAB
                                : item.type == CommandItemType::kSavedPage
                                    ? IDS_AHOI_COMMAND_BAR_KIND_SAVED_PAGE
                                    : IDS_AHOI_COMMAND_BAR_KIND_HISTORY);
}

const gfx::VectorIcon* GetCommandIcon(std::string_view stable_id) {
  if (stable_id == "page.copy-link")
    return &vector_icons::kLinkIcon;
  if (stable_id == "page.copy-markdown-link")
    return &vector_icons::kContentCopyIcon;
  if (stable_id == "page.reading-mode")
    return &vector_icons::kDescriptionIcon;
  if (stable_id == "page.open-in-browser")
    return &vector_icons::kOpenInNewFlippableIcon;
  if (stable_id == "browser.downloads")
    return &vector_icons::kDownloadIcon;
  if (stable_id == "browser.history")
    return &vector_icons::kHistoryIcon;
  if (stable_id == "browser.settings")
    return &vector_icons::kSettingsIcon;
  if (stable_id == "browser.reload" ||
      stable_id == "browser.reload-bypassing-cache" ||
      stable_id == "developer.clear-site-cache" ||
      stable_id == "developer.reset-page") {
    return &vector_icons::kRefreshIcon;
  }
  if (stable_id == "developer.reveal-passwords" ||
      stable_id.starts_with("http-auth.")) {
    return &vector_icons::kPasswordManagerIcon;
  }
  if (stable_id == "developer.toggle-images" ||
      stable_id == "developer.screenshot-visible" ||
      stable_id == "developer.screenshot-full-page") {
    return &vector_icons::kPhotoIcon;
  }
  if (stable_id.starts_with(internal::kMoveToWorkspaceCommandPrefix)) {
    return &vector_icons::kArrowRightAltIcon;
  }
  if (stable_id.starts_with(internal::kMergeWorkspaceCommandPrefix)) {
    return &vector_icons::kFolderOpenIcon;
  }
  if (stable_id.starts_with("developer.") || stable_id == "browser.devtools" ||
      stable_id == "browser.view-source") {
    return &vector_icons::kCodeIcon;
  }
  return nullptr;
}

}  // namespace

std::vector<CommandBarSuggestion> CommandBarController::GetSuggestions(
    std::u16string_view input) {
  if (!execution_adapter_) {
    return {};
  }
  if (view_ && view_->site_search_provider()) {
    const auto search = execution_adapter_->PreviewSiteSearch(
        input, *view_->site_search_provider());
    return search ? std::vector<CommandBarSuggestion>{*search}
                  : std::vector<CommandBarSuggestion>();
  }
  std::vector<CommandBarSuggestion> suggestions;
  const std::optional<CommandBarSuggestion> fallback =
      execution_adapter_->PreviewInput(input);
  suggestions.reserve(kMaximumSuggestions);

  SessionBridge* session_bridge =
      browser_->GetProfile()->IsOffTheRecord()
          ? nullptr
          : SessionBridgeFactory::GetForProfile(browser_->GetProfile());
  for (const RankedCommand& ranked :
       command_service_->Query(input, kMaximumIndexedCandidates)) {
    if (!execution_adapter_->CanExecuteItem(ranked.item)) {
      continue;
    }
    CommandBarSuggestion suggestion{
        .kind = CommandBarSuggestionKind::kLocalItem,
        .title = ranked.item.title,
        .secondary_text = ranked.item.secondary_text,
        .item = ranked.item,
        .destination_url = ranked.item.url};
    if (ranked.item.type == CommandItemType::kBrowserCommand) {
      if (const gfx::VectorIcon* icon = GetCommandIcon(ranked.item.stable_id)) {
        suggestion.icon = ui::ImageModel::FromVectorIcon(
            *icon, visual_style::kMutedText,
            visual_style::kCommandBarResultIconSize);
      }
    }
    if ((ranked.item.type == CommandItemType::kOpenTab ||
         ranked.item.type == CommandItemType::kSavedPage) &&
        session_bridge) {
      tabs::TabInterface* tab =
          session_bridge->FindTabForOpenTabStableId(ranked.item.stable_id);
      suggestion.is_active_tab =
          ranked.item.type == CommandItemType::kOpenTab && tab &&
          tab_strip_model_ && tab == tab_strip_model_->GetActiveTab();
      content::WebContents* contents = tab ? tab->GetContents() : nullptr;
      favicon::ContentFaviconDriver* favicon_driver =
          contents ? favicon::ContentFaviconDriver::FromWebContents(contents)
                   : nullptr;
      if (favicon_driver) {
        suggestion.icon =
            ui::ImageModel::FromImage(favicon_driver->GetFavicon());
      }
    }
    if (suggestion.icon.IsEmpty() && ranked.item.url.has_value() &&
        IsPageItem(ranked.item.type)) {
      suggestion.icon = GetWebNavigationIcon(*ranked.item.url);
    }
    PresentPageItem(ranked.item, suggestion);
    suggestions.push_back(std::move(suggestion));
    if (suggestions.size() == kMaximumSuggestions) {
      break;
    }
  }
  suggestions =
      MergeCommandBarSuggestions(AddBookmarkRows(input, std::move(suggestions)),
                                 fallback, kMaximumSuggestions);
  if (const auto provider = MatchSiteSearchProvider(
          input, execution_adapter_->GetSiteSearchProviders())) {
    suggestions.insert(
        suggestions.begin(),
        CommandBarSuggestion{
            .kind = CommandBarSuggestionKind::kSiteSearchProvider,
            .title = l10n_util::GetStringFUTF16(IDS_OMNIBOX_KEYWORD_TEXT_MD,
                                                provider->name),
            .secondary_text = base::StrCat({provider->keyword, u" · Tab"}),
            .site_search_provider = provider});
    if (suggestions.size() > kMaximumSuggestions) {
      suggestions.resize(kMaximumSuggestions);
    }
  }
  return FinishSuggestions(input, std::move(suggestions));
}

}  // namespace ahoi
