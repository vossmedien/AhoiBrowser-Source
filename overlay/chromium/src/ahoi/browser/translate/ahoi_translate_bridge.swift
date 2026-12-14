// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

// The only Swift in the desktop browser. Apple's Translation framework has no
// Objective-C interface, and Chromium's macOS toolchain compiles no Swift, so
// this file becomes its own small library (see BUILD.gn) that the browser
// process loads on the first translation. Its C interface is one function
// that takes and answers JSON, declared in ahoi_translate_bridge.h.
//
// Everything here runs on the device: NaturalLanguage names the language of a
// text sample, LanguageAvailability says whether the language pair is
// installed, and a TranslationSession created with init(installedSource:)
// translates with the installed models. That initializer cannot ask for a
// download, so a missing language comes back as a status and never as a
// system prompt from inside the browser.

import Foundation
import NaturalLanguage
import Translation

public typealias AhoiTranslateBridgeReply =
  @convention(c) (UnsafeMutableRawPointer?, UnsafePointer<CChar>?) -> Void

private struct ReplyTarget: @unchecked Sendable {
  let context: UnsafeMutableRawPointer?
  let reply: AhoiTranslateBridgeReply

  func send(_ object: [String: Any]) {
    let data =
      (try? JSONSerialization.data(withJSONObject: object))
      ?? Data(#"{"ok":false,"error":"failed"}"#.utf8)
    String(decoding: data, as: UTF8.self).withCString { reply(context, $0) }
  }

  func fail(_ error: String, message: String? = nil) {
    var object: [String: Any] = ["ok": false, "error": error]
    if let message { object["message"] = message }
    send(object)
  }
}

// The language NaturalLanguage finds in `sample`. A page's own `lang`
// attribute is only the fallback: it is wrong often enough (an English
// template around German text) that the text itself decides when the
// recognizer is confident.
private func detectLanguage(sample: String, hint: String?) -> String? {
  let recognizer = NLLanguageRecognizer()
  recognizer.processString(sample)
  if let language = recognizer.dominantLanguage, language != .undetermined {
    let confidence = recognizer.languageHypotheses(withMaximum: 1)[language] ?? 0
    if confidence >= 0.5 || (hint ?? "").isEmpty {
      return language.rawValue
    }
  }
  guard let hint, !hint.isEmpty else { return nil }
  return hint
}

private func statusName(_ status: LanguageAvailability.Status) -> String {
  switch status {
  case .installed: return "installed"
  case .supported: return "supported"
  case .unsupported: return "unsupported"
  @unknown default: return "unsupported"
  }
}

private func errorName(_ error: Error) -> String {
  if TranslationError.notInstalled ~= error { return "not_installed" }
  if TranslationError.unsupportedSourceLanguage ~= error
    || TranslationError.unsupportedTargetLanguage ~= error
    || TranslationError.unsupportedLanguagePairing ~= error
  {
    return "unsupported"
  }
  if TranslationError.nothingToTranslate ~= error { return "nothing_to_translate" }
  return "failed"
}

private func prepare(_ request: [String: Any], _ target: ReplyTarget) async {
  guard let sample = request["sample"] as? String,
    let targetLanguage = request["target"] as? String, !targetLanguage.isEmpty
  else {
    target.fail("bad_request")
    return
  }
  guard let source = detectLanguage(sample: sample, hint: request["hint"] as? String)
  else {
    target.fail("language_unknown")
    return
  }
  let status = await LanguageAvailability().status(
    from: Locale.Language(identifier: source),
    to: Locale.Language(identifier: targetLanguage))
  target.send(["ok": true, "source": source, "status": statusName(status)])
}

private func translate(_ request: [String: Any], _ target: ReplyTarget) async {
  guard let source = request["source"] as? String, !source.isEmpty,
    let targetLanguage = request["target"] as? String, !targetLanguage.isEmpty,
    let texts = request["texts"] as? [String]
  else {
    target.fail("bad_request")
    return
  }
  if texts.isEmpty {
    target.send(["ok": true, "texts": [String]()])
    return
  }
  let session = TranslationSession(
    installedSource: Locale.Language(identifier: source),
    target: Locale.Language(identifier: targetLanguage))
  let requests = texts.enumerated().map { index, text in
    TranslationSession.Request(sourceText: text, clientIdentifier: String(index))
  }
  do {
    let responses = try await session.translations(from: requests)
    // A text the framework leaves out keeps its original wording.
    var translated = texts
    for response in responses {
      if let identifier = response.clientIdentifier, let index = Int(identifier),
        translated.indices.contains(index)
      {
        translated[index] = response.targetText
      }
    }
    target.send(["ok": true, "texts": translated])
  } catch {
    target.fail(errorName(error), message: error.localizedDescription)
  }
}

// Protocol version; the loader refuses a library that answers another one.
@_cdecl("AhoiTranslateBridgeVersion")
public func AhoiTranslateBridgeVersion() -> Int32 { 1 }

// Answers `requestJSON` exactly once through `reply`, on an arbitrary thread.
// The reply string is only valid during the call.
@_cdecl("AhoiTranslateBridgeRequest")
public func AhoiTranslateBridgeRequest(
  _ requestJSON: UnsafePointer<CChar>?,
  _ context: UnsafeMutableRawPointer?,
  _ reply: AhoiTranslateBridgeReply?
) {
  guard let reply else { return }
  let target = ReplyTarget(context: context, reply: reply)
  guard let requestJSON,
    let request = try? JSONSerialization.jsonObject(
      with: Data(String(cString: requestJSON).utf8)) as? [String: Any],
    let operation = request["op"] as? String
  else {
    target.fail("bad_request")
    return
  }
  let payload = UncheckedRequest(value: request)
  Task.detached {
    switch operation {
    case "prepare": await prepare(payload.value, target)
    case "translate": await translate(payload.value, target)
    default: target.fail("bad_request")
    }
  }
}

// JSONSerialization returns `Any`; the dictionary is not shared after the
// hand-off into the task.
private struct UncheckedRequest: @unchecked Sendable {
  let value: [String: Any]
}
