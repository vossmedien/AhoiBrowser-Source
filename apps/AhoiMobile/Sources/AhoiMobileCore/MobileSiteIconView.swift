import SwiftUI
import UIKit

/// Main-actor view model over the shared site-icon loader. Rows ask it only
/// when they have a page URL but no local favicon; private rows never ask.
@MainActor
final class MobileSiteIconStore: ObservableObject {
    static let shared = MobileSiteIconStore(loader: MobileSiteIconLoader())

    @Published private(set) var images: [String: UIImage] = [:]
    private var requested: Set<String> = []
    private let loader: MobileSiteIconLoader

    init(loader: MobileSiteIconLoader) {
        self.loader = loader
    }

    func image(for pageURL: String?) -> UIImage? {
        guard let pageURL, let origin = MobileSiteIconOrigin(pageURL: pageURL) else {
            return nil
        }
        return images[origin.key]
    }

    func load(_ pageURL: String?) async {
        guard let pageURL,
              let url = URL(string: pageURL),
              let origin = MobileSiteIconOrigin(pageURL: url),
              requested.insert(origin.key).inserted else {
            return
        }
        guard let data = await loader.icon(for: url),
              let image = UIImage(data: data) else {
            return
        }
        images[origin.key] = image
    }
}

/// A row icon: the tab's own favicon when present, otherwise the icon the
/// page's origin publishes, otherwise the given placeholder.
struct MobileSiteIconView<Placeholder: View>: View {
    @ObservedObject private var store = MobileSiteIconStore.shared
    let pageURL: String?
    let localData: Data?
    let size: CGFloat
    let cornerRadius: CGFloat
    @ViewBuilder let placeholder: () -> Placeholder

    init(
        pageURL: String?,
        localData: Data? = nil,
        size: CGFloat,
        cornerRadius: CGFloat,
        @ViewBuilder placeholder: @escaping () -> Placeholder
    ) {
        self.pageURL = pageURL
        self.localData = localData
        self.size = size
        self.cornerRadius = cornerRadius
        self.placeholder = placeholder
    }

    var body: some View {
        let local = localData.flatMap(UIImage.init(data:))
        Group {
            if let image = local ?? store.image(for: pageURL) {
                Image(uiImage: image)
                    .resizable()
                    .scaledToFit()
                    .frame(width: size, height: size)
                    .clipShape(RoundedRectangle(cornerRadius: cornerRadius, style: .continuous))
            } else {
                placeholder()
            }
        }
        .task(id: local == nil ? pageURL : nil) {
            guard local == nil else { return }
            await store.load(pageURL)
        }
    }
}

extension MobileSiteIconView where Placeholder == MobileSiteIconGlobe {
    init(pageURL: String?, localData: Data? = nil, size: CGFloat, cornerRadius: CGFloat) {
        self.init(pageURL: pageURL, localData: localData, size: size, cornerRadius: cornerRadius) {
            MobileSiteIconGlobe(size: size)
        }
    }
}

struct MobileSiteIconGlobe: View {
    let size: CGFloat

    var body: some View {
        Image(systemName: "globe")
            .foregroundStyle(.secondary)
            .frame(width: size, height: size)
    }
}

/// The site icon of another device's tab with that device as a small badge,
/// so the origin device stays visible.
struct MobileRemoteSiteIcon: View {
    @ObservedObject private var store = MobileSiteIconStore.shared
    let pageURL: String
    let deviceSymbol: String
    let accentTint: Color
    let size: CGFloat

    var body: some View {
        MobileSiteIconView(pageURL: pageURL, size: size, cornerRadius: size * 0.25) {
            Image(systemName: deviceSymbol)
                .font(.body.weight(.semibold))
                .foregroundStyle(accentTint)
                .frame(width: size, height: size)
                .background(accentTint.opacity(0.12), in: RoundedRectangle(cornerRadius: size * 0.28))
        }
        .overlay(alignment: .bottomTrailing) {
            if store.image(for: pageURL) != nil {
                Image(systemName: deviceSymbol)
                    .font(.system(size: size * 0.32, weight: .semibold))
                    .foregroundStyle(accentTint)
                    .padding(2)
                    .background(.background, in: Circle())
                    .offset(x: 4, y: 4)
            }
        }
        .frame(width: size, height: size)
    }
}
