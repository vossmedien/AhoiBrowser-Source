// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

// P12 `batch` request parsing and result assembly, and the text helpers the
// indicator and the events use (DisplayClientName, OneLine, UrlWithoutQuery).

#include <string>

#include "ahoi/browser/control/control_batch.h"
#include "ahoi/browser/control/control_text.h"
#include "base/json/json_reader.h"
#include "base/strings/string_util.h"
#include "base/values.h"
#include "testing/gtest/include/gtest/gtest.h"
#include "url/gurl.h"

namespace ahoi::control {
namespace {

base::DictValue Params(const char* json) {
  std::optional<base::Value> value =
      base::JSONReader::Read(json, base::JSON_PARSE_RFC);
  EXPECT_TRUE(value && value->is_dict());
  return value ? std::move(*value).TakeDict() : base::DictValue();
}

Response Ok(const char* payload_json) {
  Response response;
  response.ok = true;
  response.payload = Params(payload_json);
  return response;
}

Response Failed(ErrorCode code, std::string message) {
  Response response;
  response.ok = false;
  response.error = code;
  response.message = std::move(message);
  return response;
}

TEST(BatchRequestTest, ParsesStepsInOrderWithDefaults) {
  const BatchRequest request = ParseBatchRequest(Params(R"({"steps": [
      {"method": "tab.list"},
      {"method": "page.click", "params": {"tabId": "t", "ref": "e4"}}]})"));
  ASSERT_TRUE(request.ok) << request.message;
  EXPECT_TRUE(request.stop_on_error);
  ASSERT_EQ(request.steps.size(), 2u);
  EXPECT_EQ(request.steps[0].method, "tab.list");
  EXPECT_TRUE(request.steps[0].params.empty());
  EXPECT_EQ(*request.steps[1].params.FindString("ref"), "e4");

  EXPECT_FALSE(ParseBatchRequest(
                   Params(R"({"steps": [{"method": "a.b"}],
                              "stopOnError": false})"))
                   .stop_on_error);
}

TEST(BatchRequestTest, RejectsMalformedAndForbiddenSteps) {
  const char* bad[] = {
      R"({})",
      R"({"steps": []})",
      R"({"steps": {}})",
      R"({"steps": [{"method": "tab.list"}], "extra": 1})",
      R"({"steps": [{"method": "tab.list"}], "stopOnError": "yes"})",
      R"({"steps": ["tab.list"]})",
      R"({"steps": [{"method": ""}]})",
      R"({"steps": [{"method": "tab.list", "id": 3}]})",
      R"({"steps": [{"method": "tab.list", "params": []}]})",
      // A batch cannot nest, and a step cannot re-authenticate.
      R"({"steps": [{"method": "batch", "params": {"steps": []}}]})",
      R"({"steps": [{"method": "session.hello"}]})",
  };
  for (const char* json : bad) {
    const BatchRequest request = ParseBatchRequest(Params(json));
    EXPECT_FALSE(request.ok) << json;
    EXPECT_FALSE(request.message.empty()) << json;
  }
}

TEST(BatchRequestTest, CapsTheNumberOfSteps) {
  base::ListValue steps;
  for (size_t i = 0; i <= kMaxBatchSteps; ++i) {
    steps.Append(base::DictValue().Set("method", "tab.list"));
  }
  base::DictValue params;
  params.Set("steps", steps.Clone());
  EXPECT_FALSE(ParseBatchRequest(params).ok);
  steps.erase(steps.begin());
  params.Set("steps", std::move(steps));
  EXPECT_TRUE(ParseBatchRequest(params).ok);
}

TEST(BatchOutcomeTest, StopsAtTheFirstErrorWhenAsked) {
  BatchOutcome outcome;
  EXPECT_TRUE(outcome.Add(Ok(R"({"tabs": []})"), true));
  EXPECT_FALSE(outcome.Add(
      Failed(ErrorCode::kScopeDenied, "needs page_script"), true));
  const base::DictValue result = std::move(outcome).Finish(3);
  EXPECT_EQ(result.FindInt("completed"), 2);
  EXPECT_EQ(result.FindInt("failed"), 1);
  EXPECT_EQ(result.FindBool("stopped"), true);
  const base::ListValue& results = *result.FindList("results");
  ASSERT_EQ(results.size(), 2u);
  EXPECT_EQ(results[0].GetDict().FindBool("ok"), true);
  const base::DictValue& failed = results[1].GetDict();
  EXPECT_EQ(failed.FindBool("ok"), false);
  EXPECT_EQ(*failed.FindStringByDottedPath("error.code"), "scope_denied");
  // results[i] answers steps[i]; an entry does not repeat index or method.
  EXPECT_FALSE(failed.contains("index"));
  EXPECT_FALSE(failed.contains("method"));
}

TEST(BatchOutcomeTest, ContinuesAfterAnErrorWithoutStopOnError) {
  BatchOutcome outcome;
  EXPECT_TRUE(outcome.Add(Failed(ErrorCode::kNotFound, "gone"),
                          /*stop_on_error=*/false));
  EXPECT_TRUE(outcome.Add(Ok("{}"), false));
  const base::DictValue result = std::move(outcome).Finish(2);
  EXPECT_EQ(result.FindBool("stopped"), false);
  EXPECT_EQ(result.FindInt("failed"), 1);
}

TEST(BatchOutcomeTest, OmitsAResultBeyondTheSizeBudget) {
  BatchOutcome outcome;
  base::DictValue huge;
  huge.Set("text", std::string(kMaxBatchResultBytes + 1, 'a'));
  Response response;
  response.ok = true;
  response.payload = std::move(huge);
  EXPECT_FALSE(outcome.Add(response, false));
  const base::DictValue result = std::move(outcome).Finish(2);
  const base::DictValue& entry = (*result.FindList("results"))[0].GetDict();
  EXPECT_EQ(*entry.FindString("resultOmitted"), "too_large");
  EXPECT_FALSE(entry.contains("result"));
  EXPECT_EQ(result.FindBool("stopped"), true);
}

TEST(ControlTextTest, DisplayClientNameStripsControlAndBidiCharacters) {
  EXPECT_EQ(DisplayClientName("Claude Code"), "Claude Code");
  EXPECT_EQ(DisplayClientName("Codex\n\tCLI"), "Codex CLI");
  EXPECT_EQ(DisplayClientName("evil\xE2\x80\xAE" "edoc"), "eviledoc");
  EXPECT_EQ(DisplayClientName("\x1B[31m"), "[31m");
  EXPECT_EQ(DisplayClientName(""), "Client");
  EXPECT_EQ(DisplayClientName("\x01\x02"), "Client");
  // Invalid UTF-8 is replaced, never passed through.
  EXPECT_TRUE(base::IsStringUTF8(DisplayClientName("ok\xFF\xFE")));
  const std::string long_name = DisplayClientName(std::string(100, 'n'));
  EXPECT_LE(long_name.size(), kMaxDisplayClientNameBytes);
  EXPECT_TRUE(long_name.ends_with("\xE2\x80\xA6"));
}

TEST(ControlTextTest, OneLineCutsAtACharacterBoundary) {
  EXPECT_EQ(OneLine("  a \r\n b  ", 100), "a b");
  const std::string cut = OneLine("\xC3\xA4\xC3\xA4\xC3\xA4\xC3\xA4", 6);
  EXPECT_LE(cut.size(), 6u);
  EXPECT_TRUE(base::IsStringUTF8(cut));
}

TEST(ControlTextTest, UrlWithoutQueryDropsQueryFragmentAndCredentials) {
  EXPECT_EQ(UrlWithoutQuery(
                GURL("https://user:pw@shop.example/cart?token=1#pay")),
            "https://shop.example/cart");
  EXPECT_EQ(UrlWithoutQuery(GURL("https://shop.example/")),
            "https://shop.example/");
  EXPECT_EQ(UrlWithoutQuery(GURL("data:text/html,secret")), "data:");
  EXPECT_EQ(UrlWithoutQuery(GURL("not a url")), "");
}

TEST(ControlTextTest, TextWithoutUrlQueriesTrimsEveryQuotedUrl) {
  EXPECT_EQ(TextWithoutUrlQueries(
                "Access to fetch at 'https://api.example/v1?token=abc#x' from "
                "origin 'https://shop.example' has been blocked"),
            "Access to fetch at 'https://api.example/v1' from origin "
            "'https://shop.example' has been blocked");
  EXPECT_EQ(TextWithoutUrlQueries(
                "Failed at chrome-extension://abc/p.js?token=x:3."),
            "Failed at chrome-extension://abc/p.js.");
  EXPECT_EQ(TextWithoutUrlQueries("see https://a.example/x, then"),
            "see https://a.example/x, then");
  EXPECT_EQ(TextWithoutUrlQueries("GET https://a.example/p?q=1 404 (x)"),
            "GET https://a.example/p 404 (x)");
  EXPECT_EQ(TextWithoutUrlQueries("no url here: a://"), "no url here: a://");
  EXPECT_EQ(TextWithoutUrlQueries("plain"), "plain");
}

}  // namespace
}  // namespace ahoi::control
