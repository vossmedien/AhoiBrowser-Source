import Foundation

/// Turns the text nodes of a page into the texts a translator is asked for,
/// and the translator's answers back into complete node texts. The rules and
/// limits are the desktop's (translate_segmenter.cc): the white space around
/// every text stays where it is, because the framework drops it at both ends
/// and "Read more " must not lose the space before the next link; the same
/// text in several nodes is translated once; a long text is cut at sentence
/// ends; one request carries at most `maxBatchSegments` texts or
/// `maxBatchBytes` UTF-8 bytes.
struct PageTranslationPlan {
    struct Limits {
        var maxSegmentBytes = 1200
        var maxBatchSegments = 48
        var maxBatchBytes = 6000
    }

    /// A node is the concatenation of its parts: white space and
    /// untranslatable text verbatim, everything else by reference to a segment.
    private enum Part {
        case literal(String)
        case segment(Int)
    }

    private struct Node {
        let id: Int
        var parts: [Part] = []
        var done = false
    }

    private struct Batch {
        let firstSegment: Int
        var segmentCount = 0
        /// Indexes into `nodes` that use a segment of this batch, ascending.
        var nodes: [Int] = []
    }

    /// Distinct texts to translate, over all batches.
    private(set) var segments: [String] = []
    private var translations: [String?] = []
    private var nodes: [Node] = []
    private var batches: [Batch] = []

    var batchCount: Int { batches.count }

    init(nodes sources: [PageTextNode], limits: Limits = Limits()) {
        var knownSegments: [String: Int] = [:]
        let maxSegment = max(limits.maxSegmentBytes, 16)
        for source in sources {
            var node = Node(id: source.id)
            var hasSegment = false
            for piece in Self.split(source.text, maxBytes: maxSegment) {
                let (leading, core, trailing) = Self.trimmed(piece)
                guard Self.hasTranslatableText(core) else {
                    Self.append(literal: piece, to: &node)
                    continue
                }
                Self.append(literal: leading, to: &node)
                let index = knownSegments[core] ?? segments.count
                if index == segments.count {
                    knownSegments[core] = index
                    segments.append(core)
                }
                node.parts.append(.segment(index))
                Self.append(literal: trailing, to: &node)
                hasSegment = true
            }
            if hasSegment {
                nodes.append(node)
            }
        }
        translations = Array(repeating: nil, count: segments.count)

        var batchOfSegment: [Int] = []
        batchOfSegment.reserveCapacity(segments.count)
        var batchBytes = 0
        for (index, segment) in segments.enumerated() {
            let bytes = segment.utf8.count
            if batches.isEmpty
                || batches[batches.count - 1].segmentCount >= max(limits.maxBatchSegments, 1)
                || batchBytes + bytes > limits.maxBatchBytes {
                batches.append(Batch(firstSegment: index))
                batchBytes = 0
            }
            batches[batches.count - 1].segmentCount += 1
            batchBytes += bytes
            batchOfSegment.append(batches.count - 1)
        }
        for (index, node) in nodes.enumerated() {
            for case .segment(let segment) in node.parts {
                let batch = batchOfSegment[segment]
                if batches[batch].nodes.last != index {
                    batches[batch].nodes.append(index)
                }
            }
        }
    }

    /// The texts of one batch, in the order the translator must answer them.
    func batchTexts(_ batch: Int) -> [String] {
        guard batches.indices.contains(batch) else { return [] }
        let first = batches[batch].firstSegment
        return Array(segments[first..<first + batches[batch].segmentCount])
    }

    /// Records the answers for one batch and returns every node whose text is
    /// now complete and differs from the original, in page order. An empty or
    /// missing answer keeps the original wording of that text.
    mutating func complete(batch: Int, translations answers: [String]) -> [PageTextNode] {
        guard batches.indices.contains(batch) else { return [] }
        let current = batches[batch]
        for offset in 0..<current.segmentCount {
            let index = current.firstSegment + offset
            let answer = offset < answers.count ? Self.trimmed(answers[offset]).core : ""
            translations[index] = answer.isEmpty ? segments[index] : answer
        }

        var finished: [PageTextNode] = []
        for nodeIndex in current.nodes where !nodes[nodeIndex].done {
            var original = ""
            var translated = ""
            var complete = true
            for part in nodes[nodeIndex].parts where complete {
                switch part {
                case .literal(let text):
                    original += text
                    translated += text
                case .segment(let segment):
                    if let translation = translations[segment] {
                        original += segments[segment]
                        translated += translation
                    } else {
                        complete = false
                    }
                }
            }
            guard complete else { continue }
            nodes[nodeIndex].done = true
            if translated != original {
                finished.append(PageTextNode(id: nodes[nodeIndex].id, text: translated))
            }
        }
        return finished
    }

    /// Up to `maxBytes` of the page's own wording for language detection,
    /// longer passages first: running text names the language of a page more
    /// reliably than the labels of its navigation.
    func languageSample(maxBytes: Int) -> String {
        // Stable: equally long texts keep their page order.
        let order = segments.indices.sorted {
            let left = segments[$0].utf8.count
            let right = segments[$1].utf8.count
            return left == right ? $0 < $1 : left > right
        }
        var sample = ""
        var sampleBytes = 0
        for index in order {
            let segment = segments[index]
            let separator = sample.isEmpty ? 0 : 1
            if sampleBytes + separator + segment.utf8.count <= maxBytes {
                if separator == 1 {
                    sample += "\n"
                }
                sample += segment
                sampleBytes += separator + segment.utf8.count
                continue
            }
            if !sample.isEmpty {
                continue
            }
            // The longest text alone is too long: take its beginning.
            let bytes = Array(segment.utf8)
            var cut = max(maxBytes, 0)
            while cut > 0 && bytes[cut] & 0xC0 == 0x80 {
                cut -= 1
            }
            return String(decoding: bytes[..<cut], as: UTF8.self)
        }
        return sample
    }

    // MARK: - Text rules

    /// White space as the page script's /\s/ sees it, plus the zero-width space.
    private static func isSpace(_ scalar: Unicode.Scalar) -> Bool {
        switch scalar.value {
        case 0x20, 0x09...0x0D, 0xA0, 0x1680, 0x2000...0x200B, 0x2028, 0x2029, 0x202F,
             0x205F, 0x3000, 0xFEFF:
            return true
        default:
            return false
        }
    }

    private static func trimmed(_ text: String) -> (leading: String, core: String, trailing: String) {
        let scalars = text.unicodeScalars
        guard let first = scalars.firstIndex(where: { !isSpace($0) }),
              let last = scalars.lastIndex(where: { !isSpace($0) }) else {
            return (text, "", "")
        }
        let end = scalars.index(after: last)
        return (
            String(scalars[..<first]),
            String(scalars[first..<end]),
            String(scalars[end...])
        )
    }

    /// True when `text` contains a letter of any script. Numbers, punctuation,
    /// symbols, emoji and icon-font glyphs alone are not worth a translation.
    static func hasTranslatableText(_ text: String) -> Bool {
        text.unicodeScalars.contains { scalar in
            switch scalar.properties.generalCategory {
            case .uppercaseLetter, .lowercaseLetter, .titlecaseLetter, .modifierLetter,
                 .otherLetter:
                return true
            default:
                return false
            }
        }
    }

    private static func append(literal: String, to node: inout Node) {
        guard !literal.isEmpty else { return }
        if case .literal(let previous) = node.parts.last {
            node.parts[node.parts.count - 1] = .literal(previous + literal)
        } else {
            node.parts.append(.literal(literal))
        }
    }

    private static func isASCIISpace(_ byte: UInt8) -> Bool {
        byte == 0x20 || byte == 0x0A || byte == 0x09 || byte == 0x0D
    }

    private static func isSentenceStop(_ byte: UInt8) -> Bool {
        byte == UInt8(ascii: ".") || byte == UInt8(ascii: "!") || byte == UInt8(ascii: "?")
    }

    /// Sentence ends that need no following space: 。 ！ ？
    private static let ideographicStops: [[UInt8]] = [
        [0xE3, 0x80, 0x82], [0xEF, 0xBC, 0x81], [0xEF, 0xBC, 0x9F],
    ]

    /// True when a sentence ends right before byte `cut` of `text`, with
    /// 0 < cut < text.count: after a line break, between a full stop and the
    /// space that follows it, or after that space.
    private static func sentenceEnds(before cut: Int, in text: ArraySlice<UInt8>) -> Bool {
        let at = text.startIndex + cut
        if text[at - 1] == 0x0A {
            return true
        }
        if isSentenceStop(text[at - 1]) && isASCIISpace(text[at]) {
            return true
        }
        if cut >= 2 && isASCIISpace(text[at - 1]) && isSentenceStop(text[at - 2]) {
            return true
        }
        return cut >= 3 && ideographicStops.contains { text[(at - 3)..<at].elementsEqual($0) }
    }

    /// Where to cut a text longer than `max` bytes: after the last sentence
    /// that still fits, else at the last space, else between two characters.
    private static func cutPosition(in text: ArraySlice<UInt8>, max: Int) -> Int {
        for cut in stride(from: max, to: 0, by: -1) where sentenceEnds(before: cut, in: text) {
            return cut
        }
        let start = text.startIndex
        for cut in stride(from: max, to: 0, by: -1)
        where isASCIISpace(text[start + cut - 1]) || isASCIISpace(text[start + cut]) {
            return cut
        }
        var cut = max
        while cut > 0 && text[start + cut] & 0xC0 == 0x80 {
            cut -= 1
        }
        return cut == 0 ? max : cut
    }

    /// Consecutive pieces of at most `maxBytes` UTF-8 bytes that add up to `text`.
    private static func split(_ text: String, maxBytes: Int) -> [String] {
        guard text.utf8.count > maxBytes else { return text.isEmpty ? [] : [text] }
        var pieces: [String] = []
        var rest = Array(text.utf8)[...]
        while rest.count > maxBytes {
            let cut = cutPosition(in: rest, max: maxBytes)
            pieces.append(String(decoding: rest.prefix(cut), as: UTF8.self))
            rest = rest.dropFirst(cut)
        }
        if !rest.isEmpty {
            pieces.append(String(decoding: rest, as: UTF8.self))
        }
        return pieces
    }
}
