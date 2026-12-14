// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#ifndef AHOI_BROWSER_TRANSLATE_TRANSLATE_BRIDGE_H_
#define AHOI_BROWSER_TRANSLATE_TRANSLATE_BRIDGE_H_

#include <stddef.h>

#include <memory>
#include <string>
#include <string_view>
#include <vector>

#include "base/functional/callback.h"

namespace ahoi::translate {

// What the system translator can do for a pair of languages.
enum class LanguagePairStatus {
  // The language pack is on this Mac: translation works now, offline.
  kInstalled,
  // macOS supports the pair, but the user has to download the pack first.
  kDownloadable,
  kUnsupported,
};

enum class TranslateError {
  kNone,
  // The sample did not reveal a language and the page named none.
  kLanguageUnknown,
  kLanguagePackMissing,
  kUnsupportedLanguages,
  kNothingToTranslate,
  kFailed,
};

struct PreparedTranslation {
  TranslateError error = TranslateError::kNone;
  // The language found in the sample, as the translator names it.
  std::string source_language;
  LanguagePairStatus status = LanguagePairStatus::kUnsupported;
};

struct TranslatedTexts {
  TranslatedTexts();
  TranslatedTexts(TranslatedTexts&&);
  TranslatedTexts& operator=(TranslatedTexts&&);
  ~TranslatedTexts();

  TranslateError error = TranslateError::kNone;
  // On success as many texts as were asked for, in the same order.
  std::vector<std::string> texts;
};

// The translator behind page translation. The system one (system_translate.h)
// runs on the device; no implementation may send text to a service.
class TranslateBridge {
 public:
  using PrepareCallback = base::OnceCallback<void(PreparedTranslation)>;
  using TranslateCallback = base::OnceCallback<void(TranslatedTexts)>;

  virtual ~TranslateBridge() = default;

  // Names the language of `sample` (`language_hint` decides when the text is
  // inconclusive) and says whether it can be translated to
  // `target_language`.
  virtual void Prepare(const std::string& sample,
                       const std::string& language_hint,
                       const std::string& target_language,
                       PrepareCallback callback) = 0;

  virtual void Translate(const std::string& source_language,
                         const std::string& target_language,
                         const std::vector<std::string>& texts,
                         TranslateCallback callback) = 0;
};

// Carries one JSON request of ahoi_translate_bridge.h to the library and its
// reply back. An empty reply means the library could not be reached.
using BridgeTransport = base::RepeatingCallback<
    void(std::string request_json,
         base::OnceCallback<void(std::string reply_json)> reply)>;

// A TranslateBridge that speaks the JSON protocol over `transport`.
std::unique_ptr<TranslateBridge> CreateJsonTranslateBridge(
    BridgeTransport transport);

// The two halves of the protocol, exposed for tests.
std::string BuildPrepareRequest(std::string_view sample,
                                std::string_view language_hint,
                                std::string_view target_language);
std::string BuildTranslateRequest(std::string_view source_language,
                                  std::string_view target_language,
                                  const std::vector<std::string>& texts);
PreparedTranslation ParsePrepareReply(std::string_view reply_json);
TranslatedTexts ParseTranslateReply(std::string_view reply_json,
                                    size_t expected_texts);

}  // namespace ahoi::translate

#endif  // AHOI_BROWSER_TRANSLATE_TRANSLATE_BRIDGE_H_
