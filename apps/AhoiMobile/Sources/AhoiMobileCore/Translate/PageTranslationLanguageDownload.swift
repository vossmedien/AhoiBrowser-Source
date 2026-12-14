import SwiftUI
import Translation

/// A language pair the device can translate once its language pack is loaded.
struct PageTranslationLanguagePair: Equatable, Sendable {
    var source: Locale.Language
    var target: Locale.Language
}

/// The system's way to load a missing language: setting `pair` makes iOS ask
/// whether it may download the two languages. Ahoi downloads nothing itself.
/// `onPrepared` runs when the system has accepted the request; the page is
/// only translated by the next tap, and the download may still be running.
private struct PageTranslationLanguageDownload: ViewModifier {
    @Binding var pair: PageTranslationLanguagePair?
    let onPrepared: @MainActor () -> Void
    @State private var configuration: TranslationSession.Configuration?

    func body(content: Content) -> some View {
        content
            .onChange(of: pair, initial: true) { _, pair in
                configuration = pair.map {
                    TranslationSession.Configuration(source: $0.source, target: $0.target)
                }
            }
            .translationTask(
                configuration,
                action: Self.prepare { [onPrepared, $pair, requested = pair] prepared in
                    // A newer request stays in place.
                    if $pair.wrappedValue == requested {
                        $pair.wrappedValue = nil
                    }
                    if prepared {
                        onPrepared()
                    }
                }
            )
    }

    /// The session is not sendable, so the closure that uses it must not be
    /// bound to the main actor the way a closure written in `body` is.
    private nonisolated static func prepare(
        _ finished: @escaping @MainActor (Bool) -> Void
    ) -> (TranslationSession) async -> Void {
        { session in
            let prepared = (try? await session.prepareTranslation()) != nil
            await finished(prepared)
        }
    }
}

extension View {
    func pageTranslationLanguageDownload(
        _ pair: Binding<PageTranslationLanguagePair?>,
        onPrepared: @escaping @MainActor () -> Void = {}
    ) -> some View {
        modifier(PageTranslationLanguageDownload(pair: pair, onPrepared: onPrepared))
    }
}
