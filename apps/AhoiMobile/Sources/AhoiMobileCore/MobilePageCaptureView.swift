import PDFKit
import SwiftUI
import UIKit
import WebKit

/// The current document may be absent when this is opened from Library; local
/// PDFs stay usable there and never re-open their source URL.
struct MobilePageCaptureView: View {
    let page: WebPage?
    @ObservedObject private var store = MobilePageCaptureStore.shared
    @State private var capturedImage: UIImage?
    @State private var isWorking = false
    @State private var errorMessage: String?

    var body: some View {
        NavigationStack {
            List {
                if let page {
                    Section {
                        Button { saveOffline(page) } label: {
                            Label(
                                CompanionL10n.string("browser.offline.save", fallback: "Save Offline Copy"),
                                systemImage: "arrow.down.doc"
                            )
                        }
                        .disabled(isWorking || page.isLoading || MobilePageLink.safeURL(page.url) == nil)
                        .accessibilityIdentifier("browser.offline.save")

                        Button { capture(page, scope: .fullPage) } label: {
                            Label(
                                CompanionL10n.string("browser.capture.full", fallback: "Full Page Capture"),
                                systemImage: "camera.viewfinder"
                            )
                        }
                        .disabled(isWorking || page.isLoading || MobilePageLink.safeURL(page.url) == nil)
                        .accessibilityIdentifier("browser.capture.open")

                        Button { capture(page, scope: .viewport) } label: {
                            Label(
                                CompanionL10n.string("browser.capture.viewport", fallback: "Visible Screenshot"),
                                systemImage: "viewfinder"
                            )
                        }
                        .disabled(isWorking || page.isLoading || MobilePageLink.safeURL(page.url) == nil)
                        .accessibilityIdentifier("browser.capture.viewport")
                    } header: { Text(CompanionL10n.string("browser.capture.section", fallback: "Page")) } footer: {
                        Text(CompanionL10n.string(
                            "browser.offline.detail",
                            fallback: "Offline copies are static and never contact the original website when opened."
                        ))
                    }
                }

                Section(CompanionL10n.string("library.offline", fallback: "Offline")) {
                    if store.offlinePages.isEmpty {
                        ContentUnavailableView(
                            CompanionL10n.string("browser.offline.empty", fallback: "No Offline Copies"),
                            systemImage: "arrow.down.doc",
                            description: Text(CompanionL10n.string(
                                "browser.offline.empty.detail", fallback: "Save a normal webpage to read it here without a connection."
                            ))
                        )
                    } else {
                        ForEach(store.offlinePages) { record in
                            NavigationLink {
                                MobileOfflinePDFView(record: record, documentURL: store.documentURL(for: record))
                            } label: { offlineRow(record) }
                                .accessibilityIdentifier("browser.offline.row.\(record.id.uuidString.lowercased())")
                                .contextMenu {
                                    ShareLink(item: store.documentURL(for: record)) {
                                        Label(CompanionL10n.string("action.share", fallback: "Share"),
                                              systemImage: "square.and.arrow.up")
                                    }
                                    Button(role: .destructive) { delete(record) } label: {
                                        Label(CompanionL10n.string("action.delete", fallback: "Delete"), systemImage: "trash")
                                    }
                                }
                        }
                    }
                }
            }
            .scrollContentBackground(.hidden)
            .background(MobileBrowserChromeTheme.mist)
            .navigationTitle(CompanionL10n.string("library.offline", fallback: "Offline"))
            .overlay { if isWorking { ProgressView().controlSize(.large) } }
            .alert(CompanionL10n.string("browser.capture.error", fallback: "Couldn’t create capture"),
                   isPresented: Binding(get: { errorMessage != nil }, set: { if !$0 { errorMessage = nil } })) {
                Button(CompanionL10n.string("action.ok", fallback: "OK")) { errorMessage = nil }
            } message: { Text(errorMessage ?? "") }
        }
        .sheet(isPresented: Binding(get: { capturedImage != nil }, set: { if !$0 { capturedImage = nil } })) {
            if let capturedImage { MobilePageCaptureEditor(image: capturedImage) }
        }
    }

    private func offlineRow(_ record: MobileOfflinePage) -> some View {
        HStack(spacing: 12) {
            if let url = store.previewURL(for: record), let image = UIImage(contentsOfFile: url.path) {
                Image(uiImage: image).resizable().scaledToFill().frame(width: 72, height: 48).clipShape(RoundedRectangle(cornerRadius: 8))
            } else {
                Image(systemName: "doc.richtext").frame(width: 72, height: 48)
                    .background(MobileBrowserChromeTheme.selection, in: RoundedRectangle(cornerRadius: 8))
            }
            VStack(alignment: .leading, spacing: 3) {
                Text(record.title).font(.headline).lineLimit(1)
                Text(record.sourceURL.host() ?? record.sourceURL.absoluteString).font(.caption).foregroundStyle(.secondary).lineLimit(1)
                Label(record.savedAt.formatted(date: .abbreviated, time: .shortened), systemImage: "arrow.triangle.2.circlepath")
                    .font(.caption2).foregroundStyle(MobileBrowserChromeTheme.lagoon)
            }
        }
        .frame(maxWidth: .infinity, minHeight: 56, alignment: .leading)
        .contentShape(Rectangle())
    }

    private func saveOffline(_ page: WebPage) {
        isWorking = true
        Task { @MainActor in
            defer { isWorking = false }
            do { try await store.saveOfflineCopy(from: page) }
            catch { errorMessage = CompanionL10n.string("browser.capture.failed", fallback: "The page could not be saved.") }
        }
    }

    private func capture(_ page: WebPage, scope: MobilePageCaptureScope) {
        isWorking = true
        Task { @MainActor in
            defer { isWorking = false }
            do { capturedImage = try await store.captureImage(from: page, scope: scope) }
            catch { errorMessage = CompanionL10n.string("browser.capture.failed", fallback: "The page could not be captured.") }
        }
    }

    private func delete(_ record: MobileOfflinePage) {
        do { try store.delete(record) }
        catch { errorMessage = CompanionL10n.string("browser.offline.delete_failed", fallback: "The offline copy could not be removed.") }
    }
}

private struct MobileOfflinePDFView: View {
    let record: MobileOfflinePage
    let documentURL: URL

    var body: some View {
        PDFDocumentView(url: documentURL)
            .accessibilityIdentifier("browser.offline.pdf")
            .navigationTitle(record.title)
            .navigationBarTitleDisplayMode(.inline)
            .toolbar { ShareLink(item: documentURL) { Image(systemName: "square.and.arrow.up") } }
    }
}

private struct PDFDocumentView: UIViewRepresentable {
    let url: URL
    func makeUIView(context: Context) -> PDFView {
        let view = PDFView()
        view.autoScales = true
        view.displayMode = .singlePageContinuous
        view.document = PDFDocument(url: url)
        return view
    }
    func updateUIView(_ uiView: PDFView, context: Context) {
        if uiView.document?.documentURL != url { uiView.document = PDFDocument(url: url) }
    }
}
