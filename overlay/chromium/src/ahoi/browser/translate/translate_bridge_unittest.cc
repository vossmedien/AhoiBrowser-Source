// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#include "ahoi/browser/translate/translate_bridge.h"

#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "base/functional/bind.h"
#include "base/json/json_reader.h"
#include "base/values.h"
#include "testing/gtest/include/gtest/gtest.h"

namespace ahoi::translate {
namespace {

base::DictValue Parse(const std::string& json) {
  std::optional<base::DictValue> dict =
      base::JSONReader::ReadDict(json, base::JSON_PARSE_RFC);
  EXPECT_TRUE(dict.has_value()) << json;
  return dict ? std::move(*dict) : base::DictValue();
}

std::string String(const base::DictValue& dict, const char* key) {
  const std::string* const value = dict.FindString(key);
  return value ? *value : "<missing>";
}

TEST(TranslateBridgeTest, PrepareRequestCarriesSampleHintAndTarget) {
  const base::DictValue request =
      Parse(BuildPrepareRequest("He said \"hi\".\nNext", "en", "de"));
  EXPECT_EQ("prepare", String(request, "op"));
  EXPECT_EQ("He said \"hi\".\nNext", String(request, "sample"));
  EXPECT_EQ("en", String(request, "hint"));
  EXPECT_EQ("de", String(request, "target"));
}

TEST(TranslateBridgeTest, TranslateRequestKeepsTheOrderOfTheTexts) {
  const base::DictValue request =
      Parse(BuildTranslateRequest("ja", "de", {"一", "", "三 \\ \""}));
  EXPECT_EQ("translate", String(request, "op"));
  EXPECT_EQ("ja", String(request, "source"));
  EXPECT_EQ("de", String(request, "target"));
  const base::ListValue* const texts = request.FindList("texts");
  ASSERT_TRUE(texts);
  ASSERT_EQ(3u, texts->size());
  EXPECT_EQ("一", (*texts)[0].GetString());
  EXPECT_EQ("", (*texts)[1].GetString());
  EXPECT_EQ("三 \\ \"", (*texts)[2].GetString());
}

TEST(TranslateBridgeTest, ReadsWhetherALanguagePairIsInstalled) {
  PreparedTranslation prepared = ParsePrepareReply(
      R"({"ok":true,"source":"ja","status":"installed"})");
  EXPECT_EQ(TranslateError::kNone, prepared.error);
  EXPECT_EQ("ja", prepared.source_language);
  EXPECT_EQ(LanguagePairStatus::kInstalled, prepared.status);

  prepared = ParsePrepareReply(
      R"({"ok":true,"source":"el","status":"supported"})");
  EXPECT_EQ(TranslateError::kNone, prepared.error);
  EXPECT_EQ(LanguagePairStatus::kDownloadable, prepared.status);

  prepared = ParsePrepareReply(
      R"({"ok":true,"source":"el","status":"unsupported"})");
  EXPECT_EQ(TranslateError::kNone, prepared.error);
  EXPECT_EQ(LanguagePairStatus::kUnsupported, prepared.status);

  // A status this version does not know must not start a translation.
  prepared =
      ParsePrepareReply(R"({"ok":true,"source":"el","status":"later"})");
  EXPECT_EQ(LanguagePairStatus::kUnsupported, prepared.status);
}

TEST(TranslateBridgeTest, NamesTheErrorOfAFailedReply) {
  EXPECT_EQ(TranslateError::kLanguageUnknown,
            ParsePrepareReply(R"({"ok":false,"error":"language_unknown"})")
                .error);
  EXPECT_EQ(TranslateError::kLanguagePackMissing,
            ParseTranslateReply(R"({"ok":false,"error":"not_installed"})", 1)
                .error);
  EXPECT_EQ(TranslateError::kUnsupportedLanguages,
            ParseTranslateReply(R"({"ok":false,"error":"unsupported"})", 1)
                .error);
  EXPECT_EQ(
      TranslateError::kNothingToTranslate,
      ParseTranslateReply(R"({"ok":false,"error":"nothing_to_translate"})", 1)
          .error);
  EXPECT_EQ(TranslateError::kFailed,
            ParseTranslateReply(R"({"ok":false,"error":"bad_request"})", 1)
                .error);
  EXPECT_EQ(TranslateError::kFailed,
            ParseTranslateReply(R"({"ok":false})", 1).error);
}

TEST(TranslateBridgeTest, AReplyThatIsNotOneFails) {
  // The library could not be loaded: the transport answers with nothing.
  EXPECT_EQ(TranslateError::kFailed, ParsePrepareReply("").error);
  EXPECT_EQ(TranslateError::kFailed, ParseTranslateReply("", 0).error);
  EXPECT_EQ(TranslateError::kFailed, ParsePrepareReply("[true]").error);
  EXPECT_EQ(TranslateError::kFailed, ParsePrepareReply("{\"ok\":tru").error);
  EXPECT_EQ(TranslateError::kFailed,
            ParsePrepareReply(R"({"ok":true,"status":"installed"})").error);
  EXPECT_EQ(TranslateError::kFailed,
            ParsePrepareReply(R"({"ok":true,"source":"","status":"x"})").error);
}

TEST(TranslateBridgeTest, ATranslationMustAnswerEveryText) {
  TranslatedTexts translated =
      ParseTranslateReply(R"({"ok":true,"texts":["eins","zwei"]})", 2);
  EXPECT_EQ(TranslateError::kNone, translated.error);
  EXPECT_EQ((std::vector<std::string>{"eins", "zwei"}), translated.texts);

  translated = ParseTranslateReply(R"({"ok":true,"texts":["eins"]})", 2);
  EXPECT_EQ(TranslateError::kFailed, translated.error);
  EXPECT_TRUE(translated.texts.empty());

  translated = ParseTranslateReply(R"({"ok":true,"texts":["eins",2]})", 2);
  EXPECT_EQ(TranslateError::kFailed, translated.error);
  EXPECT_TRUE(translated.texts.empty());

  translated = ParseTranslateReply(R"({"ok":true})", 0);
  EXPECT_EQ(TranslateError::kFailed, translated.error);
}

TEST(TranslateBridgeTest, SendsRequestsThroughTheTransport) {
  std::vector<std::string> requests;
  std::string reply = R"({"ok":true,"source":"en","status":"installed"})";
  const std::unique_ptr<TranslateBridge> bridge =
      CreateJsonTranslateBridge(base::BindRepeating(
          [](std::vector<std::string>* requests, std::string* reply,
             std::string request_json,
             base::OnceCallback<void(std::string)> done) {
            requests->push_back(std::move(request_json));
            std::move(done).Run(*reply);
          },
          &requests, &reply));

  std::optional<PreparedTranslation> prepared;
  bridge->Prepare("Hello there", "en", "de",
                  base::BindOnce(
                      [](std::optional<PreparedTranslation>* out,
                         PreparedTranslation result) { *out = result; },
                      &prepared));
  ASSERT_TRUE(prepared.has_value());
  EXPECT_EQ("en", prepared->source_language);
  EXPECT_EQ(LanguagePairStatus::kInstalled, prepared->status);

  // One text asked for, two answered: not a translation of the request.
  reply = R"({"ok":true,"texts":["Hallo","du"]})";
  std::optional<TranslateError> error;
  bridge->Translate("en", "de", {"Hello"},
                    base::BindOnce(
                        [](std::optional<TranslateError>* out,
                           TranslatedTexts result) { *out = result.error; },
                        &error));
  ASSERT_TRUE(error.has_value());
  EXPECT_EQ(TranslateError::kFailed, *error);

  ASSERT_EQ(2u, requests.size());
  EXPECT_EQ("prepare", String(Parse(requests[0]), "op"));
  EXPECT_EQ("translate", String(Parse(requests[1]), "op"));
}

}  // namespace
}  // namespace ahoi::translate
