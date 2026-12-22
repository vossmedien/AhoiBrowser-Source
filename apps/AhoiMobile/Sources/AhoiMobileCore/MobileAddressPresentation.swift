import Foundation
import AhoiCloudKitSpike

/// What the browser chrome shows for the selected page's address: the label,
/// its accessibility value, the origin and the security symbol. Private
/// browsing names only the origin (split from AhoiMobileBrowserView.swift,
/// source line budget).
struct MobileAddressPresentation: Equatable {
    let isPrivate: Bool
    let url: URL?

    /// The address to present: after a failed load the tab's committed URL,
    /// otherwise the live page URL, falling back to the tab's URL.
    static func addressURL(pageFailed: Bool, tabURL: String?, pageURL: URL?) -> URL? {
        if pageFailed, let tabURL {
            return URL(string: tabURL)
        }
        return pageURL ?? tabURL.flatMap(URL.init(string:))
    }

    var originHost: String? {
        guard let url, let host = url.host(), !host.isEmpty else { return nil }
        guard let port = url.port else { return host }
        return "\(host):\(port)"
    }

    var label: String {
        if isPrivate {
            if let host = originHost {
                return CompanionL10n.format(
                    "browser.private.address",
                    fallback: "Private · %@",
                    host
                )
            }
            return CompanionL10n.string("browser.private", fallback: "Private")
        }
        if let url {
            return originHost ?? url.absoluteString
        }
        return CompanionL10n.string("browser.search_or_address", fallback: "Search or address")
    }

    var accessibilityValue: String {
        if isPrivate {
            if let host = originHost {
                return CompanionL10n.format(
                    "browser.private.address.value",
                    fallback: "Private browsing, %@",
                    host
                )
            }
            return CompanionL10n.string("browser.private", fallback: "Private")
        }
        return url?.absoluteString
            ?? CompanionL10n.string("browser.search_or_address", fallback: "Search or address")
    }

    var securitySymbol: String {
        url?.scheme?.lowercased() == "https" ? "lock.fill" : "globe"
    }
}

/// Local ⌘T parity: a short familiar host prefix opens its known homepage,
/// while a complete address remains the user's literal navigation input.
struct MobileCommandHomepage {
    private let sites: [(host: String, home: URL)]

    init(_ candidates: [String]) {
        var seen = Set<URL>()
        sites = candidates.compactMap { value in
            guard let url = Self.safeURL(value), let home = Self.homepage(for: url),
                  var host = home.host?.lowercased(), !host.isEmpty, host != "localhost",
                  seen.insert(home).inserted else { return nil }
            if host.hasPrefix("www.") { host.removeFirst(4) }
            return (host, home)
        }
    }

    static func match(_ input: String, candidates: [String]) -> URL? {
        Self(candidates).match(input)
    }

    func match(_ input: String) -> URL? {
        let term = input.lowercased()
        guard Self.isHostPrefix(term), term != "localhost", term.utf8.count <= 253 else { return nil }
        if let site = sites.first(where: { $0.host.hasPrefix(term) }) { return site.home }
        var fuzzyHome: URL?
        for site in sites where Self.missingRepeatedLetter(term, in: site.host) {
            if let fuzzyHome, fuzzyHome != site.home { return nil }
            fuzzyHome = site.home
        }
        return fuzzyHome
    }

    private static func isHostPrefix(_ input: String) -> Bool {
        !input.isEmpty &&
            !input.contains(where: { $0.isWhitespace }) &&
            input.first != "!" && input.first != ">" && input.first != "@" &&
            !input.contains(where: { "/\\:?#@.".contains($0) })
    }

    private static func safeURL(_ value: String) -> URL? {
        guard let url = URL(string: value) else { return nil }
        return try? MobileBrowserInputRouter.validateWebURL(url)
    }

    private static func homepage(for url: URL) -> URL? {
        guard var components = URLComponents(url: url, resolvingAgainstBaseURL: false) else { return nil }
        components.path = "/"
        components.query = nil
        components.fragment = nil
        return components.url
    }

    private static func missingRepeatedLetter(_ input: String, in host: String) -> Bool {
        let typed = Array(input.lowercased())
        let candidate = Array(host.lowercased())
        guard typed.count >= 4, candidate.count > typed.count else { return false }
        for index in 1..<typed.count where candidate.indices.contains(index + 1) {
            guard candidate[index] == candidate[index - 1] else { continue }
            if Array(candidate.prefix(index)) == Array(typed.prefix(index)) &&
                Array(candidate.dropFirst(index + 1).prefix(typed.count - index)) == Array(typed.dropFirst(index)) {
                return true
            }
        }
        return false
    }
}

/// Pure local aliases from the desktop command bar. No request is made until
/// the returned, router-validated URL is explicitly opened by the caller.
enum MobileCommandShortcut {
    private struct Bang {
        let token: String
        let name: String
        let home: String
        let search: String
        let germanHome: String?
        let germanSearch: String?
    }

    private struct NewDocument {
        let shortcut: String
        let germanTitle: String
        let englishTitle: String
    }

    private static let bangs = [
        Bang(token: "g", name: "Google", home: "https://www.google.com/", search: "https://www.google.com/search?q=", germanHome: nil, germanSearch: nil),
        Bang(token: "ddg", name: "DuckDuckGo", home: "https://duckduckgo.com/", search: "https://duckduckgo.com/?q=", germanHome: nil, germanSearch: nil),
        Bang(token: "w", name: "Wikipedia", home: "https://en.wikipedia.org/", search: "https://en.wikipedia.org/w/index.php?search=", germanHome: "https://de.wikipedia.org/", germanSearch: "https://de.wikipedia.org/w/index.php?search="),
        Bang(token: "yt", name: "YouTube", home: "https://www.youtube.com/", search: "https://www.youtube.com/results?search_query=", germanHome: nil, germanSearch: nil),
        Bang(token: "gh", name: "GitHub", home: "https://github.com/", search: "https://github.com/search?q=", germanHome: nil, germanSearch: nil),
        Bang(token: "so", name: "Stack Overflow", home: "https://stackoverflow.com/", search: "https://stackoverflow.com/search?q=", germanHome: nil, germanSearch: nil),
        Bang(token: "mdn", name: "MDN", home: "https://developer.mozilla.org/", search: "https://developer.mozilla.org/search?q=", germanHome: nil, germanSearch: nil),
        Bang(token: "osm", name: "OpenStreetMap", home: "https://www.openstreetmap.org/", search: "https://www.openstreetmap.org/search?query=", germanHome: nil, germanSearch: nil),
        Bang(token: "maps", name: "Google Maps", home: "https://www.google.com/maps/", search: "https://www.google.com/maps/search/?api=1&query=", germanHome: nil, germanSearch: nil),
        Bang(token: "imdb", name: "IMDb", home: "https://www.imdb.com/", search: "https://www.imdb.com/find/?q=", germanHome: nil, germanSearch: nil),
        Bang(token: "r", name: "Reddit", home: "https://www.reddit.com/", search: "https://www.reddit.com/search/?q=", germanHome: nil, germanSearch: nil),
    ]

    private static let documents = [
        NewDocument(shortcut: "doc.new", germanTitle: "Neues Google-Dokument", englishTitle: "New Google Doc"),
        NewDocument(shortcut: "docs.new", germanTitle: "Neues Google-Dokument", englishTitle: "New Google Doc"),
        NewDocument(shortcut: "sheet.new", germanTitle: "Neue Google-Tabelle", englishTitle: "New Google Sheet"),
        NewDocument(shortcut: "sheets.new", germanTitle: "Neue Google-Tabelle", englishTitle: "New Google Sheet"),
        NewDocument(shortcut: "slide.new", germanTitle: "Neue Google-Präsentation", englishTitle: "New Google Slides deck"),
        NewDocument(shortcut: "slides.new", germanTitle: "Neue Google-Präsentation", englishTitle: "New Google Slides deck"),
        NewDocument(shortcut: "form.new", germanTitle: "Neues Google-Formular", englishTitle: "New Google Form"),
        NewDocument(shortcut: "forms.new", germanTitle: "Neues Google-Formular", englishTitle: "New Google Form"),
        NewDocument(shortcut: "site.new", germanTitle: "Neue Google-Website", englishTitle: "New Google Site"),
        NewDocument(shortcut: "sites.new", germanTitle: "Neue Google-Website", englishTitle: "New Google Site"),
        NewDocument(shortcut: "cal.new", germanTitle: "Neuer Google-Kalendertermin", englishTitle: "New Google Calendar event"),
        NewDocument(shortcut: "meet.new", germanTitle: "Neues Google-Meet-Meeting", englishTitle: "New Google Meet meeting"),
        NewDocument(shortcut: "note.new", germanTitle: "Neue Google-Keep-Notiz", englishTitle: "New Google Keep note"),
        NewDocument(shortcut: "keep.new", germanTitle: "Neue Google-Keep-Notiz", englishTitle: "New Google Keep note"),
        NewDocument(shortcut: "repo.new", germanTitle: "Neues GitHub-Repository", englishTitle: "New GitHub repository"),
        NewDocument(shortcut: "gist.new", germanTitle: "Neuer GitHub-Gist", englishTitle: "New GitHub gist"),
        NewDocument(shortcut: "word.new", germanTitle: "Neues Word-Dokument", englishTitle: "New Word document"),
        NewDocument(shortcut: "excel.new", germanTitle: "Neue Excel-Arbeitsmappe", englishTitle: "New Excel workbook"),
        NewDocument(shortcut: "powerpoint.new", germanTitle: "Neue PowerPoint-Präsentation", englishTitle: "New PowerPoint presentation"),
        NewDocument(shortcut: "figma.new", germanTitle: "Neue Figma-Datei", englishTitle: "New Figma file"),
        NewDocument(shortcut: "design.new", germanTitle: "Neues Canva-Design", englishTitle: "New Canva design"),
        NewDocument(shortcut: "notion.new", germanTitle: "Neue Notion-Seite", englishTitle: "New Notion page"),
        NewDocument(shortcut: "pen.new", germanTitle: "Neuer CodePen", englishTitle: "New CodePen pen"),
    ]

    static func match(_ input: String, german: Bool, bangs: Bool, documents: Bool) -> (title: String, url: URL, provider: String)? {
        guard input.utf8.count <= MobileTabRecord.maximumURLUTF8Bytes else { return nil }
        if bangs, input.contains("!"), let result = bang(input, german: german) { return result }
        if documents, let result = document(input, german: german) { return result }
        return nil
    }

    private static func bang(_ input: String, german: Bool) -> (title: String, url: URL, provider: String)? {
        var words = input.split(whereSeparator: { $0.isWhitespace }).map(String.init)
        guard !words.isEmpty else { return nil }
        let first = words.first.flatMap(findBang)
        let bang = first ?? (words.count > 1 ? words.popLast().flatMap(findBang) : nil)
        guard let bang else { return nil }
        if first != nil { words.removeFirst() }
        let terms = words.joined(separator: " ")
        let destination: String
        if terms.isEmpty {
            destination = german ? (bang.germanHome ?? bang.home) : bang.home
        } else {
            guard let query = encodeQuery(terms) else { return nil }
            destination = (german ? (bang.germanSearch ?? bang.search) : bang.search) + query
        }
        guard let url = URL(string: destination), let safe = try? MobileBrowserInputRouter.validateWebURL(url) else {
            return nil
        }
        return (terms.isEmpty ? bang.name : terms, safe, terms.isEmpty ? (safe.host ?? "") : bang.name)
    }

    private static func document(_ input: String, german: Bool) -> (title: String, url: URL, provider: String)? {
        let trimmed = input.trimmingCharacters(in: .whitespacesAndNewlines)
        guard !trimmed.isEmpty, trimmed.utf8.count <= 64,
              trimmed.unicodeScalars.allSatisfy({ $0.value <= 0x7F }) else { return nil }
        var shortcut = trimmed.lowercased()
        if shortcut.hasPrefix("https://") { shortcut.removeFirst(8) }
        else if shortcut.hasPrefix("http://") { shortcut.removeFirst(7) }
        if shortcut.hasSuffix("/") { shortcut.removeLast() }
        guard let document = documents.first(where: { $0.shortcut == shortcut }),
              let url = URL(string: "https://\(document.shortcut)/"),
              let safe = try? MobileBrowserInputRouter.validateWebURL(url) else { return nil }
        return (german ? document.germanTitle : document.englishTitle, safe, document.shortcut)
    }

    private static func findBang(_ token: String) -> Bang? {
        guard token.count > 1, token.first == "!",
              token.dropFirst().allSatisfy({ $0.isASCII && ($0.isLetter || $0.isNumber) }) else {
            return nil
        }
        return bangs.first { $0.token == token.dropFirst().lowercased() }
    }

    private static func encodeQuery(_ value: String) -> String? {
        let allowed = CharacterSet.alphanumerics.union(CharacterSet(charactersIn: "-._~"))
        return value.addingPercentEncoding(withAllowedCharacters: allowed)?
            .replacingOccurrences(of: "%20", with: "+")
    }
}

/// Store only searchable strings, never favicons or full session records.
/// Keep fields separate so a query cannot match across field boundaries.
struct MobileCommandTabMatch {
    let id: UUID
    let title: String
    let url: String
    let mode: MobileBrowsingMode
    let workspaceID: WorkspaceID?
    private let fields: [String]

    init?(_ record: MobileTabRecord) {
        guard record.url != nil || record.customTitle != nil else { return nil }
        id = record.id
        title = record.displayTitle
        url = record.url ?? ""
        mode = record.mode
        workspaceID = record.workspaceID
        var sources = [title, url]
        if record.title != title { sources.append(record.title) }
        fields = sources.map(Self.fold)
    }

    static func fold(_ value: String) -> String {
        value.folding(options: [.caseInsensitive, .diacriticInsensitive, .widthInsensitive], locale: .current)
    }

    func matches(_ folded: String) -> Bool {
        folded.isEmpty || fields.contains { $0.contains(folded) }
    }
}
