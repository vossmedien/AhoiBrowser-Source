import Foundation

enum MobileCommandDirective: Equatable {
    case command(String)
    case workspace(String)
}

enum MobileCommandInputResolution: Equatable {
    case shortcut(title: String, provider: String, url: URL)
    case conversion(MobileCommandConversionResult)
    case directive(MobileCommandDirective)
    case none
}

enum MobileCommandInput {
    static func resolve(_ input: String, german: Bool, bangs: Bool, documents: Bool,
                        currency: MobileCommandCurrencySnapshot?) -> MobileCommandInputResolution {
        if let directive = directive(input) { return .directive(directive) }
        if let shortcut = MobileCommandShortcut.match(input, german: german, bangs: bangs, documents: documents) {
            return .shortcut(title: shortcut.title, provider: shortcut.provider, url: shortcut.url)
        }
        if let conversion = MobileCommandConversion.match(input, rates: currency) { return .conversion(conversion) }
        return .none
    }

    private static func directive(_ input: String) -> MobileCommandDirective? {
        guard let marker = input.first, marker == ">" || marker == "@" else { return nil }
        let value = String(input.dropFirst()).trimmingCharacters(in: .whitespacesAndNewlines)
        return marker == ">" ? .command(value) : .workspace(value)
    }
}
