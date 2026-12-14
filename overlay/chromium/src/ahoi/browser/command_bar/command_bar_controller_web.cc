// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

// The command bar's opt-in web group: suggestions from the default engine,
// the guessed website, the search for the typed text, and the icons of their
// destinations and of the engine itself.

#include <memory>
#include <optional>
#include <utility>
#include <vector>

#include "ahoi/browser/command_bar/command_bar_controller.h"
#include "ahoi/browser/command_bar/command_bar_domain_guess.h"
#include "ahoi/browser/command_bar/command_bar_domain_resolver.h"
#include "ahoi/browser/command_bar/command_bar_view.h"
#include "ahoi/browser/command_bar/command_bar_web_suggest_fetcher.h"
#include "ahoi/browser/command_bar/command_bar_web_suggestions.h"
#include "ahoi/browser/command_bar/command_execution_adapter.h"
#include "ahoi/browser/ui/sidebar/site_favicon_fetcher.h"
#include "base/functional/bind.h"
#include "chrome/browser/profiles/profile.h"
#include "chrome/browser/ui/browser_window/public/browser_window_interface.h"
#include "chrome/grit/generated_resources.h"
#include "components/favicon/core/favicon_service.h"
#include "components/favicon_base/favicon_types.h"
#include "components/search_engines/search_engine_type.h"
#include "components/search_engines/template_url.h"
#include "components/search_engines/template_url_service.h"
#include "content/public/browser/storage_partition.h"
#include "ui/base/l10n/l10n_util.h"
#include "ui/base/models/image_model.h"
#include "ui/gfx/image/image.h"

namespace ahoi {

namespace {

// Requested in pixels; a 2x 16 DIP row icon.
constexpr int kEngineIconPixelSize = 32;

}  // namespace

void CommandBarController::CreateWebSuggestFetchers() {
  Profile* const profile = browser_->GetProfile();
  CHECK(profile->IsRegularProfile() && !profile->IsOffTheRecord());
  content::StoragePartition* const partition =
      profile->GetDefaultStoragePartition();
  auto url_loader_factory =
      partition->GetURLLoaderFactoryForBrowserProcess();
  web_suggest_fetcher_ = std::make_unique<CommandBarWebSuggestFetcher>(
      profile, template_url_service_, url_loader_factory,
      base::BindRepeating(&CommandBarController::ScheduleSuggestionRefresh,
                          weak_ptr_factory_.GetWeakPtr()));
  domain_guesser_ = std::make_unique<CommandBarDomainGuesser>(
      CreateCommandBarDomainResolver(partition),
      base::BindRepeating(&CommandBarController::ScheduleSuggestionRefresh,
                          weak_ptr_factory_.GetWeakPtr()));
  // No favicon service: an icon of a suggested site the user never opened
  // stays in this window's memory and is not written to the favicon
  // database.
  site_favicon_fetcher_ = std::make_unique<sidebar::SiteFaviconFetcher>(
      std::move(url_loader_factory), /*favicon_service=*/nullptr);
}

void CommandBarController::ResetWebSuggestions() {
  if (web_suggest_fetcher_) {
    web_suggest_fetcher_->Reset();
  }
  if (domain_guesser_) {
    domain_guesser_->Reset();
  }
}

std::vector<CommandBarSuggestion> CommandBarController::AddWebSuggestions(
    std::u16string_view input,
    std::vector<CommandBarSuggestion> local_suggestions,
    bool allow_requests) {
  // The search for the typed text carries the engine's own icon, with or
  // without the web group.
  const ui::ImageModel engine_icon = GetSearchEngineIcon();
  for (CommandBarSuggestion& row : local_suggestions) {
    if ((row.kind == CommandBarSuggestionKind::kForcedSearch ||
         (row.kind == CommandBarSuggestionKind::kInputFallback &&
          !row.destination_url.has_value())) &&
        !engine_icon.IsEmpty()) {
      row.icon = engine_icon;
    }
  }
  if (!web_suggest_fetcher_ || !execution_adapter_) {
    return local_suggestions;
  }
  if (!allow_requests) {
    // Drops a pending request and any answer for earlier text.
    ResetWebSuggestions();
    return local_suggestions;
  }
  const CommandInputKind kind = execution_adapter_->GetInputKind(input);
  const bool site_search_mode = view_ && view_->site_search_provider();
  web_suggest_fetcher_->Update(input, kind, site_search_mode);
  const bool eligible = IsWebSuggestEligible(
      web_suggest_fetcher_->IsEnabled(),
      browser_->GetProfile()->IsOffTheRecord(), kind, site_search_mode, input);
  if (domain_guesser_) {
    domain_guesser_->Update(input, eligible);
  }
  if (!eligible) {
    return local_suggestions;
  }

  CommandBarWebGroup group;
  group.engine_name = execution_adapter_->GetDefaultSearchEngineName();
  group.search_with_text = l10n_util::GetStringFUTF16(
      IDS_AHOI_COMMAND_BAR_SEARCH_WITH, group.engine_name);
  if (const std::optional<CommandBarWebResults> results =
          web_suggest_fetcher_->ResultsFor(input)) {
    group.rows = BuildWebSuggestionRows(*results, group.engine_name);
    group.navigation_is_confident = results->navigation_is_confident;
    for (CommandBarSuggestion& row : group.rows) {
      if (row.destination_url) {
        row.icon = GetWebNavigationIcon(*row.destination_url);
      } else {
        row.icon = engine_icon;
      }
    }
  }
  if (const std::optional<std::string> host =
          domain_guesser_ ? domain_guesser_->ResultFor(input) : std::nullopt) {
    group.guessed_site = BuildGuessedSiteRow(
        *host, l10n_util::GetStringUTF16(IDS_AHOI_COMMAND_BAR_WEBSITE),
        l10n_util::GetStringUTF16(IDS_AHOI_COMMAND_BAR_WEBSITE_HINT));
    group.guessed_site->icon =
        GetWebNavigationIcon(*group.guessed_site->destination_url);
  }
  return MergeWebAndLocalSuggestions(std::move(group),
                                     std::move(local_suggestions),
                                     kind == CommandInputKind::kUrl);
}

ui::ImageModel CommandBarController::GetWebNavigationIcon(
    const GURL& page_url) {
  const auto cached = favicon_cache_.Peek(page_url);
  if (cached == favicon_cache_.end()) {
    // The local favicon database answers first; OnFaviconAvailable caches
    // its answer, an empty image included.
    return GetOrRequestFavicon(page_url);
  }
  if (cached->second.IsEmpty() && site_favicon_fetcher_ &&
      page_url.SchemeIsHTTPOrHTTPS()) {
    // Same rule as the sidebar: the site's own /favicon.ico, then
    // /apple-touch-icon.png, without cookies, once per origin.
    site_favicon_fetcher_->Fetch(
        page_url,
        base::BindOnce(&CommandBarController::OnSiteFaviconFetched,
                       weak_ptr_factory_.GetWeakPtr()));
  }
  return cached->second;
}

void CommandBarController::OnSiteFaviconFetched(const GURL& page_url,
                                                const gfx::Image& image) {
  if (image.IsEmpty()) {
    return;
  }
  favicon_cache_.Put(page_url, ui::ImageModel::FromImage(image));
  ScheduleSuggestionRefresh();
}

ui::ImageModel CommandBarController::GetSearchEngineIcon() {
  const TemplateURL* const engine =
      template_url_service_ && template_url_service_->loaded()
          ? template_url_service_->GetDefaultSearchProvider()
          : nullptr;
  if (!engine) {
    return ui::ImageModel();
  }
  const SearchTermsData& terms = template_url_service_->search_terms_data();
  const GURL search_url = engine->GenerateSearchURL(terms);
  if (!search_url.is_valid() || !search_url.SchemeIsHTTPOrHTTPS()) {
    return ui::ImageModel();
  }
  if (search_url == engine_icon_.page_url) {
    return engine_icon_.icon;
  }
  // Another default engine: start over with its icon.
  engine_icon_ = {};
  engine_icon_.page_url = search_url;
  engine_icon_.icon_url = engine->favicon_url();
  // Google's own origin stays unreachable for browser requests (patch
  // 0110); its icon can only come from the local favicon database.
  engine_icon_.may_fetch_from_site =
      engine->GetEngineType(terms) != SEARCH_ENGINE_GOOGLE;
  RequestSearchEngineIcon();
  return engine_icon_.icon;
}

void CommandBarController::RequestSearchEngineIcon() {
  // 1. Any page of the engine's host in the local favicon database (the
  //    user's own search result pages), 2. the engine's declared icon URL in
  //    the database, 3. the engine's own /favicon.ico in memory only.
  while (true) {
    const int step = engine_icon_.step++;
    if (step == 0) {
      if (!favicon_service_) {
        continue;
      }
      favicon_service_->GetRawFaviconForPageURL(
          engine_icon_.page_url, {favicon_base::IconType::kFavicon},
          kEngineIconPixelSize, /*fallback_to_host=*/true,
          base::BindOnce(
              [](base::WeakPtr<CommandBarController> controller,
                 GURL page_url,
                 const favicon_base::FaviconRawBitmapResult& result) {
                if (controller) {
                  controller->OnSearchEngineIconAvailable(
                      page_url, result.is_valid()
                                    ? gfx::Image::CreateFrom1xPNGBytes(
                                          result.bitmap_data)
                                    : gfx::Image());
                }
              },
              weak_ptr_factory_.GetWeakPtr(), engine_icon_.page_url),
          &favicon_task_tracker_);
      return;
    }
    if (step == 1) {
      if (!favicon_service_ || !engine_icon_.icon_url.is_valid()) {
        continue;
      }
      favicon_service_->GetFaviconImage(
          engine_icon_.icon_url,
          base::BindOnce(
              [](base::WeakPtr<CommandBarController> controller,
                 GURL page_url,
                 const favicon_base::FaviconImageResult& result) {
                if (controller) {
                  controller->OnSearchEngineIconAvailable(page_url,
                                                          result.image);
                }
              },
              weak_ptr_factory_.GetWeakPtr(), engine_icon_.page_url),
          &favicon_task_tracker_);
      return;
    }
    if (step == 2 && site_favicon_fetcher_ &&
        engine_icon_.may_fetch_from_site) {
      site_favicon_fetcher_->Fetch(
          engine_icon_.page_url,
          base::BindOnce(
              [](base::WeakPtr<CommandBarController> controller,
                 const GURL& page_url, const gfx::Image& image) {
                if (controller) {
                  controller->OnSearchEngineIconAvailable(page_url, image);
                }
              },
              weak_ptr_factory_.GetWeakPtr()));
    }
    // Nothing left after the last step: the rows keep the magnifier.
    return;
  }
}

void CommandBarController::OnSearchEngineIconAvailable(
    const GURL& page_url,
    const gfx::Image& image) {
  if (page_url.DeprecatedGetOriginAsURL() !=
      engine_icon_.page_url.DeprecatedGetOriginAsURL()) {
    return;  // The default engine changed meanwhile.
  }
  if (image.IsEmpty()) {
    RequestSearchEngineIcon();
    return;
  }
  engine_icon_.icon = ui::ImageModel::FromImage(image);
  ScheduleSuggestionRefresh();
}

}  // namespace ahoi
