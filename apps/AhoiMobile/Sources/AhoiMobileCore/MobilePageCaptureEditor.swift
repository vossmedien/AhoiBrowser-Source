import SwiftUI
import UIKit

private struct MobileCaptureStroke: Identifiable {
    let id = UUID()
    var points: [CGPoint]
    var color: UIColor
}

struct MobilePageCaptureEditor: View {
    let image: UIImage
    @Environment(\.dismiss) private var dismiss
    @State private var cropAmount = 0.0
    @State private var strokes: [MobileCaptureStroke] = []
    @State private var draft: MobileCaptureStroke?
    @State private var sharedImage: UIImage?
    @State private var sharePresented = false

    var body: some View {
        NavigationStack {
            VStack(spacing: 16) {
                GeometryReader { proxy in
                    let rect = imageRect(in: proxy.size)
                    ZStack {
                        Image(uiImage: image).resizable().scaledToFit()
                        Canvas { context, _ in
                            for stroke in strokes + (draft.map { [$0] } ?? []) {
                                guard stroke.points.count > 1 else { continue }
                                var path = Path()
                                path.move(to: point(stroke.points[0], in: rect))
                                for sample in stroke.points.dropFirst() { path.addLine(to: point(sample, in: rect)) }
                                context.stroke(path, with: .color(Color(stroke.color)), lineWidth: 4)
                            }
                        }
                        .gesture(penGesture(in: rect))
                        cropOverlay(in: rect)
                    }
                }
                .padding(.horizontal, 16)

                VStack(alignment: .leading, spacing: 8) {
                    Label(CompanionL10n.string("browser.capture.crop", fallback: "Crop"), systemImage: "crop")
                    Slider(value: $cropAmount, in: 0...0.35)
                }
                .padding(.horizontal, 20)

                HStack(spacing: 18) {
                    Button { strokes.removeAll() } label: { Label(CompanionL10n.string("action.clear", fallback: "Clear"), systemImage: "eraser") }
                    Button { prepareShare() } label: { Label(CompanionL10n.string("action.share", fallback: "Share"), systemImage: "square.and.arrow.up") }
                        .disabled(image.cgImage == nil)
                }
                .buttonStyle(MobileChromeButtonStyle())
                .padding(.bottom, 12)
            }
            .navigationTitle(CompanionL10n.string("browser.capture.title", fallback: "Edit Screenshot"))
            .navigationBarTitleDisplayMode(.inline)
            .toolbar { ToolbarItem(placement: .confirmationAction) { Button(CompanionL10n.string("action.done", fallback: "Done")) { dismiss() } } }
            .sheet(isPresented: $sharePresented, onDismiss: { sharedImage = nil }) {
                if let sharedImage { MobileCaptureActivity(items: [sharedImage]) }
            }
        }
    }

    private func cropOverlay(in rect: CGRect) -> some View {
        let inset = min(rect.width, rect.height) * cropAmount
        return Rectangle().path(in: rect.insetBy(dx: inset, dy: inset))
            .stroke(MobileBrowserChromeTheme.lagoon, style: StrokeStyle(lineWidth: 2, dash: [6]))
            .allowsHitTesting(false)
    }

    private func penGesture(in rect: CGRect) -> some Gesture {
        DragGesture(minimumDistance: 0)
            .onChanged { value in
                let normalized = CGPoint(x: (value.location.x - rect.minX) / rect.width, y: (value.location.y - rect.minY) / rect.height)
                guard (0...1).contains(normalized.x), (0...1).contains(normalized.y) else { return }
                if draft == nil { draft = MobileCaptureStroke(points: [normalized], color: .systemYellow) }
                else { draft?.points.append(normalized) }
            }
            .onEnded { _ in if let draft { strokes.append(draft) }; draft = nil }
    }

    private func imageRect(in size: CGSize) -> CGRect {
        let ratio = min(size.width / image.size.width, size.height / image.size.height)
        let fitted = CGSize(width: image.size.width * ratio, height: image.size.height * ratio)
        return CGRect(x: (size.width - fitted.width) / 2, y: (size.height - fitted.height) / 2, width: fitted.width, height: fitted.height)
    }

    private func point(_ normalized: CGPoint, in rect: CGRect) -> CGPoint {
        CGPoint(x: rect.minX + normalized.x * rect.width, y: rect.minY + normalized.y * rect.height)
    }

    private func prepareShare() {
        guard let cgImage = image.cgImage else { return }
        let inset = min(CGFloat(cgImage.width), CGFloat(cgImage.height)) * cropAmount
        let crop = CGRect(x: inset, y: inset, width: CGFloat(cgImage.width) - inset * 2, height: CGFloat(cgImage.height) - inset * 2).integral
        guard crop.width > 1, crop.height > 1, let cropped = cgImage.cropping(to: crop) else { return }
        let format = UIGraphicsImageRendererFormat()
        format.scale = 1
        let rendered = UIGraphicsImageRenderer(size: crop.size, format: format).image { context in
            UIImage(cgImage: cropped).draw(in: CGRect(origin: .zero, size: crop.size))
            for stroke in strokes where stroke.points.count > 1 {
                let path = UIBezierPath()
                let first = stroke.points[0]
                path.move(to: CGPoint(x: first.x * CGFloat(cgImage.width) - crop.minX, y: first.y * CGFloat(cgImage.height) - crop.minY))
                for point in stroke.points.dropFirst() { path.addLine(to: CGPoint(x: point.x * CGFloat(cgImage.width) - crop.minX, y: point.y * CGFloat(cgImage.height) - crop.minY)) }
                stroke.color.setStroke(); path.lineWidth = 8; path.lineCapStyle = .round; path.stroke()
            }
        }
        sharedImage = rendered
        sharePresented = true
    }
}

private struct MobileCaptureActivity: UIViewControllerRepresentable {
    let items: [Any]

    func makeUIViewController(context: Context) -> UIActivityViewController {
        UIActivityViewController(activityItems: items, applicationActivities: nil)
    }

    func updateUIViewController(_ controller: UIActivityViewController, context: Context) {}
}
