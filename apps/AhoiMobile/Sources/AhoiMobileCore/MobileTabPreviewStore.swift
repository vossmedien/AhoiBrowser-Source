import UIKit
import WebKit

/// Page pictures for the tab grid (board V03). Pictures live in memory only
/// and only for normal tabs: a private page never leaves pixels behind.
@MainActor
final class MobileTabPreviewStore: ObservableObject {
    private struct Entry {
        let url: String
        let image: UIImage
    }

    /// About the number of tabs a grid shows on a large iPad; each picture is
    /// at most 640 pixels wide.
    static let maximumCount = 24
    static let pixelWidth: CGFloat = 640
    /// Width to height of the picture on a card.
    static let aspectRatio: CGFloat = 1.3

    /// Where the part of the page nobody covers begins, in page widths.
    var visibleOrigin = CGPoint.zero

    @Published private var entries: [UUID: Entry] = [:]
    /// Oldest first.
    private var order: [UUID] = []

    /// The picture taken of this address, or nothing after a navigation.
    func image(for tab: MobileTabRecord) -> UIImage? {
        guard tab.mode == .normal, let entry = entries[tab.id], entry.url == tab.url else { return nil }
        return entry.image
    }

    func store(_ image: UIImage, for tab: MobileTabRecord) {
        guard tab.mode == .normal, let url = tab.url else { return }
        entries[tab.id] = Entry(url: url, image: image)
        order.removeAll { $0 == tab.id }
        order.append(tab.id)
        while order.count > Self.maximumCount { remove(order[0]) }
    }

    func remove(_ id: UUID) {
        order.removeAll { $0 == id }
        if entries[id] != nil { entries[id] = nil }
    }

    func removeAll() {
        order.removeAll()
        if !entries.isEmpty { entries.removeAll() }
    }

    /// The card shows the top of the visible page, so a long picture is cut
    /// instead of squeezed, and the full-size bitmap is not kept.
    static func cardImage(from data: Data, visibleOrigin: CGPoint = .zero) -> UIImage? {
        guard let source = UIImage(data: data)?.cgImage, source.width > 0, source.height > 0 else {
            return nil
        }
        let pageWidth = CGFloat(source.width)
        let x = (visibleOrigin.x * pageWidth).rounded(), y = (visibleOrigin.y * pageWidth).rounded()
        let width = pageWidth - x
        guard let top = source.cropping(to: CGRect(
            x: x, y: y, width: width, height: min(CGFloat(source.height) - y, width / aspectRatio)
        )) else { return nil }
        let scale = min(1, pixelWidth / CGFloat(top.width))
        let size = CGSize(width: CGFloat(top.width) * scale, height: CGFloat(top.height) * scale)
        let format = UIGraphicsImageRendererFormat()
        format.scale = 1
        format.opaque = true
        return UIGraphicsImageRenderer(size: size, format: format).image { _ in
            UIImage(cgImage: top).draw(in: CGRect(origin: .zero, size: size))
        }
    }
}

extension MobileBrowserController {
    /// Pictures the page that is about to leave the screen. The picture is
    /// optional: a page WebKit cannot picture keeps its drawn card.
    func captureTabPreview(_ id: UUID?) {
        guard let id, let tab = tabs.first(where: { $0.id == id }),
              tab.mode == .normal, !isSeparatedWorkspace(tab.workspaceID),
              let url = tab.url, pageFailures[id] == nil,
              let page = pages[id], !page.isLoading, page.url?.absoluteString == url else { return }
        let visibleOrigin = tabPreviews.visibleOrigin
        Task { [weak self] in
            guard let data = try? await page.exported(as: .image(
                snapshotWidth: MobileTabPreviewStore.pixelWidth / 2, afterScreenUpdates: false
            )), let image = MobileTabPreviewStore.cardImage(
                from: data, visibleOrigin: visibleOrigin
            ),
                  // Closed, or on another page by now.
                  let self, let current = self.tabs.first(where: { $0.id == id }),
                  current.mode == .normal, current.url == url else { return }
            self.tabPreviews.store(image, for: current)
        }
    }
}
