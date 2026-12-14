import SwiftUI

/// Shared motion vocabulary for Ahoi Mobile (#121 M8). It mirrors desktop
/// durations while each view keeps its own accessibility-safe transition.
enum AhoiMotion {
    enum Token: CaseIterable, Sendable {
        case quick
        case standard
        case emphasized

        var duration: TimeInterval {
            switch self {
            case .quick: 0.12
            case .standard: 0.18
            case .emphasized: 0.24
            }
        }
    }

    static func enter(_ token: Token = .standard) -> Animation {
        .timingCurve(0.2, 0, 0, 1, duration: token.duration)
    }

    static func exit(_ token: Token = .standard) -> Animation {
        .timingCurve(0.4, 0, 1, 1, duration: token.duration * 0.75)
    }

    static func contentCrossfade(_ token: Token = .standard) -> Animation {
        .easeInOut(duration: token.duration)
    }

    static func press() -> Animation {
        .easeOut(duration: Token.quick.duration)
    }
}
