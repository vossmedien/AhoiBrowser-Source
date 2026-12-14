// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#include "ahoi/browser/command_bar/command_bar_domain_guess.h"

#include <algorithm>
#include <utility>

#include "base/functional/bind.h"
#include "base/i18n/case_conversion.h"
#include "base/location.h"
#include "base/strings/strcat.h"
#include "base/strings/string_split.h"
#include "base/strings/string_util.h"
#include "base/strings/utf_string_conversions.h"
#include "third_party/icu/source/common/unicode/normalizer2.h"
#include "third_party/icu/source/common/unicode/uchar.h"
#include "third_party/icu/source/common/unicode/unistr.h"
#include "url/gurl.h"

namespace ahoi {

namespace {

constexpr size_t kMinimumLabelLength = 2u;
constexpr size_t kMaximumLabelLength = 63u;
// Matches the suggest request's input limit; longer text is no site name.
constexpr size_t kMaximumGuessInputLength = 256u;

std::u16string Normalize(const icu::Normalizer2* normalizer,
                         const std::u16string& text) {
  UErrorCode status = U_ZERO_ERROR;
  const icu::UnicodeString normalized = normalizer->normalize(
      icu::UnicodeString(false, text.data(), static_cast<int32_t>(text.size())),
      status);
  if (U_FAILURE(status)) {
    return text;
  }
  return std::u16string(normalized.getBuffer(),
                        static_cast<size_t>(normalized.length()));
}

// Lower case, German umlauts spelled out (ä → ae, ß → ss) and every other
// diacritic removed (é → e).
std::u16string FoldForLabel(std::u16string_view input) {
  UErrorCode status = U_ZERO_ERROR;
  const icu::Normalizer2* nfc = icu::Normalizer2::getNFCInstance(status);
  const icu::Normalizer2* nfd = icu::Normalizer2::getNFDInstance(status);
  if (U_FAILURE(status) || !nfc || !nfd) {
    return base::i18n::ToLower(input);
  }
  const std::u16string lower =
      Normalize(nfc, base::i18n::ToLower(input));
  std::u16string expanded;
  expanded.reserve(lower.size() + 8u);
  for (const char16_t c : lower) {
    switch (c) {
      case u'ä':
        expanded.append(u"ae");
        break;
      case u'ö':
        expanded.append(u"oe");
        break;
      case u'ü':
        expanded.append(u"ue");
        break;
      case u'ß':
        expanded.append(u"ss");
        break;
      default:
        expanded.push_back(c);
    }
  }
  const std::u16string decomposed = Normalize(nfd, expanded);
  std::u16string folded;
  folded.reserve(decomposed.size());
  for (const char16_t c : decomposed) {
    if (u_charType(c) != U_NON_SPACING_MARK) {
      folded.push_back(c);
    }
  }
  return folded;
}

// The LDH characters of one folded word. Punctuation and apostrophes are
// dropped; any other non-ASCII character means the word is no ASCII label.
std::optional<std::string> LabelPart(std::u16string_view word) {
  std::string part;
  for (const char16_t c : word) {
    if ((c >= u'a' && c <= u'z') || (c >= u'0' && c <= u'9') || c == u'-') {
      part.push_back(static_cast<char>(c));
    } else if (c < 0x80 || u_ispunct(c) || u_isUWhiteSpace(c)) {
      continue;
    } else {
      return std::nullopt;
    }
  }
  return part;
}

bool IsValidLabel(std::string_view label) {
  // "xn--" style labels are reserved for IDNA; a guess never produces one.
  return label.size() >= kMinimumLabelLength &&
         label.size() <= kMaximumLabelLength && label.front() != '-' &&
         label.back() != '-' &&
         !(label.size() >= 4u && label.substr(2u, 2u) == "--");
}

}  // namespace

std::vector<std::string> GuessDomainCandidates(std::u16string_view input) {
  const std::u16string_view trimmed =
      base::TrimWhitespace(input, base::TrimPositions::TRIM_ALL);
  if (trimmed.empty() || trimmed.size() > kMaximumGuessInputLength ||
      trimmed.find_first_of(u"./:@\\?#=&%") != std::u16string_view::npos) {
    // URL-shaped text is the typed-URL rule's business.
    return {};
  }
  const std::vector<std::u16string> words =
      base::SplitString(FoldForLabel(trimmed), base::kWhitespaceUTF16,
                        base::TRIM_WHITESPACE, base::SPLIT_WANT_NONEMPTY);
  std::vector<std::string> parts;
  for (const std::u16string& word : words) {
    std::optional<std::string> part = LabelPart(word);
    if (!part.has_value()) {
      return {};
    }
    if (!part->empty()) {
      parts.push_back(std::move(*part));
    }
  }
  if (parts.empty()) {
    return {};
  }

  std::vector<std::string_view> tlds(kDefaultGuessTlds.begin(),
                                     kDefaultGuessTlds.end());
  if (parts.size() > 1u &&
      std::ranges::find(kTypedGuessTlds, parts.back()) !=
          kTypedGuessTlds.end()) {
    tlds = {parts.back()};
    parts.pop_back();
  }
  std::string label = base::StrCat(
      std::vector<std::string_view>(parts.begin(), parts.end()));
  label = std::string(base::TrimString(label, "-", base::TRIM_ALL));
  if (!IsValidLabel(label)) {
    return {};
  }
  std::vector<std::string> candidates;
  for (const std::string_view tld : tlds) {
    candidates.push_back(base::StrCat({label, ".", tld}));
  }
  return candidates;
}

CommandBarSuggestion BuildGuessedSiteRow(std::string_view host,
                                         std::u16string website_text,
                                         std::u16string hint_text) {
  return {
      .kind = CommandBarSuggestionKind::kWebGuessedSite,
      .title = base::UTF8ToUTF16(host),
      .subtitle = std::move(website_text),
      .secondary_text = std::move(hint_text),
      .destination_url = GURL(base::StrCat({"https://", host, "/"})),
  };
}

CommandBarDomainGuesser::CommandBarDomainGuesser(
    std::unique_ptr<CommandBarDomainResolver> resolver,
    base::RepeatingClosure result_changed)
    : resolver_(std::move(resolver)),
      result_changed_(std::move(result_changed)) {}

CommandBarDomainGuesser::~CommandBarDomainGuesser() = default;

void CommandBarDomainGuesser::Update(std::u16string_view input,
                                     bool eligible) {
  const std::u16string trimmed(
      base::TrimWhitespace(input, base::TrimPositions::TRIM_ALL));
  if (!eligible || GuessDomainCandidates(trimmed).empty()) {
    Reset();
    return;
  }
  if (trimmed == requested_input_) {
    return;
  }
  // A newer keystroke cancels every older lookup.
  ++generation_;
  if (resolver_) {
    resolver_->CancelAll();
  }
  timeout_timer_.Stop();
  requested_input_ = trimmed;
  candidates_.clear();
  answers_.clear();
  finished_ = false;
  debounce_timer_.Start(FROM_HERE, kDebounce,
                        base::BindOnce(&CommandBarDomainGuesser::Start,
                                       weak_ptr_factory_.GetWeakPtr()));
}

std::optional<std::string> CommandBarDomainGuesser::ResultFor(
    std::u16string_view input) const {
  if (!result_.has_value() ||
      result_input_ !=
          base::TrimWhitespace(input, base::TrimPositions::TRIM_ALL)) {
    return std::nullopt;
  }
  return result_;
}

void CommandBarDomainGuesser::Reset() {
  ++generation_;
  debounce_timer_.Stop();
  timeout_timer_.Stop();
  if (resolver_) {
    resolver_->CancelAll();
  }
  requested_input_.clear();
  candidates_.clear();
  answers_.clear();
  finished_ = false;
  const bool had_result = result_.has_value();
  result_.reset();
  result_input_.clear();
  if (had_result && result_changed_) {
    result_changed_.Run();
  }
}

void CommandBarDomainGuesser::Start() {
  if (!resolver_ || requested_input_.empty()) {
    return;
  }
  candidates_ = GuessDomainCandidates(requested_input_);
  answers_.assign(candidates_.size(), std::nullopt);
  if (candidates_.empty()) {
    Finish(std::nullopt);
    return;
  }
  const int generation = generation_;
  timeout_timer_.Start(FROM_HERE, kTimeout,
                       base::BindOnce(&CommandBarDomainGuesser::OnTimeout,
                                      weak_ptr_factory_.GetWeakPtr(),
                                      generation));
  for (size_t index = 0; index < candidates_.size(); ++index) {
    resolver_->Resolve(
        candidates_[index],
        base::BindOnce(&CommandBarDomainGuesser::OnResolved,
                       weak_ptr_factory_.GetWeakPtr(), generation, index));
    if (generation != generation_) {
      return;  // A synchronous answer finished or replaced this round.
    }
  }
}

void CommandBarDomainGuesser::OnResolved(int generation,
                                         size_t index,
                                         bool resolved) {
  if (generation != generation_ || finished_ || index >= answers_.size()) {
    return;
  }
  answers_[index] = resolved;
  // The first candidate that resolved wins once every preferred candidate
  // before it answered "no".
  for (size_t candidate = 0; candidate < answers_.size(); ++candidate) {
    if (!answers_[candidate].has_value()) {
      return;
    }
    if (*answers_[candidate]) {
      Finish(candidates_[candidate]);
      return;
    }
  }
  Finish(std::nullopt);
}

void CommandBarDomainGuesser::OnTimeout(int generation) {
  if (generation != generation_ || finished_) {
    return;
  }
  // Slow lookups count as "no"; the first resolved one in order wins.
  for (size_t candidate = 0; candidate < answers_.size(); ++candidate) {
    if (answers_[candidate].value_or(false)) {
      Finish(candidates_[candidate]);
      return;
    }
  }
  Finish(std::nullopt);
}

void CommandBarDomainGuesser::Finish(std::optional<std::string> host) {
  // Lookups still running answer into a finished round and are ignored; the
  // resolver is not torn down from inside one of its own callbacks.
  finished_ = true;
  timeout_timer_.Stop();
  const bool changed =
      host != result_ || (host.has_value() && result_input_ != requested_input_);
  result_ = std::move(host);
  result_input_ = result_.has_value() ? requested_input_ : std::u16string();
  if (changed && result_changed_) {
    result_changed_.Run();
  }
}

}  // namespace ahoi
