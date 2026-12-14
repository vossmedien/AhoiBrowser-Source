// Copyright 2026 The AhoiBrowser Authors
// SPDX-License-Identifier: GPL-3.0-or-later

#include "ahoi/browser/translate/page_text_script.h"

#include <string_view>
#include <utility>

#include "base/json/json_writer.h"
#include "base/strings/strcat.h"

namespace ahoi::translate {

namespace {

// Installed once per document in the isolated world. apps/AhoiMobile keeps a
// copy of this text for WKWebView (Sources/Translate/PageTextScript.swift);
// change both together.
constexpr std::string_view kPageTextLibrary = R"js(
if (!globalThis.__ahoiTranslate) {
  const skipped = new Set([
    'script', 'style', 'noscript', 'template', 'textarea', 'code', 'pre',
    'kbd', 'samp', 'var', 'svg', 'math', 'canvas', 'iframe', 'frame',
    'object', 'embed', 'audio', 'video',
  ]);
  const letter = /\p{L}/u;
  let nodes = new Map();
  let originals = new Map();
  let applied = new Map();
  let nextId = 1;

  const read = (id) =>
    id === 0 ? document.title : nodes.get(id)?.deref()?.nodeValue;
  const write = (id, text) => {
    if (id === 0) {
      document.title = text;
      return;
    }
    const node = nodes.get(id)?.deref();
    if (node) {
      node.nodeValue = text;
    }
  };

  const restore = () => {
    let count = 0;
    for (const [id, text] of applied) {
      if (read(id) === text) {
        write(id, originals.get(id));
        count++;
      }
    }
    nodes = new Map();
    originals = new Map();
    applied = new Map();
    nextId = 1;
    return count;
  };

  const extract = (maxNodes, maxCharacters) => {
    restore();
    const found = [];
    let characters = 0;
    let truncated = false;
    const take = (id, text) => {
      originals.set(id, text);
      found.push([id, text]);
      characters += text.length;
    };
    // A page can shadow document.title with an element named "title".
    const title = document.title;
    if (typeof title === 'string' && letter.test(title) &&
        title.length <= maxCharacters) {
      take(0, title);
    }
    const filter = {
      acceptNode(node) {
        if (node.nodeType === Node.TEXT_NODE) {
          return NodeFilter.FILTER_ACCEPT;
        }
        return skipped.has(node.localName) ||
            node.classList.contains('notranslate')
          ? NodeFilter.FILTER_REJECT
          : NodeFilter.FILTER_ACCEPT;
      },
    };
    const walk = (root) => {
      const walker = document.createTreeWalker(
        root, NodeFilter.SHOW_ELEMENT | NodeFilter.SHOW_TEXT, filter);
      for (let node = walker.nextNode(); node && !truncated;
           node = walker.nextNode()) {
        if (node.nodeType === Node.ELEMENT_NODE) {
          if (node.shadowRoot) {
            walk(node.shadowRoot);
          }
          continue;
        }
        const text = node.nodeValue;
        const parent = node.parentElement;
        if (!letter.test(text) ||
            (parent && (parent.translate === false ||
                        parent.isContentEditable))) {
          continue;
        }
        if (found.length >= maxNodes ||
            characters + text.length > maxCharacters) {
          truncated = true;
          break;
        }
        const id = nextId++;
        nodes.set(id, new WeakRef(node));
        take(id, text);
      }
    };
    if (document.body) {
      walk(document.body);
    }
    return {
      lang: document.documentElement?.lang || '',
      nodes: found,
      truncated,
    };
  };

  const apply = (updates) => {
    let count = 0;
    for (const [id, text] of updates) {
      if (typeof text !== 'string' || !originals.has(id) || applied.has(id)) {
        continue;
      }
      if (id !== 0 && !nodes.get(id)?.deref()?.isConnected) {
        continue;
      }
      if (read(id) !== originals.get(id)) {
        continue;
      }
      write(id, text);
      // What the page now shows: document.title collapses white space.
      applied.set(id, read(id));
      count++;
    }
    return count;
  };

  // A page that comes back from the back/forward cache still carries its
  // translation, while the browser has started over with it.
  addEventListener('pageshow', (event) => {
    if (event.persisted) {
      restore();
    }
  });

  globalThis.__ahoiTranslate = { extract, apply, restore };
}
)js";

// One translation takes on this much of a page; the rest keeps its wording
// and PageText::truncated says so.
constexpr std::string_view kMaxNodes = "5000";
constexpr std::string_view kMaxCharacters = "300000";

std::string Call(std::string_view call) {
  return base::StrCat({"(() => {", kPageTextLibrary,
                       "return globalThis.__ahoiTranslate.", call, ";})()"});
}

}  // namespace

PageText::PageText() = default;
PageText::PageText(PageText&&) = default;
PageText& PageText::operator=(PageText&&) = default;
PageText::~PageText() = default;

std::string ExtractPageTextScript() {
  return Call(base::StrCat({"extract(", kMaxNodes, ", ", kMaxCharacters, ")"}));
}

std::string ApplyTranslationScript(const std::vector<PageTextNode>& updates) {
  base::ListValue list;
  for (const PageTextNode& update : updates) {
    base::ListValue pair;
    pair.Append(update.id);
    pair.Append(update.text);
    list.Append(std::move(pair));
  }
  // JSON is JavaScript: the list is the argument as written.
  return Call(base::StrCat({"apply(", base::WriteJson(list).value_or("[]"),
                            ")"}));
}

std::string RestorePageTextScript() {
  return Call("restore()");
}

std::optional<PageText> ParsePageText(const base::Value& value) {
  const base::DictValue* const dict = value.GetIfDict();
  const base::ListValue* const nodes =
      dict ? dict->FindList("nodes") : nullptr;
  if (!nodes) {
    return std::nullopt;
  }
  PageText text;
  if (const std::string* const language = dict->FindString("lang")) {
    text.language_hint = *language;
  }
  text.truncated = dict->FindBool("truncated").value_or(false);
  text.nodes.reserve(nodes->size());
  for (const base::Value& entry : *nodes) {
    const base::ListValue* const pair = entry.GetIfList();
    if (!pair || pair->size() != 2 || !(*pair)[0].is_int() ||
        !(*pair)[1].is_string() || (*pair)[0].GetInt() < 0) {
      return std::nullopt;
    }
    text.nodes.push_back({(*pair)[0].GetInt(), (*pair)[1].GetString()});
  }
  return text;
}

}  // namespace ahoi::translate
