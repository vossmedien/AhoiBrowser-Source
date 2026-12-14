// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#include "ahoi/browser/translate/page_text_script.h"

#include <optional>
#include <string>
#include <string_view>
#include <utility>

#include "base/json/json_reader.h"
#include "base/strings/string_util.h"
#include "base/values.h"
#include "testing/gtest/include/gtest/gtest.h"

namespace ahoi::translate {
namespace {

base::Value Json(const std::string& json) {
  std::optional<base::Value> value =
      base::JSONReader::Read(json, base::JSON_PARSE_RFC);
  EXPECT_TRUE(value.has_value()) << json;
  return value ? std::move(*value) : base::Value();
}

bool Contains(const std::string& text, const char* part) {
  return text.find(part) != std::string::npos;
}

TEST(PageTextScriptTest, ReadsThePageText) {
  const std::optional<PageText> text = ParsePageText(Json(
      R"({"lang":"en-GB","nodes":[[0,"Title"],[1," Hello "],[2,"World"]],)"
      R"("truncated":true})"));
  ASSERT_TRUE(text.has_value());
  EXPECT_EQ("en-GB", text->language_hint);
  EXPECT_TRUE(text->truncated);
  ASSERT_EQ(3u, text->nodes.size());
  EXPECT_EQ((PageTextNode{0, "Title"}), text->nodes[0]);
  EXPECT_EQ((PageTextNode{1, " Hello "}), text->nodes[1]);
  EXPECT_EQ((PageTextNode{2, "World"}), text->nodes[2]);
}

TEST(PageTextScriptTest, APageWithoutTextIsStillAPage) {
  const std::optional<PageText> text =
      ParsePageText(Json(R"({"nodes":[]})"));
  ASSERT_TRUE(text.has_value());
  EXPECT_TRUE(text->nodes.empty());
  EXPECT_EQ("", text->language_hint);
  EXPECT_FALSE(text->truncated);
}

TEST(PageTextScriptTest, RejectsWhatTheScriptCannotHaveReturned) {
  // No frame to run in: the browser answers with an empty value.
  EXPECT_FALSE(ParsePageText(base::Value()).has_value());
  EXPECT_FALSE(ParsePageText(Json(R"("text")")).has_value());
  EXPECT_FALSE(ParsePageText(Json(R"({"lang":"en"})")).has_value());
  EXPECT_FALSE(ParsePageText(Json(R"({"nodes":[[1]]})")).has_value());
  EXPECT_FALSE(ParsePageText(Json(R"({"nodes":[["1","a"]]})")).has_value());
  EXPECT_FALSE(ParsePageText(Json(R"({"nodes":[[1,2]]})")).has_value());
  EXPECT_FALSE(ParsePageText(Json(R"({"nodes":[[-1,"a"]]})")).has_value());
  EXPECT_FALSE(ParsePageText(Json(R"({"nodes":[[1,"a","b"]]})")).has_value());
}

TEST(PageTextScriptTest, ATranslationReachesThePageAsData) {
  const std::string script = ApplyTranslationScript(
      {{3, "</script><img src=x onerror=alert(1)>"},
       {4, "\"); document.title = 'x'; (\""},
       {5, "Zeile Umbruch"}});
  // Nothing of a translation is script text: the list is one JSON literal.
  EXPECT_TRUE(Contains(script, R"(apply([[3,")"));
  EXPECT_FALSE(Contains(script, "</script>"));
  EXPECT_FALSE(Contains(script, " "));
  // The quote stays escaped, so the text never closes the JSON string: the
  // call's argument reads back as exactly the list that went in.
  constexpr std::string_view kCall = "__ahoiTranslate.apply(";
  constexpr std::string_view kEnd = ");})()";
  const size_t start = script.rfind(kCall);
  ASSERT_NE(std::string::npos, start);
  ASSERT_TRUE(base::EndsWith(script, kEnd));
  const size_t begin = start + kCall.size();
  const base::Value argument =
      Json(script.substr(begin, script.size() - kEnd.size() - begin));
  EXPECT_EQ(Json(R"([[3,"</script><img src=x onerror=alert(1)>"],)"
                 R"([4,"\"); document.title = 'x'; (\""],)"
                 R"([5,"Zeile\u2028Umbruch"]])"),
            argument);
}

TEST(PageTextScriptTest, TheScriptsCallTheirOwnFunctions) {
  EXPECT_TRUE(Contains(ExtractPageTextScript(),
                       "return globalThis.__ahoiTranslate.extract(5000, "
                       "300000);"));
  EXPECT_TRUE(Contains(ApplyTranslationScript({}),
                       "return globalThis.__ahoiTranslate.apply([]);"));
  EXPECT_TRUE(Contains(RestorePageTextScript(),
                       "return globalThis.__ahoiTranslate.restore();"));
}

TEST(PageTextScriptTest, TheScriptsReachNothingOutsideThePage) {
  for (const std::string& script :
       {ExtractPageTextScript(), ApplyTranslationScript({{1, "Text"}}),
        RestorePageTextScript()}) {
    for (const char* reach :
         {"fetch(", "XMLHttpRequest", "sendBeacon", "WebSocket",
          "EventSource", "import(", "postMessage", "innerHTML",
          "insertAdjacentHTML", "setAttribute", "eval(", "Function(",
          "http:", "https:"}) {
      EXPECT_FALSE(Contains(script, reach)) << reach;
    }
  }
}

}  // namespace
}  // namespace ahoi::translate
