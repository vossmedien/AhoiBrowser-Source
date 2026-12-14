// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#include "ahoi/browser/translate/translate_bridge.h"

#include <optional>
#include <utility>

#include "base/functional/bind.h"
#include "base/json/json_reader.h"
#include "base/json/json_writer.h"
#include "base/values.h"

namespace ahoi::translate {

namespace {

std::string ToJson(const base::DictValue& request) {
  return base::WriteJson(request).value_or(std::string());
}

TranslateError ErrorFromName(const std::string* name) {
  if (!name) {
    return TranslateError::kFailed;
  }
  if (*name == "language_unknown") {
    return TranslateError::kLanguageUnknown;
  }
  if (*name == "not_installed") {
    return TranslateError::kLanguagePackMissing;
  }
  if (*name == "unsupported") {
    return TranslateError::kUnsupportedLanguages;
  }
  if (*name == "nothing_to_translate") {
    return TranslateError::kNothingToTranslate;
  }
  return TranslateError::kFailed;
}

// The reply as a dictionary and, when it reports failure, the error it names.
// A reply that is no JSON object is a failure of its own.
std::optional<base::DictValue> ReadReply(std::string_view reply_json,
                                         TranslateError* error) {
  std::optional<base::DictValue> reply =
      base::JSONReader::ReadDict(reply_json, base::JSON_PARSE_RFC);
  if (!reply) {
    *error = TranslateError::kFailed;
    return std::nullopt;
  }
  if (!reply->FindBool("ok").value_or(false)) {
    *error = ErrorFromName(reply->FindString("error"));
    return std::nullopt;
  }
  *error = TranslateError::kNone;
  return reply;
}

class JsonTranslateBridge final : public TranslateBridge {
 public:
  explicit JsonTranslateBridge(BridgeTransport transport)
      : transport_(std::move(transport)) {}

  void Prepare(const std::string& sample,
               const std::string& language_hint,
               const std::string& target_language,
               PrepareCallback callback) override {
    transport_.Run(
        BuildPrepareRequest(sample, language_hint, target_language),
        base::BindOnce(
            [](PrepareCallback done, std::string reply_json) {
              std::move(done).Run(ParsePrepareReply(reply_json));
            },
            std::move(callback)));
  }

  void Translate(const std::string& source_language,
                 const std::string& target_language,
                 const std::vector<std::string>& texts,
                 TranslateCallback callback) override {
    transport_.Run(
        BuildTranslateRequest(source_language, target_language, texts),
        base::BindOnce(
            [](size_t expected, TranslateCallback done,
               std::string reply_json) {
              std::move(done).Run(ParseTranslateReply(reply_json, expected));
            },
            texts.size(), std::move(callback)));
  }

 private:
  const BridgeTransport transport_;
};

}  // namespace

TranslatedTexts::TranslatedTexts() = default;
TranslatedTexts::TranslatedTexts(TranslatedTexts&&) = default;
TranslatedTexts& TranslatedTexts::operator=(TranslatedTexts&&) = default;
TranslatedTexts::~TranslatedTexts() = default;

std::unique_ptr<TranslateBridge> CreateJsonTranslateBridge(
    BridgeTransport transport) {
  return std::make_unique<JsonTranslateBridge>(std::move(transport));
}

std::string BuildPrepareRequest(std::string_view sample,
                                std::string_view language_hint,
                                std::string_view target_language) {
  base::DictValue request;
  request.Set("op", "prepare");
  request.Set("sample", sample);
  request.Set("hint", language_hint);
  request.Set("target", target_language);
  return ToJson(request);
}

std::string BuildTranslateRequest(std::string_view source_language,
                                  std::string_view target_language,
                                  const std::vector<std::string>& texts) {
  base::ListValue list;
  for (const std::string& text : texts) {
    list.Append(text);
  }
  base::DictValue request;
  request.Set("op", "translate");
  request.Set("source", source_language);
  request.Set("target", target_language);
  request.Set("texts", std::move(list));
  return ToJson(request);
}

PreparedTranslation ParsePrepareReply(std::string_view reply_json) {
  PreparedTranslation result;
  const std::optional<base::DictValue> reply =
      ReadReply(reply_json, &result.error);
  if (!reply) {
    return result;
  }
  const std::string* const source = reply->FindString("source");
  const std::string* const status = reply->FindString("status");
  if (!source || source->empty() || !status) {
    result.error = TranslateError::kFailed;
    return result;
  }
  result.source_language = *source;
  if (*status == "installed") {
    result.status = LanguagePairStatus::kInstalled;
  } else if (*status == "supported") {
    result.status = LanguagePairStatus::kDownloadable;
  } else {
    result.status = LanguagePairStatus::kUnsupported;
  }
  return result;
}

TranslatedTexts ParseTranslateReply(std::string_view reply_json,
                                    size_t expected_texts) {
  TranslatedTexts result;
  const std::optional<base::DictValue> reply =
      ReadReply(reply_json, &result.error);
  if (!reply) {
    return result;
  }
  const base::ListValue* const texts = reply->FindList("texts");
  if (!texts || texts->size() != expected_texts) {
    result.error = TranslateError::kFailed;
    return result;
  }
  result.texts.reserve(texts->size());
  for (const base::Value& text : *texts) {
    if (!text.is_string()) {
      result.error = TranslateError::kFailed;
      result.texts.clear();
      return result;
    }
    result.texts.push_back(text.GetString());
  }
  return result;
}

}  // namespace ahoi::translate
