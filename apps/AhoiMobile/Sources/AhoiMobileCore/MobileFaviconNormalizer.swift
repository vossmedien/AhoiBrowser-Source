import Foundation
import ImageIO
import UniformTypeIdentifiers

/// Validates untrusted icon bytes and redraws the first frame as a small PNG.
/// Shared by the page-declared favicon path and the site-icon fallback; it is
/// nonisolated so the fallback can decode off the main actor.
enum MobileFaviconNormalizer {
    static let maximumNormalizedBytes = MobileTabRecord.maximumFaviconDataBytes
    static let maximumDimension = 1_024
    static let maximumPixels = 1_048_576
    static let maximumFrames = 16
    static let normalizedDimension = 64

    /// Returns a PNG of at most `normalizedDimension` pixels per edge, or nil
    /// when the input is empty, too large, not an image or has oversized frames.
    static func normalizedPNG(from data: Data, maximumInputBytes: Int) -> Data? {
        guard !data.isEmpty,
              data.count <= maximumInputBytes,
              let source = CGImageSourceCreateWithData(data as CFData, [
                kCGImageSourceShouldCache: false,
              ] as CFDictionary) else {
            return nil
        }
        let imageCount = CGImageSourceGetCount(source)
        guard imageCount > 0, imageCount <= maximumFrames else { return nil }
        for index in 0..<imageCount {
            guard let properties = CGImageSourceCopyPropertiesAtIndex(
                source,
                index,
                [kCGImageSourceShouldCache: false] as CFDictionary
            ) as? [CFString: Any],
                  let width = (properties[kCGImagePropertyPixelWidth] as? NSNumber)?.intValue,
                  let height = (properties[kCGImagePropertyPixelHeight] as? NSNumber)?.intValue,
                  width > 0,
                  height > 0,
                  width <= maximumDimension,
                  height <= maximumDimension,
                  width * height <= maximumPixels else {
                return nil
            }
        }
        let thumbnailOptions: [CFString: Any] = [
            kCGImageSourceCreateThumbnailFromImageAlways: true,
            kCGImageSourceCreateThumbnailWithTransform: true,
            kCGImageSourceShouldCacheImmediately: true,
            kCGImageSourceThumbnailMaxPixelSize: normalizedDimension,
        ]
        guard let thumbnail = CGImageSourceCreateThumbnailAtIndex(
            source,
            0,
            thumbnailOptions as CFDictionary
        ) else {
            return nil
        }
        let normalized = NSMutableData()
        guard let destination = CGImageDestinationCreateWithData(
            normalized,
            UTType.png.identifier as CFString,
            1,
            nil
        ) else {
            return nil
        }
        CGImageDestinationAddImage(destination, thumbnail, nil)
        guard CGImageDestinationFinalize(destination) else { return nil }
        let normalizedData = normalized as Data
        guard !normalizedData.isEmpty,
              normalizedData.count <= maximumNormalizedBytes else {
            return nil
        }
        return normalizedData
    }
}
