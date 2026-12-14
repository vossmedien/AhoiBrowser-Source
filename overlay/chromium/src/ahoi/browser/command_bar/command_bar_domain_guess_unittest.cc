// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#include "ahoi/browser/command_bar/command_bar_domain_guess.h"

#include <map>
#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "ahoi/browser/command_bar/command_bar_web_suggestions.h"
#include "base/functional/bind.h"
#include "base/memory/raw_ptr.h"
#include "base/test/task_environment.h"
#include "testing/gtest/include/gtest/gtest.h"
#include "url/gurl.h"

namespace ahoi {

namespace {

using Candidates = std::vector<std::string>;

// Records every lookup; the test answers them by host.
class FakeDomainResolver final : public CommandBarDomainResolver {
 public:
  struct State {
    std::vector<std::string> requested;
    std::map<std::string, ResolvedCallback> pending;
    int cancel_count = 0;
  };

  explicit FakeDomainResolver(State* state) : state_(state) {}

  void Resolve(const std::string& host, ResolvedCallback callback) override {
    state_->requested.push_back(host);
    state_->pending[host] = std::move(callback);
  }
  void CancelAll() override {
    ++state_->cancel_count;
    state_->pending.clear();
  }

 private:
  raw_ptr<State> state_;
};

class CommandBarDomainGuesserTest : public testing::Test {
 protected:
  CommandBarDomainGuesserTest()
      : guesser_(std::make_unique<FakeDomainResolver>(&state_),
                 base::BindRepeating([](int* count) { ++*count; },
                                     &changed_count_)) {}

  void Answer(const std::string& host, bool resolved) {
    auto it = state_.pending.find(host);
    ASSERT_NE(it, state_.pending.end()) << host;
    auto callback = std::move(it->second);
    state_.pending.erase(it);
    std::move(callback).Run(resolved);
  }

  base::test::TaskEnvironment task_environment_{
      base::test::TaskEnvironment::TimeSource::MOCK_TIME};
  FakeDomainResolver::State state_;
  int changed_count_ = 0;
  CommandBarDomainGuesser guesser_;
};

}  // namespace

TEST(CommandBarDomainGuessTest, FoldsUmlautsSpacesAndCase) {
  EXPECT_EQ(GuessDomainCandidates(u"Schnäppchen Fuchs"),
            (Candidates{"schnaeppchenfuchs.de", "schnaeppchenfuchs.com"}));
  EXPECT_EQ(GuessDomainCandidates(u"schnäppchenfuchs"),
            (Candidates{"schnaeppchenfuchs.de", "schnaeppchenfuchs.com"}));
  EXPECT_EQ(GuessDomainCandidates(u"GRÜNE ÖKO-STRAẞE")[0],
            "grueneoeko-strasse.de");
  // Decomposed input (a + combining diaeresis) folds the same way.
  EXPECT_EQ(GuessDomainCandidates(u"schäfer")[0], "schaefer.de");
  // Other diacritics are stripped, punctuation and apostrophes dropped.
  EXPECT_EQ(GuessDomainCandidates(u"Café Noir")[0], "cafenoir.de");
  EXPECT_EQ(GuessDomainCandidates(u"Mc Donald’s!")[0], "mcdonalds.de");
  EXPECT_EQ(GuessDomainCandidates(u"rock 'n' roll")[0], "rocknroll.de");
}

TEST(CommandBarDomainGuessTest, TypedTldWordPicksTheDomain) {
  EXPECT_EQ(GuessDomainCandidates(u"schnäppchenfuchs de"),
            (Candidates{"schnaeppchenfuchs.de"}));
  EXPECT_EQ(GuessDomainCandidates(u"heise online io"),
            (Candidates{"heiseonline.io"}));
  EXPECT_EQ(GuessDomainCandidates(u"Zalando CH"), (Candidates{"zalando.ch"}));
  // A lone TLD word is a name, not a domain ending.
  EXPECT_EQ(GuessDomainCandidates(u"info"),
            (Candidates{"info.de", "info.com"}));
  // An unknown last word stays part of the label.
  EXPECT_EQ(GuessDomainCandidates(u"fuchs xyz")[0], "fuchsxyz.de");
  // The default list keeps the German default first.
  EXPECT_EQ(kDefaultGuessTlds[0], "de");
}

TEST(CommandBarDomainGuessTest, RejectsWhatCannotBeALabel) {
  EXPECT_TRUE(GuessDomainCandidates(u"").empty());
  EXPECT_TRUE(GuessDomainCandidates(u"   ").empty());
  EXPECT_TRUE(GuessDomainCandidates(u"a").empty());       // too short
  EXPECT_TRUE(GuessDomainCandidates(u"a de").empty());    // label too short
  EXPECT_TRUE(GuessDomainCandidates(u"!!!").empty());
  EXPECT_TRUE(GuessDomainCandidates(u"-fuchs-").size() == 2u);  // trimmed
  EXPECT_TRUE(GuessDomainCandidates(std::u16string(64, u'a')).empty());
  EXPECT_EQ(GuessDomainCandidates(std::u16string(63, u'a')).size(), 2u);
  EXPECT_TRUE(GuessDomainCandidates(u"xn--fuchs").empty());
  EXPECT_TRUE(GuessDomainCandidates(u"Москва").empty());  // no IDN guess
  EXPECT_TRUE(GuessDomainCandidates(u"東京").empty());
}

TEST(CommandBarDomainGuessTest, UrlShapedInputGivesNothing) {
  EXPECT_TRUE(GuessDomainCandidates(u"schnaeppchenfuchs.de").empty());
  EXPECT_TRUE(GuessDomainCandidates(u"https://fuchs").empty());
  EXPECT_TRUE(GuessDomainCandidates(u"fuchs/deals").empty());
  EXPECT_TRUE(GuessDomainCandidates(u"user@fuchs").empty());
  EXPECT_TRUE(GuessDomainCandidates(u"fuchs?q=1").empty());
}

TEST(CommandBarDomainGuessTest, RowOpensTheHttpsSite) {
  const CommandBarSuggestion row =
      BuildGuessedSiteRow("schnaeppchenfuchs.de", u"Website", u"Vorschau");
  EXPECT_EQ(row.kind, CommandBarSuggestionKind::kWebGuessedSite);
  EXPECT_EQ(row.title, u"schnaeppchenfuchs.de");
  EXPECT_EQ(row.subtitle, u"Website");
  EXPECT_EQ(row.secondary_text, u"Vorschau");
  EXPECT_EQ(row.destination_url, GURL("https://schnaeppchenfuchs.de/"));
  EXPECT_FALSE(row.is_default);
  EXPECT_TRUE(IsWebSuggestion(row));
}

TEST_F(CommandBarDomainGuesserTest, ResolvesDebouncedAndPrefersDe) {
  guesser_.Update(u"Schnäppchen Fuchs", /*eligible=*/true);
  EXPECT_TRUE(state_.requested.empty());  // debounced
  task_environment_.FastForwardBy(CommandBarDomainGuesser::kDebounce);
  EXPECT_EQ(state_.requested,
            (std::vector<std::string>{"schnaeppchenfuchs.de",
                                      "schnaeppchenfuchs.com"}));
  // .com answers first, but .de is preferred and still pending.
  Answer("schnaeppchenfuchs.com", true);
  EXPECT_FALSE(guesser_.ResultFor(u"Schnäppchen Fuchs"));
  Answer("schnaeppchenfuchs.de", true);
  EXPECT_EQ(guesser_.ResultFor(u"Schnäppchen Fuchs"), "schnaeppchenfuchs.de");
  EXPECT_EQ(changed_count_, 1);
  // Only for exactly that input.
  EXPECT_FALSE(guesser_.ResultFor(u"Schnäppchen Fuch"));
}

TEST_F(CommandBarDomainGuesserTest, FallsBackToComWhenDeDoesNotResolve) {
  guesser_.Update(u"fuchsbau", true);
  task_environment_.FastForwardBy(CommandBarDomainGuesser::kDebounce);
  Answer("fuchsbau.de", false);
  EXPECT_FALSE(guesser_.ResultFor(u"fuchsbau"));
  Answer("fuchsbau.com", true);
  EXPECT_EQ(guesser_.ResultFor(u"fuchsbau"), "fuchsbau.com");
}

TEST_F(CommandBarDomainGuesserTest, NothingResolvesNoRow) {
  guesser_.Update(u"fuchsbau", true);
  task_environment_.FastForwardBy(CommandBarDomainGuesser::kDebounce);
  Answer("fuchsbau.de", false);
  Answer("fuchsbau.com", false);
  EXPECT_FALSE(guesser_.ResultFor(u"fuchsbau"));
  EXPECT_EQ(changed_count_, 0);
}

TEST_F(CommandBarDomainGuesserTest, TimeoutTakesWhatResolvedSoFar) {
  guesser_.Update(u"fuchsbau", true);
  task_environment_.FastForwardBy(CommandBarDomainGuesser::kDebounce);
  Answer("fuchsbau.com", true);
  // .de never answers within the timeout: the slow lookup counts as "no".
  task_environment_.FastForwardBy(CommandBarDomainGuesser::kTimeout);
  EXPECT_EQ(guesser_.ResultFor(u"fuchsbau"), "fuchsbau.com");
}

TEST_F(CommandBarDomainGuesserTest, NewInputCancelsStaleLookups) {
  guesser_.Update(u"fuchs", true);
  task_environment_.FastForwardBy(CommandBarDomainGuesser::kDebounce);
  ASSERT_EQ(state_.pending.size(), 2u);
  auto stale = std::move(state_.pending.at("fuchs.de"));
  guesser_.Update(u"fuchsbau", true);
  EXPECT_TRUE(state_.pending.empty());  // cancelled
  std::move(stale).Run(true);           // a late answer is ignored
  EXPECT_FALSE(guesser_.ResultFor(u"fuchs"));
  EXPECT_FALSE(guesser_.ResultFor(u"fuchsbau"));
  task_environment_.FastForwardBy(CommandBarDomainGuesser::kDebounce);
  EXPECT_EQ(state_.pending.size(), 2u);
  EXPECT_TRUE(state_.pending.contains("fuchsbau.de"));
}

TEST_F(CommandBarDomainGuesserTest, IneligibleInputNeverResolves) {
  // Opt-in off, a private window, a typed URL, a local scope, a shortcut or
  // website search: IsWebSuggestEligible() says no and nothing is looked up.
  guesser_.Update(u"fuchs", /*eligible=*/false);
  task_environment_.FastForwardBy(CommandBarDomainGuesser::kTimeout);
  EXPECT_TRUE(state_.requested.empty());
  EXPECT_FALSE(IsWebSuggestEligible(false, false,
                                    CommandInputKind::kLocalOrSearch, false,
                                    u"fuchs"));
  EXPECT_FALSE(IsWebSuggestEligible(true, true,
                                    CommandInputKind::kLocalOrSearch, false,
                                    u"fuchs"));
  EXPECT_FALSE(IsWebSuggestEligible(true, false, CommandInputKind::kUrl, false,
                                    u"fuchs.de"));

  // A result disappears as soon as the input becomes ineligible.
  guesser_.Update(u"fuchs", true);
  task_environment_.FastForwardBy(CommandBarDomainGuesser::kDebounce);
  Answer("fuchs.de", true);
  ASSERT_TRUE(guesser_.ResultFor(u"fuchs"));
  guesser_.Update(u"fuchs", false);
  EXPECT_FALSE(guesser_.ResultFor(u"fuchs"));
}

TEST_F(CommandBarDomainGuesserTest, UrlShapedInputIsNotLookedUp) {
  guesser_.Update(u"fuchs.de", true);
  task_environment_.FastForwardBy(CommandBarDomainGuesser::kTimeout);
  EXPECT_TRUE(state_.requested.empty());
}

}  // namespace ahoi
