import Combine
import Foundation
import WebKit

/// One tab's translator. The relay re-publishes the translator's changes as
/// the browser's, so views that observe the browser see the state and issue.
struct MobilePageTranslation {
    let translator: MobilePageTranslator
    let relay: AnyCancellable
}

extension MobileBrowserController {
    var selectedPageTranslator: MobilePageTranslator? {
        selectedTabID.flatMap { pageTranslations[$0]?.translator }
    }

    var selectedPageTranslationState: MobilePageTranslator.State {
        selectedPageTranslator?.state ?? .idle
    }

    var selectedPageTranslationIssue: PageTranslationIssue? {
        selectedPageTranslator?.issue
    }

    /// Translates the selected page, or puts its own text back when it is
    /// translated or a translation is running. Nothing translates by itself.
    func toggleSelectedPageTranslation() {
        guard let selectedTabID, let page = pages[selectedTabID] else { return }
        let translator: MobilePageTranslator
        if let existing = pageTranslations[selectedTabID]?.translator {
            translator = existing
        } else {
            translator = MobilePageTranslator()
            let relay = translator.objectWillChange.sink { [weak self] _ in
                self?.objectWillChange.send()
            }
            pageTranslations[selectedTabID] = MobilePageTranslation(
                translator: translator, relay: relay
            )
        }
        if translator.state == .idle {
            translator.translate(page)
        } else {
            translator.showOriginal()
        }
    }

    func dismissSelectedPageTranslationIssue() {
        selectedPageTranslator?.dismissIssue()
    }

    /// The tab committed another document: its text is the page's own again.
    func resetPageTranslation(for tabID: UUID) {
        pageTranslations[tabID]?.translator.reset()
    }

    /// The tab or its page goes away. Nothing of a translation is kept, in a
    /// private tab or any other.
    func dropPageTranslation(for tabID: UUID) {
        pageTranslations.removeValue(forKey: tabID)?.translator.reset()
    }
}
