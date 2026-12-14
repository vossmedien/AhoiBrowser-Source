// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

// The history half of the library surface. It reads and deletes through
// Chromium's HistoryService; both directions are asynchronous.

#include <algorithm>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <utility>

#include "ahoi/browser/control/handlers/library_actions.h"
#include "base/i18n/time_formatting.h"
#include "base/functional/bind.h"
#include "base/location.h"
#include "base/memory/weak_ptr.h"
#include "base/strings/string_number_conversions.h"
#include "base/strings/string_util.h"
#include "base/strings/utf_string_conversions.h"
#include "base/task/cancelable_task_tracker.h"
#include "base/timer/timer.h"
#include "base/values.h"
#include "chrome/browser/history/history_service_factory.h"
#include "chrome/browser/profiles/profile.h"
#include "components/history/core/browser/history_service.h"
#include "components/history/core/browser/history_types.h"
#include "components/history/core/browser/url_row.h"
#include "components/history/core/common/pref_names.h"
#include "components/prefs/pref_service.h"
#include "url/gurl.h"

namespace ahoi::control::library_actions {
namespace {

// The history backend normally answers in milliseconds; this budget only keeps
// a silent backend from leaving the client waiting.
constexpr base::TimeDelta kHistoryQueryBudget = base::Seconds(5);
// Deleting a large window can take far longer than a read. Past this budget the
// client hears that the result is unknown, because it can no longer be stopped.
constexpr base::TimeDelta kHistoryDeleteBudget = base::Seconds(60);
// ISO-8601 UTC timestamps are fixed-width.
constexpr size_t kIsoUtcSecondsLength = 20;
constexpr size_t kIsoUtcMillisecondsLength = 24;

// Parses the schema's date-time in its UTC form, whole seconds or the
// milliseconds `history.search` reports ("2026-10-29T10:00:00Z",
// "2026-10-29T10:00:00.000Z"). Field by field, because base::Time's free-form
// parser reads small years as other dates and rolls impossible days over, and
// a wrong window would hide or delete the wrong visits. Explicit offsets are
// rejected for the same reason.
std::optional<base::Time> ParseIsoUtc(std::string_view text) {
  const bool has_milliseconds = text.size() == kIsoUtcMillisecondsLength;
  if ((text.size() != kIsoUtcSecondsLength && !has_milliseconds) ||
      text[4] != '-' || text[7] != '-' || text[10] != 'T' || text[13] != ':' ||
      text[16] != ':' || text.back() != 'Z' ||
      (has_milliseconds && text[19] != '.')) {
    return std::nullopt;
  }
  const auto field = [text](size_t at, size_t length) -> std::optional<int> {
    const std::string_view digits = text.substr(at, length);
    int value = 0;
    return std::ranges::all_of(digits, base::IsAsciiDigit<char>) &&
                   base::StringToInt(digits, &value)
               ? std::make_optional(value)
               : std::nullopt;
  };
  const std::optional<int> year = field(0, 4);
  const std::optional<int> month = field(5, 2);
  const std::optional<int> day = field(8, 2);
  const std::optional<int> hour = field(11, 2);
  const std::optional<int> minute = field(14, 2);
  const std::optional<int> second = field(17, 2);
  const std::optional<int> millisecond =
      has_milliseconds ? field(20, 3) : std::make_optional(0);
  if (!year || !month || !day || !hour || !minute || !second || !millisecond) {
    return std::nullopt;
  }
  base::Time::Exploded exploded = {};
  exploded.year = *year;
  exploded.month = *month;
  exploded.day_of_month = *day;
  exploded.hour = *hour;
  exploded.minute = *minute;
  exploded.second = *second;
  exploded.millisecond = *millisecond;
  base::Time parsed;
  if (!base::Time::FromUTCExploded(exploded, &parsed)) {
    return std::nullopt;
  }
  // The conversion may roll February 31st into March; a round trip may not.
  base::Time::Exploded check = {};
  parsed.UTCExplode(&check);
  if (check.year != exploded.year || check.month != exploded.month ||
      check.day_of_month != exploded.day_of_month ||
      check.hour != exploded.hour || check.minute != exploded.minute ||
      check.second != exploded.second) {
    return std::nullopt;
  }
  return parsed;
}

// Reads an optional bound of a history window. False when one is there but
// unusable: ignoring it would answer with more history than was asked for, and
// Chromium's null time would silently mean "unbounded".
bool ReadHistoryBound(const ControlParams& params,
                      const char* key,
                      base::Time* bound) {
  const base::Value* value = params.Find(key);
  if (!value) {
    return true;
  }
  const std::optional<base::Time> parsed =
      value->is_string() ? ParseIsoUtc(value->GetString()) : std::nullopt;
  if (!parsed || parsed->is_null()) {
    return false;
  }
  *bound = *parsed;
  return true;
}

constexpr char kHistoryQueryTimeout[] =
    "the history backend did not answer within the budget";

// Owns everything one history query needs until its answer or its deadline
// arrives, so no callback captures a stack frame.
struct HistoryCall {
  DeferredCompletion done;
  base::OneShotTimer deadline;
  base::CancelableTaskTracker tracker;
};

void StartHistoryDeadline(const std::shared_ptr<HistoryCall>& call,
                          base::TimeDelta budget,
                          const char* message) {
  call->deadline.Start(
      FROM_HERE, budget,
      base::BindOnce(
          [](std::shared_ptr<HistoryCall> call, const char* message) {
            if (!call->done) {
              return;
            }
            std::move(call->done)
                .Run(ControlResult::Error("job_failed", message));
          },
          call, message));
}

// Moves a history.delete from counting to deleting. False when the count missed
// its deadline: that was answered as failed, and nothing may be deleted behind
// that answer.
bool BeginDeletion(const base::WeakPtr<history::HistoryService>& service,
                   const std::shared_ptr<HistoryCall>& call) {
  if (!service || !call->done) {
    return false;
  }
  // From here on the deletion runs to its end, so a timeout must not read as
  // "nothing happened".
  call->deadline.Stop();
  StartHistoryDeadline(
      call, kHistoryDeleteBudget,
      "the deletion did not finish within the budget and may still end");
  return true;
}

void FinishDeletion(std::shared_ptr<HistoryCall> call, int count) {
  call->deadline.Stop();
  if (!call->done) {
    return;
  }
  base::DictValue value;
  value.Set("ok", true);
  value.Set("deleted", count);
  std::move(call->done).Run(ControlResult::Success(std::move(value)));
}

// DeleteURLs() rather than an expiry with a time range: observers read a range
// as a request about that time. With one spanning all of history, autogenerated
// search engines go too, and tombstones reach other devices' visits of
// redirect sources.
void DeleteUrl(base::WeakPtr<history::HistoryService> service,
               std::shared_ptr<HistoryCall> call,
               const GURL& url,
               history::QueryURLAndVisitsResult counted) {
  if (!BeginDeletion(service, call)) {
    return;
  }
  const int count =
      counted.success ? static_cast<int>(counted.visits.size()) : 0;
  service->DeleteURLs({url});
  // DeleteURLs() takes no callback. This query queues behind it on the history
  // sequence, so its reply marks the deletion's end.
  service->QueryURL(
      url,
      base::BindOnce(
          [](std::shared_ptr<HistoryCall> call, int count,
             history::QueryURLResult) { FinishDeletion(std::move(call), count); },
          call, count),
      &call->tracker);
}

void DeleteWindow(base::WeakPtr<history::HistoryService> service,
                  std::shared_ptr<HistoryCall> call,
                  base::Time begin,
                  base::Time end,
                  history::QueryResults counted) {
  if (!BeginDeletion(service, call)) {
    return;
  }
  service->ExpireHistoryBetween(
      /*restrict_urls=*/{}, std::nullopt, begin, end, /*user_initiated=*/true,
      base::BindOnce(&FinishDeletion, call,
                     static_cast<int>(counted.size())),
      &call->tracker);
}

}  // namespace

void SearchHistory(Profile* profile,
                   const ControlParams& params,
                   DeferredCompletion done) {
  std::string query;
  if (const std::string* requested = params.FindString("query")) {
    query = *requested;
  } else if (params.Find("query")) {
    std::move(done).Run(
        ControlResult::Error("invalid_params", "query must be a string"));
    return;
  }
  int limit = 100;
  if (const std::optional<int> requested_limit = params.FindInt("limit")) {
    if (*requested_limit < 1 || *requested_limit > 1000) {
      std::move(done).Run(ControlResult::Error(
          "invalid_params", "limit must be between 1 and 1000"));
      return;
    }
    limit = *requested_limit;
  }
  base::Time begin;
  base::Time end;
  if (!ReadHistoryBound(params, "from", &begin) ||
      !ReadHistoryBound(params, "to", &end)) {
    std::move(done).Run(ControlResult::Error(
        "invalid_params", "from and to must be ISO-8601 UTC date-times"));
    return;
  }
  if (!profile) {
    std::move(done).Run(
        ControlResult::Error("internal", "profile is unavailable"));
    return;
  }
  history::HistoryService* service = HistoryServiceFactory::GetForProfile(
      profile, ServiceAccessType::EXPLICIT_ACCESS);
  if (!service) {
    std::move(done).Run(
        ControlResult::Error("internal", "history service is unavailable"));
    return;
  }

  history::QueryOptions options;
  options.begin_time = begin;
  options.end_time = end;
  options.max_count = limit;
  options.duplicate_policy = history::QueryOptions::REMOVE_ALL_DUPLICATES;
  options.visit_order = history::QueryOptions::RECENT_FIRST;

  // QueryHistory only answers asynchronously, and Chromium forbids blocking the
  // UI thread, so the answer completes the call. The deadline guarantees that a
  // silent backend still ends the call instead of leaving the client waiting.
  auto call = std::make_shared<HistoryCall>();
  call->done = std::move(done);
  StartHistoryDeadline(call, kHistoryQueryBudget, kHistoryQueryTimeout);
  service->QueryHistory(
      base::UTF8ToUTF16(query), options,
      base::BindOnce(
          [](std::shared_ptr<HistoryCall> call, history::QueryResults results) {
            call->deadline.Stop();
            if (!call->done) {
              return;
            }
            base::ListValue entries;
            for (const history::URLResult& result : results) {
              if (result.hidden() || result.blocked_visit()) {
                continue;
              }
              base::DictValue entry;
              entry.Set("id",
                        base::NumberToString(
                            result.visit_id() != history::kInvalidVisitID
                                ? result.visit_id()
                                : result.id()));
              entry.Set("url", result.url().spec());
              entry.Set("title", base::UTF16ToUTF8(result.title()));
              // The matched visit's time is exact; the row's last visit is the
              // fallback for a deduplicated result without a visit id.
              entry.Set("visitedAt", base::TimeFormatAsIso8601(
                                         result.visit_time().is_null()
                                             ? result.last_visit()
                                             : result.visit_time()));
              entries.Append(std::move(entry));
            }
            base::DictValue value;
            value.Set("entries", std::move(entries));
            std::move(call->done).Run(ControlResult::Success(std::move(value)));
          },
          call),
      &call->tracker);
}

ControlResult ValidateHistoryDelete(const ControlParams& params) {
  const base::Value* confirm = params.Find("confirm");
  if (!confirm || !confirm->is_bool() || !confirm->GetBool()) {
    return ControlResult::Error(
        "invalid_params", "history.delete requires confirm:true");
  }
  const base::Value* url = params.Find("url");
  const base::Value* from = params.Find("from");
  const base::Value* to = params.Find("to");
  if (url) {
    // Both together would read like "this URL in this window", and silently
    // deleting the URL's whole history would be the wrong answer to that.
    if (from || to) {
      return ControlResult::Error("invalid_params",
                                  "url cannot be combined with from or to");
    }
    const GURL parsed(url->is_string() ? url->GetString() : std::string());
    return parsed.is_valid() && parsed.has_scheme()
               ? ControlResult::Success(base::DictValue())
               : ControlResult::Error("invalid_params",
                                      "url is not a valid URL");
  }
  if (!from || !to || !from->is_string() || !to->is_string()) {
    return ControlResult::Error(
        "invalid_params", "either url or from and to are required");
  }
  const std::optional<base::Time> begin = ParseIsoUtc(from->GetString());
  const std::optional<base::Time> end = ParseIsoUtc(to->GetString());
  if (!begin || !end) {
    return ControlResult::Error("invalid_params",
                                "from and to must be ISO-8601 UTC");
  }
  // History reads a null begin or end as unbounded and two of them as "delete
  // everything", and Chromium's null time is the year 1601. No visit predates
  // the Unix epoch, so starting after it keeps a range a range.
  return *begin > base::Time::UnixEpoch() && *begin < *end
             ? ControlResult::Success(base::DictValue())
             : ControlResult::Error("invalid_params",
                                    "from must be after 1970 and before to");
}

void DeleteHistory(Profile* profile,
                   const ControlParams& params,
                   DeferredCompletion done) {
  if (ControlResult invalid = ValidateHistoryDelete(params); !invalid.ok) {
    std::move(done).Run(std::move(invalid));
    return;
  }
  if (!profile) {
    std::move(done).Run(
        ControlResult::Error("internal", "profile is unavailable"));
    return;
  }
  // The same policy that locks the history page locks this tool.
  if (!profile->GetPrefs()->GetBoolean(prefs::kAllowDeletingBrowserHistory)) {
    std::move(done).Run(ControlResult::Error(
        "conflict", "a policy does not allow deleting browser history"));
    return;
  }
  history::HistoryService* service = HistoryServiceFactory::GetForProfile(
      profile, ServiceAccessType::EXPLICIT_ACCESS);
  if (!service) {
    std::move(done).Run(
        ControlResult::Error("internal", "history service is unavailable"));
    return;
  }
  // Neither deletion reports a count, so the visits are counted first and
  // `deleted` is that number. Both steps run on the history sequence.
  auto call = std::make_shared<HistoryCall>();
  call->done = std::move(done);
  StartHistoryDeadline(call, kHistoryQueryBudget, kHistoryQueryTimeout);
  if (const std::string* url = params.FindString("url")) {
    const GURL target(*url);
    service->QueryURLAndVisits(
        target, history::VisitQuery404sPolicy::kInclude404s,
        base::BindOnce(&DeleteUrl, service->AsWeakPtr(), call, target),
        &call->tracker);
    return;
  }
  history::QueryOptions options;
  options.begin_time = *ParseIsoUtc(*params.FindString("from"));
  options.end_time = *ParseIsoUtc(*params.FindString("to"));
  options.max_count = 0;
  options.duplicate_policy = history::QueryOptions::KEEP_ALL_DUPLICATES;
  service->QueryHistory(
      u"", options,
      base::BindOnce(&DeleteWindow, service->AsWeakPtr(), call,
                     options.begin_time, options.end_time),
      &call->tracker);
}

}  // namespace ahoi::control::library_actions
