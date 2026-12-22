import Foundation
import SwiftUI

/// A static, local ambience choice for the voyage illustration. It deliberately
/// does not run a timer: the scene remains cheap while the start surface rests.
enum MobileVoyageTimeOfDay {
    case dawn, day, dusk, night

    static var current: Self {
        switch Calendar.autoupdatingCurrent.component(.hour, from: Date()) {
        case 5..<9: .dawn
        case 9..<17: .day
        case 17..<21: .dusk
        default: .night
        }
    }

    func sky(for scheme: ColorScheme) -> Color {
        guard scheme != .dark else { return Color(red: 0.04, green: 0.11, blue: 0.16) }
        return switch self {
        case .dawn: Color(red: 1.00, green: 0.92, blue: 0.82)
        case .day: Color(red: 0.92, green: 0.98, blue: 0.98)
        case .dusk: Color(red: 0.98, green: 0.88, blue: 0.78)
        case .night: Color(red: 0.13, green: 0.23, blue: 0.30)
        }
    }

    var beacon: Color {
        switch self {
        case .dawn, .dusk: Color(red: 1, green: 0.47, blue: 0.14)
        case .day: Color(red: 1, green: 0.61, blue: 0.14)
        case .night: Color(red: 0.85, green: 0.92, blue: 0.80)
        }
    }
}
