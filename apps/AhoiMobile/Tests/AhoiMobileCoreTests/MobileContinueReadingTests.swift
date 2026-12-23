import XCTest
@testable import AhoiMobileCore
import AhoiCloudKitSpike

final class MobileContinueReadingTests: XCTestCase {
    func testRecipientsOfferOnlySupportedNonRevokedMacs() {
        let local = deviceID("70000000-0000-4000-8000-000000000001")
        let mac = deviceID("70000000-0000-4000-8000-000000000002")
        let pad = deviceID("70000000-0000-4000-8000-000000000003")
        let revoked = deviceID("70000000-0000-4000-8000-000000000004")

        let recipients = MobileContinueReadingRecipient.available(from: [
            device(local, name: "This iPhone", kind: .iPhone),
            device(pad, name: "iPad", kind: .iPad),
            device(revoked, name: "Old Mac", kind: .mac, revoked: true),
            device(mac, name: "MacBook", kind: .mac)
        ], excluding: local)

        XCTAssertEqual(recipients.map(\.id), [mac])
    }

    func testOnlyPublicHostsMayLeaveTheDevice() {
        let local = [
            "localhost", "localhost.", "LOCALHOST..", "app.localhost.", "device.local", "device.local.",
            "nas", "nas.", "router.lan", "db.internal.", "box.home.arpa.", "printer.localdomain",
            "127.0.0.1", "127.0.0.1.", "127.1", "2130706433", "0x7f.0.0.1", "0x7f000001", "0177.0.0.1",
            "0.0.0.0", "10.1.2.3", "100.64.0.1", "169.254.1.1", "172.20.0.1", "192.168.0.4", "198.18.0.1",
            "224.0.0.1", "255.255.255.255", "[::1]", "::1", "localhos%74", "\u{FF4C}ocalhost.de", "a..de", "", ".",
        ]
        for host in local { XCTAssertFalse(MobileContinueReading.isPublicHost(host), host) }
        XCTAssertFalse(MobileContinueReading.isPublicHost(nil))
        for host in ["example.com", "example.com.", "WWW.Example.de", "xn--mller-kva.de", "local.example.com",
                     "93.184.216.34", "100.128.0.1", "172.32.0.1", "3sat.de"] {
            XCTAssertTrue(MobileContinueReading.isPublicHost(host), host)
        }
    }

    func testEmptyAnchorFallsBackToTextFragment() {
        let source = URL(string: "https://example.com/article#old-section")!
        let result = MobileContinueReading.destinationURL(
            sourceURL: source,
            anchor: "",
            excerpt: "A visible paragraph to continue reading from."
        )

        XCTAssertEqual(result?.locator, .textFragment)
        XCTAssertTrue(result?.url.fragment?.hasPrefix(":~:text=") == true)
    }

    @MainActor
    func testConsentDispatchesOnlyThePreviewURL() async {
        let preview = MobileContinueReadingPreview(
            url: URL(string: "https://example.com/article#:~:text=Visible%20paragraph")!,
            locator: .textFragment,
            excerpt: "Visible paragraph"
        )
        let consent = MobileContinueReadingConsent.confirmedAfterPreview()
        var dispatched: URL?
        await MobileContinueReading.send(preview, after: consent) { url in
            dispatched = url
        }
        XCTAssertEqual(preview.locator, .textFragment)
        XCTAssertEqual(preview.excerpt, "Visible paragraph")
        XCTAssertEqual(dispatched, preview.url)
    }

    private func device(
        _ id: DeviceID,
        name: String,
        kind: DeviceKind,
        revoked: Bool = false
    ) -> Device {
        let clock = HybridLogicalClock(physicalMilliseconds: 1_000, nodeID: id)
        return Device(
            deviceID: id,
            name: name,
            kind: kind,
            lastSeenAt: clock,
            isOnline: true,
            isRevoked: revoked,
            version: SyncVersion(modifiedAt: clock, modifiedBy: id)
        )
    }

    private func deviceID(_ rawValue: String) -> DeviceID {
        DeviceID(rawValue: UUID(uuidString: rawValue)!)
    }
}
