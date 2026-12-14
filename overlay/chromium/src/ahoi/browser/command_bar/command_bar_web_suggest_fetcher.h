// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#ifndef AHOI_BROWSER_COMMAND_BAR_COMMAND_BAR_WEB_SUGGEST_FETCHER_H_
#define AHOI_BROWSER_COMMAND_BAR_COMMAND_BAR_WEB_SUGGEST_FETCHER_H_

#include <memory>
#include <optional>
#include <string>
#include <string_view>

#include "ahoi/browser/command_bar/command_bar_web_suggestions.h"
#include "base/functional/callback.h"
#include "base/memory/raw_ptr.h"
#include "base/memory/scoped_refptr.h"
#include "base/memory/weak_ptr.h"
#include "base/time/time.h"
#include "base/timer/timer.h"

class Profile;
class TemplateURLService;

namespace network {
class SharedURLLoaderFactory;
class SimpleURLLoader;
}  // namespace network

namespace ahoi {

// Asks the profile's default search engine for suggestions to the command
// bar's input. Opt-in: nothing is sent unless `search.suggest_enabled` is on,
// and an off-the-record profile never gets a fetcher. The request uses the
// engine's own suggestions URL (TemplateURLRef), is debounced, replaces any
// older request, carries no cookies, credentials or referrer, bypasses the
// HTTP cache, follows no redirect and is capped in size and time.
class CommandBarWebSuggestFetcher {
 public:
  static constexpr base::TimeDelta kDebounce = base::Milliseconds(120);
  static constexpr base::TimeDelta kTimeout = base::Seconds(3);
  static constexpr size_t kMaximumResponseBytes = 64u * 1024u;

  CommandBarWebSuggestFetcher(
      Profile* profile,
      TemplateURLService* template_url_service,
      scoped_refptr<network::SharedURLLoaderFactory> url_loader_factory,
      base::RepeatingClosure results_changed);
  CommandBarWebSuggestFetcher(const CommandBarWebSuggestFetcher&) = delete;
  CommandBarWebSuggestFetcher& operator=(const CommandBarWebSuggestFetcher&) =
      delete;
  ~CommandBarWebSuggestFetcher();

  // The profile is a regular one and its user turned web suggestions on.
  bool IsEnabled() const;

  // Called with every input the command bar ranks. A changed, eligible input
  // starts a request after kDebounce; anything else cancels the pending one.
  void Update(std::u16string_view input,
              CommandInputKind kind,
              bool site_search_mode);

  // Results for exactly `input`. While a request for a longer input is
  // pending, the previous results stay visible, but none of them can be the
  // Enter default.
  std::optional<CommandBarWebResults> ResultsFor(
      std::u16string_view input) const;

  // Drops the pending request and every result (the bar closed).
  void Reset();

  // The suggestions URL the default engine defines for `input`, or an empty
  // URL when it has none or it is not https.
  GURL BuildSuggestUrl(std::u16string_view input) const;

 private:
  void Start();
  void OnLoaded(std::u16string input, std::optional<std::string> body);

  raw_ptr<Profile> profile_;
  raw_ptr<TemplateURLService> template_url_service_;
  scoped_refptr<network::SharedURLLoaderFactory> url_loader_factory_;
  base::RepeatingClosure results_changed_;
  base::OneShotTimer debounce_timer_;
  std::u16string requested_input_;
  std::unique_ptr<network::SimpleURLLoader> loader_;
  std::optional<CommandBarWebResults> results_;
  base::WeakPtrFactory<CommandBarWebSuggestFetcher> weak_ptr_factory_{this};
};

}  // namespace ahoi

#endif  // AHOI_BROWSER_COMMAND_BAR_COMMAND_BAR_WEB_SUGGEST_FETCHER_H_
