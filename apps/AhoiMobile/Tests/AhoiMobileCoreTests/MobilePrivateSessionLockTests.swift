import XCTest
import Foundation
@testable import AhoiMobileCore

@MainActor
final class MobilePrivateSessionLockTests: XCTestCase {
    private final class Auth: MobilePrivateAuthenticating {
        // Deliberately allows late replies after cancel to exercise the epoch fence.
        var available = true
        var reply: (@MainActor @Sendable (Bool) -> Void)?
        var cancelled = false
        func isAvailable() -> Bool { available }
        func evaluate(reason: String, completion: @escaping @MainActor @Sendable (Bool) -> Void) { reply = completion }
        func cancel() { cancelled = true }
    }

    func testBackgroundInvalidatesSuccessfulButNotYetActiveAuthentication() async {
        let name = "AhoiPrivateLockTests.\(UUID())"
        let defaults = UserDefaults(suiteName: name)!
        defer { defaults.removePersistentDomain(forName: name) }
        let auth = Auth()
        let lock = MobilePrivateSessionLock(defaults: defaults, makeAuthenticator: { auth })
        lock.sessionGeneration = { 1 }
        lock.sceneBecameActive("own-scene")
        lock.setEnabled(true)
        lock.authenticate(scene: "own-scene")
        lock.sceneBecameInactive("own-scene")
        auth.reply?(true)
        XCTAssertTrue(lock.isLocked)
        lock.sceneEnteredBackground("own-scene")
        lock.sceneBecameActive("own-scene")
        XCTAssertTrue(lock.isLocked)
        XCTAssertTrue(lock.isEnabled)
    }

    func testSystemPromptInactivityAndFailedAttemptRemainProtected() async {
        let name = "AhoiPrivateLockTests.\(UUID())"
        let defaults = UserDefaults(suiteName: name)!
        defer { defaults.removePersistentDomain(forName: name) }
        let auth = Auth()
        let lock = MobilePrivateSessionLock(defaults: defaults, makeAuthenticator: { auth })
        lock.sessionGeneration = { 7 }
        lock.sceneBecameActive("own-scene")
        lock.setEnabled(true)
        lock.authenticate(scene: "own-scene")
        auth.reply?(false)
        XCTAssertTrue(lock.isLocked)
        lock.authenticate(scene: "own-scene")
        lock.sceneBecameInactive("own-scene")
        auth.reply?(true)
        XCTAssertTrue(lock.isLocked)
        lock.sceneBecameActive("own-scene")
        XCTAssertFalse(lock.isLocked)
        XCTAssertTrue(lock.isEnabled)
    }

    func testOtherSceneBackgroundAndNewSessionRejectOldGrant() async {
        let name = "AhoiPrivateLockTests.\(UUID())"
        let defaults = UserDefaults(suiteName: name)!
        defer { defaults.removePersistentDomain(forName: name) }
        let auth = Auth()
        let lock = MobilePrivateSessionLock(defaults: defaults, makeAuthenticator: { auth })
        var session: UInt64? = 1
        lock.sessionGeneration = { session }
        lock.sceneBecameActive("A")
        lock.sceneBecameActive("B")
        lock.setEnabled(true)
        lock.authenticate(scene: "A")
        let oldReply = auth.reply
        lock.sceneEnteredBackground("B")
        oldReply?(true)
        XCTAssertTrue(lock.isLocked)
        lock.authenticate(scene: "A")
        session = 2
        auth.reply?(true)
        XCTAssertTrue(lock.isLocked)
        lock.setEnabled(false)
        XCTAssertTrue(lock.isEnabled)
        auth.reply?(false)
        XCTAssertTrue(lock.isEnabled)
    }

    private func makeDraftLock() -> (lock: MobilePrivateSessionLock, auth: Auth, cleanUp: () -> Void) {
        let name = "AhoiPrivateLockTests.\(UUID())"
        let defaults = UserDefaults(suiteName: name)!
        let auth = Auth()
        let lock = MobilePrivateSessionLock(defaults: defaults, makeAuthenticator: { auth })
        lock.sceneBecameActive("own-scene")
        lock.setEnabled(true)
        return (lock, auth, { defaults.removePersistentDomain(forName: name) })
    }

    func testFirstPrivateAddressDraftLocksInBackgroundAndUnlocks() async {
        let (lock, auth, cleanUp) = makeDraftLock()
        defer { cleanUp() }
        let window = UUID()
        lock.setPrivateDraft(window, open: true)
        XCTAssertFalse(lock.isLocked, "Typing a private address needs no unlock.")
        lock.sceneEnteredBackground("own-scene")
        XCTAssertTrue(lock.isLocked)
        lock.sceneBecameActive("own-scene")
        XCTAssertTrue(lock.isLocked)
        lock.authenticate(scene: "own-scene")
        auth.reply?(true)
        XCTAssertFalse(lock.isLocked)
        lock.sceneBecameInactive("own-scene")
        XCTAssertTrue(lock.isLocked)
        // Discarding the draft leaves nothing to protect.
        lock.setPrivateDraft(window, open: false)
        XCTAssertFalse(lock.isLocked)
    }

    func testDraftGrantDoesNotCoverALaterDraftOrSession() async {
        let (lock, auth, cleanUp) = makeDraftLock()
        defer { cleanUp() }
        let first = UUID(), second = UUID()
        lock.setPrivateDraft(first, open: true)
        lock.setPrivateDraft(second, open: true)
        lock.sceneEnteredBackground("own-scene")
        lock.setPrivateDraft(first, open: false)
        XCTAssertTrue(lock.isLocked, "The other window's draft is still open.")
        lock.sceneBecameActive("own-scene")
        lock.authenticate(scene: "own-scene")
        lock.sessionGeneration = { 4 }
        lock.privateSessionChanged()
        auth.reply?(true)
        XCTAssertTrue(lock.isLocked)
        // The session keeps its own lock after the last draft is gone.
        lock.setPrivateDraft(second, open: false)
        XCTAssertTrue(lock.isLocked)
    }
}
