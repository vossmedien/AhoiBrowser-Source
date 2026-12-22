import Foundation

/// ECB reference rates are EUR-based and dated; they are never fetched while typing.
struct MobileCommandCurrencySnapshot: Codable, Equatable, Sendable {
    let date: String
    let rates: [String: Decimal]

    func rate(for currency: String) -> Decimal? {
        currency.uppercased() == "EUR" ? 1 : rates[currency.uppercased()]
    }
}

@MainActor
final class MobileCommandCurrencyCache {
    static let sourceURL = URL(string: "https://www.ecb.europa.eu/stats/eurofxref/eurofxref-daily.xml")!
    private static let storageKey = "ahoi.mobile.command.ecb-rates.v1"
    private let defaults: UserDefaults
    private(set) var snapshot: MobileCommandCurrencySnapshot?

    init(defaults: UserDefaults = .standard) {
        self.defaults = defaults
        snapshot = defaults.data(forKey: Self.storageKey).flatMap { try? JSONDecoder().decode(MobileCommandCurrencySnapshot.self, from: $0) }
    }

    /// Explicit user action only. The fixed ECB URL has no query or user input.
    func refresh() async throws -> MobileCommandCurrencySnapshot {
        var request = URLRequest(url: Self.sourceURL)
        request.cachePolicy = .reloadIgnoringLocalCacheData
        request.timeoutInterval = 12
        request.setValue("application/xml", forHTTPHeaderField: "Accept")
        let (data, response) = try await URLSession.shared.data(for: request)
        guard data.count <= 256_000, let http = response as? HTTPURLResponse, http.statusCode == 200,
              let decoded = MobileCommandECBParser.parse(data) else { throw MobileCommandCurrencyError.invalidResponse }
        snapshot = decoded
        defaults.set(try JSONEncoder().encode(decoded), forKey: Self.storageKey)
        return decoded
    }
}

enum MobileCommandCurrencyError: Error { case invalidResponse }

private final class MobileCommandECBParser: NSObject, XMLParserDelegate {
    private var date: String?
    private var rates: [String: Decimal] = [:]

    static func parse(_ data: Data) -> MobileCommandCurrencySnapshot? {
        let delegate = MobileCommandECBParser()
        let parser = XMLParser(data: data)
        parser.delegate = delegate
        guard parser.parse(), let date = delegate.date, !delegate.rates.isEmpty else { return nil }
        return .init(date: date, rates: delegate.rates)
    }

    func parser(_: XMLParser, didStartElement _: String, namespaceURI _: String?, qualifiedName _: String?, attributes: [String: String] = [:]) {
        if let time = attributes["time"] { date = time }
        guard let currency = attributes["currency"], let raw = attributes["rate"],
              currency.count == 3, currency.allSatisfy(\.isASCII),
              let value = Decimal(string: raw, locale: Locale(identifier: "en_US_POSIX")), value > 0 else { return }
        rates[currency] = value
    }
}
