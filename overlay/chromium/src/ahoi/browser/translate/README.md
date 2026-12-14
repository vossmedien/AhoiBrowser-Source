# Page translation on the Mac itself (#65)

A click on the translate button replaces the text of the page in the active
tab with a translation made by Apple's Translation framework, and a second
click puts the original back. Nothing leaves the Mac: there is no request to a
translation service anywhere in this directory, and the page scripts call
nothing but the DOM.

The button, its states and its wording are described in
[`../ui/translate/CONCEPT.md`](../ui/translate/CONCEPT.md).

## What Apple's framework allows

Checked against Apple's documentation on 12 November 2026; the sources are
listed in issue #65.

| Question | Finding |
|---|---|
| Minimum system | `TranslationSession(installedSource:target:)`, the only initializer that needs no SwiftUI view, exists from macOS 26.0 and iOS 26.0. Before that a session can only be obtained from the `.translationTask` view modifier. |
| Outside SwiftUI | Yes, from 26.0, for language pairs that are installed. The framework has a Swift interface only, no C or Objective-C one. |
| Language packs | `LanguageAvailability.status(from:to:)` answers `installed`, `supported` (the pack can be downloaded) or `unsupported`. Without SwiftUI nothing can start a download; the user loads packs in System Settings › General › Language & Region › Translation Languages. |
| Availability check | `LanguageAvailability` per pair, plus `@available(macOS 26.0, *)`. A language paired with itself is `unsupported`. |
| Behaviour | Answers arrive on a thread of the Swift runtime. The framework drops white space at both ends of a text. |

## The bridge

Chromium's toolchain has no Swift compiler, so the framework is reached through
one small library:

```
toolbar button ── PageTranslationTabHelper ── PageTranslator
                        │                          │
            page scripts in an isolated     TranslateBridge (JSON requests)
            world of the main frame                │  dlopen, on demand
                                       libahoi_translate_bridge.dylib
                                       (ahoi_translate_bridge.swift)
                                                   │
                                       Translation.framework, NaturalLanguage
```

- `ahoi_translate_bridge.swift` is the only file that touches the framework. It
  exports two C functions (`ahoi_translate_bridge.h`) and speaks JSON:
  `prepare` names the language of a text sample and the status of the pair,
  `translate` translates a list of texts.
- `build_translate_bridge.py` compiles it with the Swift compiler of the
  selected Xcode (`use_system_xcode = true`, as in every Ahoi build
  configuration) for macOS 26.0. The browser keeps its own deployment target
  because it loads the library only on demand and only on macOS 26 or later.
- `system_translate_mac.mm` loads the library on a thread-pool sequence the
  first time a translation is asked for, from the directory of the running
  module (the staged runtime of a component build) or the framework's
  `Libraries` directory (a release build). If the library is missing, every
  translation ends with "The translation failed."

## Reading and writing the page

`page_text_script.cc` holds the page script. It runs in Chromium's isolated
world for translation (`ISOLATED_WORLD_ID_TRANSLATE`; Chromium's own translator
is off in Ahoi), so the page's scripts see neither it nor its bookkeeping.

- It collects text nodes of the main frame, open shadow roots included, and
  the document title. It skips scripts, styles, code, form fields, editable
  regions, embedded media and anything marked `translate="no"` or
  `class="notranslate"`.
- A translation is written only through `nodeValue` of a text node the page
  already has (and `document.title`). No markup, attribute or listener of the
  page is touched, and nothing in a translation can become markup.
- A node the page has changed since it was read keeps what the page put there,
  both when a translation is applied and when the original is restored.
- A page that returns from the back/forward cache puts its own text back: the
  browser has forgotten the translation by then.

`translate_segmenter.cc` turns the nodes into what the translator is asked for:
it keeps the white space around every text, translates a repeated text once,
cuts long texts at sentence ends and fills requests of at most 48 texts or
6000 bytes. It uses the C++ standard library only.

`page_translator.cc` is the order of events: read the text, ask for language
and pair status, translate request by request from the top of the page and
write each answer back as it arrives. Any failure restores the original.

## Still needed outside this directory

Nothing under `config/` or `patches/chromium/` was changed for this work.

`config/overlay-layers.json` has to name the new area, or
`tools/check_overlay_layers.py` (and with it `./scripts/test-repository.sh`)
fails with "undeclared overlay areas: browser/translate". It belongs to the
`foundation` layer (rank 0): it includes no other Ahoi area, and
`browser/ui/translate` in the presentation layer includes it.

```json
        "browser/translate"
```

The button appears once a Chromium patch adds the following; it follows patch
0034 (navigation pin button).

`chrome/browser/ui/views/toolbar/BUILD.gn`, `source_set("impl")`, in `deps`:

```gn
    "//ahoi/browser/ui/translate:translate_toolbar_button",
```

`chrome/browser/ui/views/toolbar/toolbar_view.cc`, with the other includes:

```cpp
#include "ahoi/browser/ui/translate/translate_toolbar_button.h"
```

and in `ToolbarView::Init()`, directly after the block that adds the location
bar (`if (location_bar_view) { ... } else { location_bar_ = ...; }`) and
before the Glic and extensions buttons:

```cpp
  if (browser_view_->IsAhoiBrowserSurface()) {
    if (auto translate_button = ahoi::CreateTranslateToolbarButton(browser_)) {
      AddChildView(std::move(translate_button));
    }
  }
```

To check on the first candidate that has the patch:

- The library reaches the bundle. `:translate` depends on
  `:bridge_library_bundle_data`, which GN collects into the framework bundle
  through the dependency above. Should
  `Frameworks/AhoiBrowser Framework.framework/Versions/Current/Libraries/libahoi_translate_bridge.dylib`
  be missing from a release build, add
  `"//ahoi/browser/translate:bridge_library_bundle_data"` to the `deps` of
  `//chrome:chrome_framework` in the same patch.
- The release signer signs the library like every other nested code object;
  with the hardened runtime an unsigned library is refused at `dlopen`.
- The texts move from `ui/translate/translate_strings.cc` to GRIT.

## Tests

```sh
./scripts/build-ahoi.sh dev ahoi_translate_unittests ahoi_translate_ui_unittests
```

`ahoi_translate_unittests` covers segmentation, language tags, the page text
protocol, the bridge protocol and the order of events with a fake page and a
fake translator. `ahoi_translate_ui_unittests` covers the wording. The page
script itself needs a DOM and the framework needs macOS; both are part of the
E2E on a candidate (a page in a foreign language, translate, show original,
with a net log that shows no request).

## Limits of this slice

- Text is translated text node by text node. A sentence that runs through a
  link or an emphasis is translated in pieces, which costs quality on such
  sentences.
- Main frame only; text in embedded frames stays as it is.
- Text a page loads after the translation is not translated. "Show original"
  followed by another click takes it along.
- Placeholders, alternative texts and other attributes are not translated.
- One translation takes on at most 5000 text nodes or 300 000 characters; the
  rest of a longer page keeps its wording.
- The target language is the language of Ahoi's interface.
