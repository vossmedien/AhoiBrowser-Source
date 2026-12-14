// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#include "ahoi/browser/command_bar/command_bar_web_suggest_fetcher.h"

#include <string_view>
#include <utility>

#include "base/functional/bind.h"
#include "base/location.h"
#include "base/strings/string_util.h"
#include "chrome/browser/autocomplete/chrome_autocomplete_scheme_classifier.h"
#include "chrome/browser/profiles/profile.h"
#include "chrome/common/pref_names.h"
#include "components/omnibox/browser/search_suggestion_parser.h"
#include "components/prefs/pref_service.h"
#include "components/search_engines/template_url.h"
#include "components/search_engines/template_url_service.h"
#include "net/base/load_flags.h"
#include "net/http/http_request_headers.h"
#include "net/traffic_annotation/network_traffic_annotation.h"
#include "net/url_request/referrer_policy.h"
#include "services/network/public/cpp/resource_request.h"
#include "services/network/public/cpp/shared_url_loader_factory.h"
#include "services/network/public/cpp/simple_url_loader.h"
#include "services/network/public/mojom/fetch_api.mojom-shared.h"
#include "url/url_constants.h"

namespace ahoi {

namespace {

// The unique id must stay kCommandBarWebSuggestAnnotationId: the network
// service's Google request policy recognises this request by it.
constexpr net::NetworkTrafficAnnotationTag kTrafficAnnotation =
    net::DefineNetworkTrafficAnnotation("ahoi_command_bar_web_suggest", R"(
      semantics {
        sender: "AhoiBrowser command bar"
        description:
          "Asks the user's default search engine for search and website "
          "suggestions to the text typed into the command bar (Cmd+T, "
          "Cmd+L), using the engine's own suggestions URL."
        trigger:
          "The user types into the command bar, 120 ms after the last "
          "keystroke. Typed URLs, local-only scopes and search shortcuts "
          "are never sent."
        data:
          "The typed text. No cookies, credentials or referrer are sent."
        destination: OTHER
        destination_other: "The user's default search engine."
      }
      policy {
        cookies_allowed: NO
        setting:
          "Off by default. Settings > AhoiBrowser > Web suggestions in the "
          "command bar (pref search.suggest_enabled). Never in private "
          "windows."
        policy_exception_justification:
          "Governed by the SearchSuggestEnabled pref."
      })");

}  // namespace

static_assert(std::string_view(kCommandBarWebSuggestAnnotationId) ==
              "ahoi_command_bar_web_suggest");

CommandBarWebSuggestFetcher::CommandBarWebSuggestFetcher(
    Profile* profile,
    TemplateURLService* template_url_service,
    scoped_refptr<network::SharedURLLoaderFactory> url_loader_factory,
    base::RepeatingClosure results_changed)
    : profile_(profile),
      template_url_service_(template_url_service),
      url_loader_factory_(std::move(url_loader_factory)),
      results_changed_(std::move(results_changed)) {}

CommandBarWebSuggestFetcher::~CommandBarWebSuggestFetcher() = default;

bool CommandBarWebSuggestFetcher::IsEnabled() const {
  return profile_ && profile_->IsRegularProfile() &&
         !profile_->IsOffTheRecord() && profile_->GetPrefs() &&
         profile_->GetPrefs()->GetBoolean(prefs::kSearchSuggestEnabled);
}

void CommandBarWebSuggestFetcher::Update(std::u16string_view input,
                                         CommandInputKind kind,
                                         bool site_search_mode) {
  const std::u16string trimmed(
      base::TrimWhitespace(input, base::TrimPositions::TRIM_ALL));
  if (!IsWebSuggestEligible(IsEnabled(),
                            !profile_ || profile_->IsOffTheRecord(), kind,
                            site_search_mode, trimmed)) {
    Reset();
    return;
  }
  if (trimmed == requested_input_) {
    return;
  }
  requested_input_ = trimmed;
  loader_.reset();
  debounce_timer_.Start(FROM_HERE, kDebounce,
                        base::BindOnce(&CommandBarWebSuggestFetcher::Start,
                                       weak_ptr_factory_.GetWeakPtr()));
}

std::optional<CommandBarWebResults> CommandBarWebSuggestFetcher::ResultsFor(
    std::u16string_view input) const {
  if (!results_ || !IsEnabled()) {
    return std::nullopt;
  }
  const std::u16string_view trimmed =
      base::TrimWhitespace(input, base::TrimPositions::TRIM_ALL);
  if (results_->input == trimmed) {
    return results_;
  }
  const bool pending = debounce_timer_.IsRunning() || loader_;
  if (!pending || trimmed != requested_input_ ||
      !trimmed.starts_with(results_->input)) {
    return std::nullopt;
  }
  CommandBarWebResults stale = *results_;
  stale.navigation_is_confident = false;
  return stale;
}

void CommandBarWebSuggestFetcher::Reset() {
  debounce_timer_.Stop();
  loader_.reset();
  requested_input_.clear();
  results_.reset();
}

GURL CommandBarWebSuggestFetcher::BuildSuggestUrl(
    std::u16string_view input) const {
  if (!template_url_service_ || !template_url_service_->loaded()) {
    return GURL();
  }
  const TemplateURL* engine = template_url_service_->GetDefaultSearchProvider();
  if (!engine || engine->suggestions_url().empty()) {
    return GURL();
  }
  const SearchTermsData& search_terms_data =
      template_url_service_->search_terms_data();
  const TemplateURLRef& suggest_ref = engine->suggestions_url_ref();
  if (!suggest_ref.SupportsReplacement(search_terms_data)) {
    return GURL();
  }
  const GURL url(suggest_ref.ReplaceSearchTerms(
      TemplateURLRef::SearchTermsArgs(std::u16string(input)),
      search_terms_data));
  // The typed text never travels in clear text or with embedded credentials.
  if (!url.is_valid() || !url.SchemeIs(url::kHttpsScheme) ||
      url.has_username() || url.has_password()) {
    return GURL();
  }
  return url;
}

void CommandBarWebSuggestFetcher::Start() {
  if (!url_loader_factory_ || !IsEnabled() || requested_input_.empty()) {
    return;
  }
  const GURL url = BuildSuggestUrl(requested_input_);
  if (url.is_empty()) {
    return;
  }
  auto request = std::make_unique<network::ResourceRequest>();
  request->url = url;
  request->method = net::HttpRequestHeaders::kGetMethod;
  request->credentials_mode = network::mojom::CredentialsMode::kOmit;
  request->referrer_policy = net::ReferrerPolicy::NO_REFERRER;
  request->redirect_mode = network::mojom::RedirectMode::kError;
  // Typed text must not persist in the HTTP cache.
  request->load_flags = net::LOAD_DISABLE_CACHE | net::LOAD_DO_NOT_SAVE_COOKIES;
  request->headers.SetHeader(net::HttpRequestHeaders::kAccept,
                             "application/json");
  loader_ =
      network::SimpleURLLoader::Create(std::move(request), kTrafficAnnotation);
  loader_->SetTimeoutDuration(kTimeout);
  loader_->DownloadToString(
      url_loader_factory_.get(),
      base::BindOnce(&CommandBarWebSuggestFetcher::OnLoaded,
                     weak_ptr_factory_.GetWeakPtr(), requested_input_),
      kMaximumResponseBytes);
}

void CommandBarWebSuggestFetcher::OnLoaded(std::u16string input,
                                           std::optional<std::string> body) {
  const std::string json =
      SearchSuggestionParser::ExtractJsonData(loader_.get(), std::move(body));
  loader_.reset();
  if (input != requested_input_ || !IsEnabled() || !template_url_service_) {
    return;
  }
  const TemplateURL* engine = template_url_service_->GetDefaultSearchProvider();
  std::optional<CommandBarWebResults> parsed;
  if (!json.empty() && engine) {
    parsed = ParseCommandBarWebSuggestions(
        json, input, ChromeAutocompleteSchemeClassifier(profile_),
        engine->GetEngineType(template_url_service_->search_terms_data()));
  }
  if (!parsed) {
    // A failed request hides older, now unrelated results.
    if (results_) {
      results_.reset();
      results_changed_.Run();
    }
    return;
  }
  results_ = std::move(parsed);
  results_changed_.Run();
}

}  // namespace ahoi
