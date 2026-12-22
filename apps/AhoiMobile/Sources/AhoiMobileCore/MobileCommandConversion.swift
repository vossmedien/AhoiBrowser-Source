import Foundation

struct MobileCommandConversionResult: Equatable {
    let input: Decimal
    let inputUnit: String
    let output: Decimal
    let outputUnit: String
    let isCurrency: Bool

    var display: String {
        "\(MobileCommandConversion.format(output)) \(outputUnit)"
    }
}

enum MobileCommandConversion {
    private enum Kind { case length, mass, volume, speed, temperature }
    private struct Unit {
        let kind: Kind
        let symbol: String
        let factor: Decimal
    }

    private static let units: [String: Unit] = [
        "m": .init(kind: .length, symbol: "m", factor: 1), "km": .init(kind: .length, symbol: "km", factor: 1_000),
        "cm": .init(kind: .length, symbol: "cm", factor: Decimal(string: "0.01")!), "mm": .init(kind: .length, symbol: "mm", factor: Decimal(string: "0.001")!),
        "mi": .init(kind: .length, symbol: "mi", factor: Decimal(string: "1609.344")!), "ft": .init(kind: .length, symbol: "ft", factor: Decimal(string: "0.3048")!),
        "kg": .init(kind: .mass, symbol: "kg", factor: 1), "g": .init(kind: .mass, symbol: "g", factor: Decimal(string: "0.001")!),
        "lb": .init(kind: .mass, symbol: "lb", factor: Decimal(string: "0.45359237")!), "oz": .init(kind: .mass, symbol: "oz", factor: Decimal(string: "0.028349523125")!),
        "l": .init(kind: .volume, symbol: "L", factor: 1), "ml": .init(kind: .volume, symbol: "ml", factor: Decimal(string: "0.001")!),
        "gal": .init(kind: .volume, symbol: "gal", factor: Decimal(string: "3.785411784")!),
        "km/h": .init(kind: .speed, symbol: "km/h", factor: Decimal(string: "0.2777777778")!), "mph": .init(kind: .speed, symbol: "mph", factor: Decimal(string: "0.44704")!),
        "m/s": .init(kind: .speed, symbol: "m/s", factor: 1),
    ]

    static func match(_ input: String, rates: MobileCommandCurrencySnapshot? = nil) -> MobileCommandConversionResult? {
        let parts = input.lowercased().split(whereSeparator: { $0.isWhitespace }).map(String.init)
        guard parts.count == 4 || parts.count == 3, let value = decimal(parts[0]) else { return nil }
        let targetToken = parts.count == 4 ? parts[3] : parts[2]
        guard parts.count == 3 || parts[2] == "to" || parts[2] == "in" || parts[2] == "→" else { return nil }
        if let source = unit(parts[1]), let target = unit(targetToken), source.kind == target.kind {
            let output: Decimal
            if source.kind == .temperature { output = temperature(value, from: source.symbol, to: target.symbol) }
            else { output = value * source.factor / target.factor }
            return .init(input: value, inputUnit: source.symbol, output: output, outputUnit: target.symbol, isCurrency: false)
        }
        guard let rates, let from = rates.rate(for: parts[1]), let to = rates.rate(for: targetToken), from > 0, to > 0 else { return nil }
        return .init(input: value, inputUnit: parts[1].uppercased(), output: value / from * to,
                     outputUnit: targetToken.uppercased(), isCurrency: true)
    }

    /// This only recognises a local currency-shaped input. Fetching remains a
    /// separate, user-triggered action in the command sheet.
    static func requestsCurrencyRates(_ input: String) -> Bool {
        let parts = input.split(whereSeparator: { $0.isWhitespace }).map(String.init)
        guard parts.count == 3 || parts.count == 4, decimal(parts[0]) != nil,
              parts.count == 3 || parts[2].lowercased() == "to" || parts[2].lowercased() == "in" || parts[2] == "→"
        else { return false }
        let target = parts.count == 4 ? parts[3] : parts[2]
        return currencyCode(parts[1]) && currencyCode(target)
    }

    static func format(_ value: Decimal) -> String {
        let number = NSDecimalNumber(decimal: value)
        let formatter = NumberFormatter()
        formatter.locale = Locale.current
        formatter.numberStyle = .decimal
        formatter.maximumFractionDigits = 6
        formatter.minimumFractionDigits = 0
        return formatter.string(from: number) ?? number.stringValue
    }

    private static func unit(_ value: String) -> Unit? {
        let aliases = [
            "meter": "m", "metern": "m", "metre": "m", "kilometer": "km", "kilometern": "km", "kilometre": "km",
            "meile": "mi", "meilen": "mi", "c": "°c", "celsius": "°c", "f": "°f", "fahrenheit": "°f",
            "kph": "km/h", "liter": "l", "litern": "l", "litre": "l",
        ]
        let normalized = aliases[value] ?? value
        if normalized == "°c" || normalized == "°f" || normalized == "k" { return .init(kind: .temperature, symbol: normalized, factor: 1) }
        return units[normalized]
    }

    private static func decimal(_ value: String) -> Decimal? {
        Decimal(string: value.replacingOccurrences(of: ",", with: "."), locale: Locale(identifier: "en_US_POSIX"))
    }

    private static func currencyCode(_ value: String) -> Bool {
        value.count == 3 && value.unicodeScalars.allSatisfy { $0.isASCII && CharacterSet.letters.contains($0) }
    }

    private static func temperature(_ value: Decimal, from: String, to: String) -> Decimal {
        if from == to { return value }
        let celsius: Decimal
        switch from { case "°f": celsius = (value - 32) * 5 / 9; case "k": celsius = value - Decimal(string: "273.15")!; default: celsius = value }
        switch to { case "°f": return celsius * 9 / 5 + 32; case "k": return celsius + Decimal(string: "273.15")!; default: return celsius }
    }
}
