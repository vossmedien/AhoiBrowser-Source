import AVFoundation
import SwiftUI
import UIKit

/// A user-presented QR reader. It owns one video metadata session, never records
/// audio or photos, and stops it as soon as the sheet leaves the screen.
struct MobileCommandQRCodeScanner: View {
    enum ScanState: Equatable { case starting, scanning, unavailable, denied }

    let onResult: (String) -> Void
    let onCancel: () -> Void
    @State private var state: ScanState = .starting

    var body: some View {
        ZStack {
            MobileCommandScannerPreview(state: $state, onResult: onResult)
                .ignoresSafeArea()
            overlay
        }
        .accessibilityIdentifier("browser.command.qr-scanner")
    }

    @ViewBuilder
    private var overlay: some View {
        VStack(spacing: 16) {
            Spacer()
            if state == .scanning || state == .starting {
                Label(CompanionL10n.string("browser.command.qr.scanning", fallback: "Point the camera at a QR code"),
                      systemImage: "qrcode.viewfinder")
                    .foregroundStyle(.white)
                    .padding(.horizontal, 16).padding(.vertical, 10)
                    .background(.black.opacity(0.55), in: Capsule())
            } else {
                ContentUnavailableView(
                    state == .denied
                        ? CompanionL10n.string("browser.command.qr.denied", fallback: "Camera Access Needed")
                        : CompanionL10n.string("browser.command.qr.unavailable", fallback: "Camera Unavailable"),
                    systemImage: "camera.fill",
                    description: Text(state == .denied
                        ? CompanionL10n.string("browser.command.qr.denied.detail", fallback: "Allow camera access in Settings to scan a QR code.")
                        : CompanionL10n.string("browser.command.qr.unavailable.detail", fallback: "This device cannot scan QR codes."))
                )
                .padding().background(.regularMaterial, in: RoundedRectangle(cornerRadius: 20, style: .continuous))
            }
            Button(CompanionL10n.string("action.cancel", fallback: "Cancel"), action: onCancel)
                .buttonStyle(.borderedProminent)
                .tint(MobileBrowserChromeTheme.lagoon)
                .padding(.bottom, 28)
                .accessibilityIdentifier("browser.command.qr.cancel")
        }
        .padding(.horizontal, 24)
    }
}

private struct MobileCommandScannerPreview: UIViewControllerRepresentable {
    @Binding var state: MobileCommandQRCodeScanner.ScanState
    let onResult: (String) -> Void

    func makeUIViewController(context: Context) -> MobileCommandScannerController {
        MobileCommandScannerController(
            onState: { state = $0 },
            onResult: onResult
        )
    }

    func updateUIViewController(_: MobileCommandScannerController, context _: Context) {}

    static func dismantleUIViewController(_ controller: MobileCommandScannerController, coordinator _: ()) {
        controller.stop()
    }
}

/// Only serialized start/stop operations cross threads. All configuration
/// finishes on the main actor before the first start is enqueued.
private final class MobileCameraRunLoop: @unchecked Sendable {
    let capture = AVCaptureSession()
    private let queue = DispatchQueue(label: "app.ahoibrowser.camera")
    func setRunning(_ enabled: Bool) {
        queue.async { [self] in
            guard capture.isRunning != enabled else { return }
            if enabled { capture.startRunning() } else { capture.stopRunning() }
        }
    }
}

private final class MobileCommandScannerController: UIViewController, @preconcurrency AVCaptureMetadataOutputObjectsDelegate {
    private let runLoop = MobileCameraRunLoop()
    private var session: AVCaptureSession { runLoop.capture }
    private var visible = false
    private var preview: AVCaptureVideoPreviewLayer?
    private var emitted = false
    private let onState: (MobileCommandQRCodeScanner.ScanState) -> Void
    private let onResult: (String) -> Void

    init(onState: @escaping (MobileCommandQRCodeScanner.ScanState) -> Void,
         onResult: @escaping (String) -> Void) {
        self.onState = onState
        self.onResult = onResult
        super.init(nibName: nil, bundle: nil)
    }

    required init?(coder: NSCoder) { nil }

    override func viewDidAppear(_ animated: Bool) {
        super.viewDidAppear(animated)
        visible = true
        authorizeAndStart()
    }

    override func viewWillDisappear(_ animated: Bool) {
        super.viewWillDisappear(animated)
        stop()
    }

    override func viewDidLayoutSubviews() {
        super.viewDidLayoutSubviews()
        preview?.frame = view.bounds
    }

    func stop() {
        visible = false
        runLoop.setRunning(false)
    }

    private func authorizeAndStart() {
        switch AVCaptureDevice.authorizationStatus(for: .video) {
        case .authorized: configureAndStart()
        case .notDetermined:
            AVCaptureDevice.requestAccess(for: .video) { [weak self] granted in
                DispatchQueue.main.async { granted ? self?.configureAndStart() : self?.onState(.denied) }
            }
        case .denied, .restricted: onState(.denied)
        @unknown default: onState(.unavailable)
        }
    }

    private func configureAndStart() {
        guard visible, !emitted else { return }
        if preview != nil { runLoop.setRunning(true); return }
        guard let device = AVCaptureDevice.default(for: .video),
              let input = try? AVCaptureDeviceInput(device: device) else {
            onState(.unavailable)
            return
        }
        guard session.canAddInput(input) else { onState(.unavailable); return }
        session.addInput(input)
        let output = AVCaptureMetadataOutput()
        guard session.canAddOutput(output) else { onState(.unavailable); return }
        session.addOutput(output)
        output.setMetadataObjectsDelegate(self, queue: .main)
        guard output.availableMetadataObjectTypes.contains(.qr) else { onState(.unavailable); return }
        output.metadataObjectTypes = [.qr]
        let layer = AVCaptureVideoPreviewLayer(session: session)
        layer.videoGravity = .resizeAspectFill
        layer.frame = view.bounds
        view.layer.insertSublayer(layer, at: 0)
        preview = layer
        runLoop.setRunning(true)
        onState(.scanning)
    }

    func metadataOutput(_: AVCaptureMetadataOutput, didOutput metadataObjects: [AVMetadataObject], from _: AVCaptureConnection) {
        guard visible, !emitted, let code = metadataObjects.first as? AVMetadataMachineReadableCodeObject,
              let value = code.stringValue?.trimmingCharacters(in: .whitespacesAndNewlines),
              !value.isEmpty, value.utf8.count <= 8_192 else { return }
        emitted = true
        stop()
        onResult(value)
    }
}
