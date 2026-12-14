import SafariServices
import SwiftUI
import WebKit

/// A URL-only handoff. The browser page is retained by its tab, never by this
/// request; closing a private session cannot leave its page alive here.
@MainActor
struct MobileMediaHandoffRequest: Identifiable {
    let id = UUID()
    let url: URL
    let isPrivate: Bool
    private weak var page: WebPage?
    private let tabID: UUID
    private let sourceMode: MobileBrowsingMode
    private let workspaceID: UUID?
    private let sourceURL: URL
    private let documentGeneration: UInt64
    private let privateGeneration: UInt64

    static var isSupported: Bool {
#if targetEnvironment(macCatalyst) || os(visionOS)
        false
#else
        if #available(iOS 26.1, *), ProcessInfo.processInfo.isiOSAppOnVision { return false }
        return !ProcessInfo.processInfo.isiOSAppOnMac
#endif
    }

    init?(browser: MobileBrowserController) {
        guard Self.isSupported, let tab = browser.selectedTab,
              let page = browser.selectedPage, !page.isLoading,
              let sourceURL = page.url, let url = MobilePageLink.safeURL(sourceURL),
              (try? MobileBrowserInputRouter.validateWebURL(url)) != nil else { return nil }
        tabID = tab.id
        sourceMode = tab.mode
        workspaceID = tab.workspaceID?.rawValue
        self.page = page
        self.url = url
        self.sourceURL = sourceURL
        isPrivate = tab.mode == .privateBrowsing
        documentGeneration = browser.navigationDocumentGenerations[tab.id, default: 0]
        privateGeneration = browser.privateSessionGeneration
    }

    func validatedURL(in browser: MobileBrowserController) -> URL? {
        guard Self.isSupported, let page,
              browser.selectedTabID == tabID,
              let current = browser.selectedTab,
              current.mode == sourceMode, current.workspaceID?.rawValue == workspaceID,
              browser.pages[tabID] === page, !page.isLoading,
              page.url == sourceURL,
              browser.navigationDocumentGenerations[tabID, default: 0] == documentGeneration,
              !isPrivate || browser.privateSessionGeneration == privateGeneration,
              MobilePageLink.safeURL(page.url) == url else { return nil }
        return url
    }
}

/// Safari is presented modally through UIKit, not embedded as a child or
/// opened through the default HTTP handler (which may be Ahoi itself).
struct MobileMediaHandoffAnchor: UIViewControllerRepresentable {
    let request: MobileMediaHandoffRequest?
    let validate: (MobileMediaHandoffRequest) -> URL?
    let onFinish: (UUID, Bool) -> Void

    func makeUIViewController(context: Context) -> Presenter { Presenter() }

    func updateUIViewController(_ controller: Presenter, context: Context) {
        controller.request = request
        controller.validate = validate
        controller.onFinish = onFinish
        controller.schedulePresentation()
    }

    static func dismantleUIViewController(_ controller: Presenter, coordinator: ()) {
        controller.invalidate()
    }

    final class Presenter: UIViewController, SFSafariViewControllerDelegate,
        UIAdaptivePresentationControllerDelegate {
        var request: MobileMediaHandoffRequest?
        var validate: ((MobileMediaHandoffRequest) -> URL?)?
        var onFinish: ((UUID, Bool) -> Void)?
        private var scheduled: Task<Void, Never>?
        private var presentation: UIViewController?
        private var activeID: UUID?

        override func viewDidAppear(_ animated: Bool) {
            super.viewDidAppear(animated)
            schedulePresentation()
        }

        func schedulePresentation() {
            scheduled?.cancel()
            scheduled = Task { @MainActor [weak self] in
                await Task.yield()
                guard !Task.isCancelled else { return }
                self?.presentIfReady()
            }
        }

        private func presentIfReady() {
            if let presentation {
                if request?.id != activeID {
                    self.presentation = nil
                    activeID = nil
                    presentation.dismiss(animated: true)
                }
                return
            }
            guard let request, viewIfLoaded?.window != nil else { return }
            guard let presenter = availablePresenter, validate?(request) != nil else {
                reject(request)
                return
            }
            activeID = request.id
            if request.isPrivate {
                let alert = UIAlertController(
                    title: CompanionL10n.string("browser.media.private.title", fallback: "Leave Ahoi Private Browsing?"),
                    message: CompanionL10n.string(
                        "browser.media.private.message",
                        fallback: "This opens the address in a separate Safari session. Your Ahoi login and playback state are not transferred. Ahoi cannot guarantee private browsing or login continuity there."
                    ),
                    preferredStyle: .alert
                )
                alert.view.accessibilityIdentifier = "browser.media.private-confirmation"
                alert.addAction(UIAlertAction(
                    title: CompanionL10n.string("action.cancel", fallback: "Cancel"), style: .cancel
                ) { [weak self, weak alert] _ in
                    if let alert { self?.finish(alert) }
                })
                alert.addAction(UIAlertAction(
                    title: CompanionL10n.string("browser.media.open", fallback: "Open in Safari View"), style: .default
                ) { [weak self, weak alert] _ in
                    // UIKit finishes dismissing the confirmation before a new
                    // modal is presented. Revalidate again at that boundary.
                    alert?.dismiss(animated: true) { [weak self] in
                        guard let self, self.activeID == request.id else { return }
                        self.presentation = nil
                        self.presentSafari(request)
                    }
                })
                presentation = alert
                presenter.present(alert, animated: true)
            } else {
                presentSafari(request)
            }
        }

        private var availablePresenter: UIViewController? {
            guard viewIfLoaded?.window != nil else { return nil }
            var presenter: UIViewController = self
            while let parent = presenter.parent { presenter = parent }
            return presenter.presentedViewController == nil && !presenter.isBeingDismissed
                ? presenter : nil
        }

        private func presentSafari(_ request: MobileMediaHandoffRequest) {
            guard self.request?.id == request.id, activeID == request.id,
                  let presenter = availablePresenter, let url = validate?(request) else {
                reject(request)
                return
            }
            let safari = SFSafariViewController(url: url)
            safari.dismissButtonStyle = .done
            safari.view.accessibilityIdentifier = "browser.media.safari"
            safari.delegate = self
            presentation = safari
            presenter.present(safari, animated: true)
            safari.presentationController?.delegate = self
        }

        private func reject(_ request: MobileMediaHandoffRequest) {
            guard self.request?.id == request.id else { return }
            self.request = nil
            activeID = nil
            onFinish?(request.id, false)
        }

        nonisolated func safariViewControllerDidFinish(_ controller: SFSafariViewController) {
            Task { @MainActor [weak self, weak controller] in
                guard let self, let controller,
                      self.presentation === controller, let id = self.activeID else { return }
                controller.dismiss(animated: true) { [weak self, weak controller] in
                    guard let self, let controller, self.activeID == id else { return }
                    self.finish(controller)
                }
            }
        }

        func presentationControllerDidDismiss(_ presentationController: UIPresentationController) {
            if let presentation, presentationController.presentedViewController === presentation {
                finish(presentation)
            }
        }

        private func finish(_ controller: UIViewController) {
            guard presentation === controller, let id = activeID else { return }
            presentation = nil
            activeID = nil
            request = nil
            onFinish?(id, true)
        }

        func invalidate() {
            scheduled?.cancel()
            scheduled = nil
            request = nil
            onFinish = nil
            validate = nil
            (presentation as? SFSafariViewController)?.delegate = nil
            presentation?.dismiss(animated: false)
            presentation = nil
            activeID = nil
        }
    }
}
