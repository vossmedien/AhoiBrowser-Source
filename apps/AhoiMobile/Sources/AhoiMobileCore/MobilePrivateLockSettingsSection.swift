import SwiftUI

struct MobilePrivateLockSettingsSection: View {
    @ObservedObject var lock: MobilePrivateSessionLock
    /// Board V08 groups Global Privacy Control with the private lock under "Privacy".
    @AppStorage(MobileBrowserPreferences.globalPrivacyControlKey,
                store: MobileBrowserPreferences.standardDeviceDefaults)
    private var globalPrivacyControlEnabled = false
    var body: some View {
        Section {
            Toggle(isOn: Binding(get: { lock.isEnabled }, set: { lock.setEnabled($0) })) {
                Label(CompanionL10n.string("settings.private.lock", fallback: "Lock private browsing"), systemImage: "lock")
            }
                .disabled(lock.isAuthenticating)
                .accessibilityIdentifier("settings.private.lock")
            if lock.authenticationFailed {
                Text(CompanionL10n.string("browser.private.lock.failed", fallback: "Device authentication was cancelled or unavailable. Try again."))
                    .foregroundStyle(.secondary)
                    .accessibilityIdentifier("settings.private.lock.error")
            }
            if #available(iOS 27.0, *) {
                Toggle(isOn: $globalPrivacyControlEnabled) {
                    Label(CompanionL10n.string("settings.privacy.gpc", fallback: "Send Global Privacy Control (GPC)"),
                          systemImage: "hand.raised")
                }
                .accessibilityIdentifier("settings.privacy.gpc")
            }
        } header: {
            Text(CompanionL10n.string("settings.private.section", fallback: "Privacy"))
        } footer: {
            VStack(alignment: .leading, spacing: 4) {
                Text(CompanionL10n.string("settings.private.lock.detail", fallback: "Require device authentication after leaving the app. Locking keeps private tabs open. This setting stays on this device."))
                if #available(iOS 27.0, *) {
                    Text(CompanionL10n.string(
                        "settings.privacy.gpc.detail",
                        fallback: "Ask websites not to sell or share your data. Applies to newly loaded pages in all tabs on this device. This choice is not synced; websites decide how they respond."
                    ))
                }
            }
        }
    }
}
