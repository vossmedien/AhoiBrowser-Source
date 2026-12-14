import SwiftUI
import WidgetKit

/// Home-screen widget that opens a favorite (#69 K1). It reads only the
/// app's local excerpt in the App Group; a tap sends the favorite's ID to the
/// app, which re-resolves it against its current favorites before opening.
@main
struct AhoiWidgetsBundle: WidgetBundle {
    var body: some Widget {
        AhoiFavoritesWidget()
    }
}

struct AhoiFavoritesWidget: Widget {
    var body: some WidgetConfiguration {
        StaticConfiguration(kind: AhoiSystemExcerpt.favoritesWidgetKind, provider: FavoritesProvider()) { entry in
            FavoritesWidgetView(entry: entry)
                .containerBackground(.fill.tertiary, for: .widget)
        }
        .configurationDisplayName("Ahoi Favorites")
        .description("Opens a favorite from your Ahoi Workspaces.")
        .supportedFamilies([.systemSmall, .systemMedium])
    }
}

struct FavoritesEntry: TimelineEntry {
    let date: Date
    let favorites: [AhoiSystemExcerpt.Favorite]
}

struct FavoritesProvider: TimelineProvider {
    func placeholder(in context: Context) -> FavoritesEntry {
        FavoritesEntry(date: .now, favorites: [Self.sample])
    }

    func getSnapshot(in context: Context, completion: @escaping (FavoritesEntry) -> Void) {
        let favorites = Self.storedFavorites()
        completion(FavoritesEntry(
            date: .now,
            favorites: favorites.isEmpty && context.isPreview ? [Self.sample] : favorites
        ))
    }

    func getTimeline(in context: Context, completion: @escaping (Timeline<FavoritesEntry>) -> Void) {
        // The app reloads this timeline whenever it writes a new excerpt.
        completion(Timeline(entries: [FavoritesEntry(date: .now, favorites: Self.storedFavorites())], policy: .never))
    }

    static func storedFavorites() -> [AhoiSystemExcerpt.Favorite] {
        AhoiSystemAppGroup.containerURL().flatMap(AhoiSystemExcerpt.read)?.favorites ?? []
    }

    static let sample = AhoiSystemExcerpt.Favorite(
        id: UUID(), workspaceID: UUID(), title: "Ahoi", host: "ahoibrowser.app", workspaceName: "Inbox"
    )
}

struct FavoritesWidgetView: View {
    @Environment(\.widgetFamily) private var family
    let entry: FavoritesEntry

    var body: some View {
        if entry.favorites.isEmpty {
            VStack(alignment: .leading, spacing: 8) {
                SailMark()
                Spacer(minLength: 0)
                Text("Mark a page as a favorite in Ahoi.")
                    .font(.footnote)
                    .foregroundStyle(.secondary)
            }
            .frame(maxWidth: .infinity, maxHeight: .infinity, alignment: .topLeading)
        } else if family == .systemSmall, let favorite = entry.favorites.first {
            SmallFavoriteView(favorite: favorite)
                .widgetURL(favorite.link.url)
        } else {
            MediumFavoritesView(favorites: Array(entry.favorites.prefix(4)))
        }
    }
}

private struct SmallFavoriteView: View {
    let favorite: AhoiSystemExcerpt.Favorite

    var body: some View {
        VStack(alignment: .leading, spacing: 0) {
            HStack(alignment: .top) {
                Monogram(favorite: favorite, size: 40)
                Spacer(minLength: 0)
                SailMark()
            }
            Spacer(minLength: 6)
            Text(favorite.title)
                .font(.headline)
                .lineLimit(2)
                .privacySensitive()
            Text("\(favorite.workspaceName) · \(favorite.host)")
                .font(.caption)
                .foregroundStyle(.secondary)
                .lineLimit(1)
                .privacySensitive()
        }
        .frame(maxWidth: .infinity, maxHeight: .infinity, alignment: .topLeading)
        .accessibilityElement(children: .ignore)
        .accessibilityLabel(Text("Open favorite \(favorite.title), Workspace \(favorite.workspaceName)"))
        .accessibilityAddTraits(.isLink)
    }
}

private struct MediumFavoritesView: View {
    let favorites: [AhoiSystemExcerpt.Favorite]

    var body: some View {
        VStack(alignment: .leading, spacing: 10) {
            HStack(spacing: 6) {
                SailMark()
                Text("Ahoi Favorites")
                    .font(.caption.weight(.semibold))
                    .foregroundStyle(.secondary)
            }
            .accessibilityHidden(true)
            LazyVGrid(columns: [GridItem(.flexible()), GridItem(.flexible())], spacing: 8) {
                ForEach(favorites) { favorite in
                    Link(destination: favorite.link.url) {
                        HStack(spacing: 8) {
                            Monogram(favorite: favorite, size: 28)
                            Text(favorite.title)
                                .font(.footnote.weight(.semibold))
                                .lineLimit(1)
                                .privacySensitive()
                            Spacer(minLength: 0)
                        }
                        .padding(.horizontal, 8)
                        .frame(minHeight: 44)
                        .background(.background.opacity(0.8), in: RoundedRectangle(cornerRadius: 12))
                    }
                    .accessibilityLabel(Text("Open favorite \(favorite.title), Workspace \(favorite.workspaceName)"))
                }
            }
            Spacer(minLength: 0)
        }
    }
}

private struct Monogram: View {
    let favorite: AhoiSystemExcerpt.Favorite
    let size: CGFloat

    private static let palette: [Color] = [
        Color(red: 0.11, green: 0.37, blue: 0.82), Color(red: 0.06, green: 0.46, blue: 0.43),
        Color(red: 0.76, green: 0.25, blue: 0.05), Color(red: 0.43, green: 0.16, blue: 0.85),
    ]

    var body: some View {
        Text(String(favorite.title.prefix(1)).uppercased())
            .font(.system(size: size * 0.45, weight: .bold))
            .foregroundStyle(.white)
            .frame(width: size, height: size)
            .background(Self.palette[Int(favorite.id.uuid.0) % Self.palette.count],
                        in: RoundedRectangle(cornerRadius: size * 0.3))
            .accessibilityHidden(true)
    }
}

private struct SailMark: View {
    var body: some View {
        Image(systemName: "sailboat.fill")
            .font(.footnote)
            .foregroundStyle(Color(red: 0.76, green: 0.25, blue: 0.05))
            .accessibilityHidden(true)
    }
}
