import Foundation
import SwiftUI

public struct MobileHTTPAuthenticationRequest: Identifiable, Equatable {
    public let id: UUID
    public let tabID: UUID
    public let host: String
    public let realm: String?
    public let isPrivate: Bool
    public let isSecure: Bool
    public let previousFailureCount: Int

    public init(
        id: UUID = UUID(), tabID: UUID, host: String, realm: String?,
        isPrivate: Bool, isSecure: Bool, previousFailureCount: Int
    ) {
        self.id = id
        self.tabID = tabID
        self.host = host
        self.realm = realm
        self.isPrivate = isPrivate
        self.isSecure = isSecure
        self.previousFailureCount = previousFailureCount
    }
}

@MainActor
public final class MobileHTTPAuthenticationCoordinator: ObservableObject {
    @Published public private(set) var pendingRequest: MobileHTTPAuthenticationRequest?
    private var continuation: CheckedContinuation<(URLSession.AuthChallengeDisposition, URLCredential?), Never>?

    public init() {}

    public func request(_ request: MobileHTTPAuthenticationRequest) async -> (URLSession.AuthChallengeDisposition, URLCredential?) {
        // Never reuse a visible credential form for a different host.
        guard pendingRequest == nil, !Task.isCancelled else {
            return (.cancelAuthenticationChallenge, nil)
        }
        pendingRequest = request
        return await withTaskCancellationHandler {
            await withCheckedContinuation { continuation in
                self.continuation = continuation
            }
        } onCancel: {
            Task { @MainActor [weak self] in self?.cancel(requestID: request.id) }
        }
    }

    public func submit(requestID: UUID, username: String, password: String) {
        guard pendingRequest?.id == requestID else { return }
        resolve(.useCredential, URLCredential(user: username, password: password, persistence: .none))
    }

    public func cancel(requestID: UUID) {
        guard pendingRequest?.id == requestID else { return }
        resolve(.cancelAuthenticationChallenge, nil)
    }

    public func cancelPending(forTabID tabID: UUID) {
        guard pendingRequest?.tabID == tabID else { return }
        resolve(.cancelAuthenticationChallenge, nil)
    }

    public func cancelPending(unlessTabID tabID: UUID?) {
        guard let pendingRequest, pendingRequest.tabID != tabID else { return }
        resolve(.cancelAuthenticationChallenge, nil)
    }

    private func resolve(_ disposition: URLSession.AuthChallengeDisposition, _ credential: URLCredential?) {
        pendingRequest = nil
        continuation?.resume(returning: (disposition, credential))
        continuation = nil
    }
}

struct MobileHTTPAuthenticationSheet: View {
    let request: MobileHTTPAuthenticationRequest
    let submit: (String, String) -> Void
    let cancel: () -> Void
    @State private var username = ""
    @State private var password = ""
    @FocusState private var passwordFocused: Bool

    var body: some View {
        NavigationStack {
            Form {
                Section {
                    Text(request.host).font(.headline)
                    if let realm = request.realm, !realm.isEmpty {
                        LabeledContent(CompanionL10n.string("browser.http_auth.realm", fallback: "Area")) {
                            Text(verbatim: realm).lineLimit(2)
                        }
                    } else {
                        Text(CompanionL10n.string("browser.http_auth.credentials", fallback: "Requests a username and password."))
                            .foregroundStyle(.secondary)
                    }
                    if !request.isSecure {
                        Label(CompanionL10n.string("browser.http_auth.insecure", fallback: "Unencrypted connection. Others on this network may read your password."), systemImage: "exclamationmark.triangle.fill")
                            .foregroundStyle(.orange)
                    }
                }
                Section {
                    TextField(CompanionL10n.string("browser.http_auth.username", fallback: "Username"), text: $username)
                        .textContentType(.username).autocorrectionDisabled().textInputAutocapitalization(.never)
                    SecureField(CompanionL10n.string("browser.http_auth.password", fallback: "Password"), text: $password)
                        .textContentType(.password).focused($passwordFocused)
                    if request.previousFailureCount > 0 {
                        Text(CompanionL10n.string("browser.http_auth.failed", fallback: "Username or password was not accepted. Try again."))
                            .foregroundStyle(.red)
                    }
                }
                if request.isPrivate {
                    Text(CompanionL10n.string("browser.http_auth.private", fallback: "These credentials are not saved."))
                        .font(.footnote).foregroundStyle(.secondary)
                }
            }
            .navigationTitle(CompanionL10n.string("browser.http_auth.title", fallback: "Sign In"))
            .toolbar {
                ToolbarItem(placement: .cancellationAction) {
                    Button(CompanionL10n.string("action.cancel", fallback: "Cancel"), action: cancel)
                }
                ToolbarItem(placement: .confirmationAction) {
                    Button(CompanionL10n.string("browser.http_auth.submit", fallback: "Sign In")) {
                        submit(username, password)
                        password = ""
                    }.disabled(username.isEmpty || password.isEmpty)
                }
            }
        }
        .onChange(of: request.id, initial: true) { _, _ in
            passwordFocused = request.previousFailureCount > 0
        }
        .onDisappear { password = "" }
    }
}
