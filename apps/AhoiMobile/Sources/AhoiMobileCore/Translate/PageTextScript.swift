import Foundation
import WebKit

/// The page script that reads a page's text and writes a translation back.
/// `library` is the desktop's script, character for character
/// (overlay/chromium/src/ahoi/browser/translate/page_text_script.cc); change
/// both together.
///
/// It runs in its own content world, so the page's scripts see neither it nor
/// its bookkeeping. It calls nothing but the DOM and changes a page only
/// through the `nodeValue` of text nodes the page already has (and
/// `document.title`): nothing a translation contains can become markup.
enum PageTextScript {
    @MainActor static let contentWorld = WKContentWorld.world(name: "AhoiBrowser.Translate")

    /// One translation takes on this much of a page; the rest keeps its wording.
    static let maximumNodes = 5000
    static let maximumCharacters = 300_000

    /// Function bodies for `WebPage.callJavaScript`. Texts travel as
    /// arguments, never as part of the script.
    /// `run` names one translation in the document that was read; `apply`
    /// answers -1 in a document that has not seen that run.
    static let extract = library + """

        globalThis.__ahoiTranslateRun = run;
        return globalThis.__ahoiTranslate.extract(maxNodes, maxCharacters);
        """
    static let apply = library + """

        if (globalThis.__ahoiTranslateRun !== run) return -1;
        return globalThis.__ahoiTranslate.apply(updates);
        """
    static let restore = library + "\nreturn globalThis.__ahoiTranslate.restore();"

    static let library = #"""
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
"""#
}

/// One text node of the page, named by the id the page script gave it. Id 0
/// is the document title; text nodes count from 1 in page order.
struct PageTextNode: Equatable, Sendable {
    var id: Int
    var text: String
}

/// What the page hands over: its visible wording, text node by text node.
struct PageText: Equatable, Sendable {
    /// The `lang` attribute of the document, possibly empty or wrong.
    var languageHint: String
    var nodes: [PageTextNode]
    /// The page had more text than one translation takes on.
    var truncated: Bool

    /// The value `PageTextScript.extract` evaluated to, or nil when it is not
    /// of that shape.
    init?(scriptResult: Any?) {
        guard let result = scriptResult as? [String: Any],
              let pairs = result["nodes"] as? [[Any]] else { return nil }
        var nodes: [PageTextNode] = []
        nodes.reserveCapacity(pairs.count)
        for pair in pairs {
            guard pair.count == 2, let id = pair[0] as? Int, id >= 0,
                  let text = pair[1] as? String else { return nil }
            nodes.append(PageTextNode(id: id, text: text))
        }
        self.languageHint = result["lang"] as? String ?? ""
        self.nodes = nodes
        self.truncated = result["truncated"] as? Bool ?? false
    }
}
