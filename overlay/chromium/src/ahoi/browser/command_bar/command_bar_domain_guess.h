// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#ifndef AHOI_BROWSER_COMMAND_BAR_COMMAND_BAR_DOMAIN_GUESS_H_
#define AHOI_BROWSER_COMMAND_BAR_COMMAND_BAR_DOMAIN_GUESS_H_

#include <array>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "ahoi/browser/command_bar/command_bar_types.h"
#include "base/functional/callback.h"
#include "base/memory/weak_ptr.h"
#include "base/time/time.h"
#include "base/timer/timer.h"

namespace ahoi {

// The command bar's "guessed website" row: typed words such as
// "Schnäppchen Fuchs" become schnaeppchenfuchs.de when that host resolves in
// DNS. Only the host is looked up; no HTTP request is made. Same opt-in and
// eligibility as the web suggestions (IsWebSuggestEligible).

// Top-level domains the user may type as the last word ("fuchs de"). Without
// one the guess tries kDefaultGuessTlds in this order.
inline constexpr std::array<std::string_view, 12> kTypedGuessTlds = {
    "de", "com", "net", "org", "io", "eu", "at", "ch", "info", "shop", "app",
    "dev"};
// German default first. The only place that names the default domains.
inline constexpr std::array<std::string_view, 2> kDefaultGuessTlds = {"de",
                                                                      "com"};

// Hosts worth one DNS lookup each, in preference order: at most
// kDefaultGuessTlds.size(). Empty for input that cannot be a plain label
// (URL-shaped text, non-Latin letters, too short or too long).
std::vector<std::string> GuessDomainCandidates(std::u16string_view input);

// The row for a host that resolved: title = the host, second line
// `website_text` ("Website"), trailing hint `hint_text`, opens https://host/.
CommandBarSuggestion BuildGuessedSiteRow(std::string_view host,
                                         std::u16string website_text,
                                         std::u16string hint_text);

// DNS-only existence check, implemented on the profile's network context in
// the browser and by a fake in tests.
class CommandBarDomainResolver {
 public:
  using ResolvedCallback = base::OnceCallback<void(bool resolved)>;

  virtual ~CommandBarDomainResolver() = default;
  // Looks up `host`. The callback never runs after CancelAll() or after the
  // resolver is destroyed.
  virtual void Resolve(const std::string& host, ResolvedCallback callback) = 0;
  virtual void CancelAll() = 0;
};

// Debounces the input like the suggest request, resolves the candidates in
// parallel, drops stale lookups and gives up after kTimeout.
class CommandBarDomainGuesser {
 public:
  static constexpr base::TimeDelta kDebounce = base::Milliseconds(120);
  static constexpr base::TimeDelta kTimeout = base::Milliseconds(800);

  CommandBarDomainGuesser(std::unique_ptr<CommandBarDomainResolver> resolver,
                          base::RepeatingClosure result_changed);
  CommandBarDomainGuesser(const CommandBarDomainGuesser&) = delete;
  CommandBarDomainGuesser& operator=(const CommandBarDomainGuesser&) = delete;
  ~CommandBarDomainGuesser();

  // Called with every ranked input. `eligible` is IsWebSuggestEligible().
  void Update(std::u16string_view input, bool eligible);
  // The resolved host for exactly `input`, if any.
  std::optional<std::string> ResultFor(std::u16string_view input) const;
  void Reset();

 private:
  void Start();
  void OnResolved(int generation, size_t index, bool resolved);
  void OnTimeout(int generation);
  void Finish(std::optional<std::string> host);

  std::unique_ptr<CommandBarDomainResolver> resolver_;
  base::RepeatingClosure result_changed_;
  base::OneShotTimer debounce_timer_;
  base::OneShotTimer timeout_timer_;
  std::u16string requested_input_;
  std::vector<std::string> candidates_;
  // nullopt while a candidate's lookup is pending.
  std::vector<std::optional<bool>> answers_;
  int generation_ = 0;
  bool finished_ = false;
  std::u16string result_input_;
  std::optional<std::string> result_;
  base::WeakPtrFactory<CommandBarDomainGuesser> weak_ptr_factory_{this};
};

}  // namespace ahoi

#endif  // AHOI_BROWSER_COMMAND_BAR_COMMAND_BAR_DOMAIN_GUESS_H_
