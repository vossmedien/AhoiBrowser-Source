import Foundation
import WebKit

/// Mute one tab's media (#78, iOS part of P258/P259).
///
/// `WebPage` has no page-mute API on iOS: it can only pause or suspend media.
/// Ahoi therefore sets `muted` on the page's `<video>` and `<audio>` elements
/// from its own content world and keeps them muted while the tab is muted.
/// The document-start script runs in every frame and asks the app once
/// whether its tab is muted; a capture listener catches media that starts
/// later. A change reaches the main frame, which hands it down to its child
/// frames (and they to theirs) with a per-run token, so embedded players
/// follow too. Only elements Ahoi muted are unmuted again, so a page's own muted
/// autoplay video stays muted. Web Audio output is not covered. The state is
/// local to this device and this run and is never synchronized.
extension MobileBrowserController {
    public func isTabMuted(_ id: UUID) -> Bool {
        mutedTabIDs.contains(id)
    }

    public func setTabMuted(_ id: UUID, _ muted: Bool) {
        guard tabs.contains(where: { $0.id == id }), muted != isTabMuted(id) else { return }
        if muted { mutedTabIDs.insert(id) } else { mutedTabIDs.remove(id) }
        guard let page = pages[id] else { return }
        Task {
            _ = try? await page.callJavaScript(
                "window.__ahoiMuteApply && window.__ahoiMuteApply(on)",
                arguments: ["on": muted],
                contentWorld: MobileTabMuteBridge.contentWorld
            )
        }
    }
}

/// Installs the mute script for one page and answers its question whether
/// the tab is muted.
@MainActor
final class MobileTabMuteBridge: NSObject, WKScriptMessageHandlerWithReply {
    static let handlerName = "ahoiMute"
    static let contentWorld = WKContentWorld.world(name: "AhoiBrowser.Mute")
    private weak var userContentController: WKUserContentController?
    private let isMuted: () -> Bool

    init(userContentController: WKUserContentController, isMuted: @escaping () -> Bool) {
        self.userContentController = userContentController
        self.isMuted = isMuted
        super.init()
        userContentController.addScriptMessageHandler(
            self, contentWorld: Self.contentWorld, name: Self.handlerName
        )
        userContentController.addUserScript(WKUserScript(
            source: Self.script,
            injectionTime: .atDocumentStart,
            forMainFrameOnly: false,
            in: Self.contentWorld
        ))
    }

    func invalidate() {
        userContentController?.removeScriptMessageHandler(
            forName: Self.handlerName, contentWorld: Self.contentWorld
        )
        userContentController = nil
    }

    func userContentController(
        _ userContentController: WKUserContentController,
        didReceive message: WKScriptMessage,
        replyHandler: @escaping @MainActor @Sendable (Any?, String?) -> Void
    ) {
        guard message.name == Self.handlerName, message.world.name == Self.contentWorld.name else {
            replyHandler(nil, "unexpected")
            return
        }
        replyHandler(isMuted(), nil)
    }

    /// Known only to Ahoi's content world in each frame; a frame applies a
    /// handed-down change only from its parent window.
    private static let frameToken = UUID().uuidString

    static let script = """
        (() => {
          const token = '\(frameToken)';
          const muted = new WeakSet();
          let on = false;
          const hold = (element) => {
            if (!(element instanceof HTMLMediaElement) || element.muted) return;
            element.muted = true;
            muted.add(element);
          };
          window.__ahoiMuteApply = (value) => {
            on = value === true;
            for (const element of document.querySelectorAll('video, audio')) {
              if (on) hold(element);
              else if (muted.has(element)) { element.muted = false; muted.delete(element); }
            }
            for (let i = 0; i < window.frames.length; i++) {
              try { window.frames[i].postMessage({ ahoiMute: token, on }, '*'); } catch (_) {}
            }
          };
          window.addEventListener('message', (event) => {
            const data = event.data;
            if (event.source !== window.parent || event.source === window || !data
                || data.ahoiMute !== token) return;
            window.__ahoiMuteApply(data.on === true);
          });
          for (const type of ['play', 'playing', 'volumechange', 'loadedmetadata']) {
            document.addEventListener(type, (event) => { if (on) hold(event.target); }, true);
          }
          window.webkit.messageHandlers.ahoiMute.postMessage(null)
            .then((value) => { if (value === true) window.__ahoiMuteApply(true); })
            .catch(() => {});
        })();
        """
}
