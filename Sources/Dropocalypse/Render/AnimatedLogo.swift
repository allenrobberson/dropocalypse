import AppKit
import DropoRemote

/// An animated GIF logo (two or more frames), decoded by shared/remote/logo_gif.cpp: every frame
/// composed as browsers show it, cropped to one box, padded for the glow and premultiplied.
final class AnimatedLogo {
    let width: Int
    let height: Int
    let frames: [[UInt8]]
    let delaysMs: [Int32]

    /// clearMode: 0 as is, 1 transparent background, 2 also enclosed areas (like inside letters).
    init?(data: Data, clearMode: Int = 0) {
        var g = logo_gif()
        let ok: Int32 = data.withUnsafeBytes { buf -> Int32 in
            guard let base = buf.bindMemory(to: UInt8.self).baseAddress, logo_is_gif(base, buf.count) != 0 else { return 0 }
            // At most 400 frames and 384 MB of frames, the long side at most LogoTexture.maxSize.
            return logo_gif_decode(base, buf.count, Int32(LogoTexture.maxSize), 400, 384 << 20, &g)
        }
        guard ok != 0 else { return nil }
        defer { logo_gif_free(&g) }
        guard g.frame_count >= 2, logo_gif_prepare(&g, Int32(clearMode), 0.06) != 0,
              let rgba = g.rgba, let delays = g.delays_ms else { return nil }
        let w = Int(g.width), h = Int(g.height), n = Int(g.frame_count)
        let frameBytes = w * h * 4
        var frames: [[UInt8]] = []
        frames.reserveCapacity(n)
        for f in 0..<n {
            frames.append(Array(UnsafeBufferPointer(start: rgba + f * frameBytes, count: frameBytes)))
        }
        width = w
        height = h
        self.frames = frames
        delaysMs = Array(UnsafeBufferPointer(start: delays, count: n))
    }

    /// Loads a saved file; ".clear1.gif" / ".clear2.gif" files get their background cleared again.
    convenience init?(url: URL, clearMode: Int? = nil) {
        guard let data = try? Data(contentsOf: url) else { return nil }
        self.init(data: data, clearMode: clearMode ?? Self.clearMode(forFile: url.lastPathComponent))
    }

    /// True when `data` is a GIF (the caller then tries it as an animation first).
    static func isGIF(_ data: Data) -> Bool {
        data.withUnsafeBytes { buf in
            guard let base = buf.bindMemory(to: UInt8.self).baseAddress else { return false }
            return logo_is_gif(base, buf.count) != 0
        }
    }

    /// The frame showing `seconds` into the looping animation.
    func frame(at seconds: Double) -> Int {
        delaysMs.withUnsafeBufferPointer { Int(logo_gif_frame_at($0.baseAddress, Int32($0.count), seconds * 1000)) }
    }

    /// The first frame as a picture (for the Logo menu and the "solid background?" check).
    var firstImage: NSImage? {
        guard let first = frames.first,
              let provider = CGDataProvider(data: Data(first) as CFData),
              let cg = CGImage(width: width, height: height, bitsPerComponent: 8, bitsPerPixel: 32, bytesPerRow: width * 4,
                               space: CGColorSpace(name: CGColorSpace.sRGB)!,
                               bitmapInfo: CGBitmapInfo(rawValue: CGImageAlphaInfo.premultipliedLast.rawValue),
                               provider: provider, decode: nil, shouldInterpolate: true, intent: .defaultIntent)
        else { return nil }
        return NSImage(cgImage: cg, size: NSSize(width: width, height: height))
    }

    // Animated logos whose background was made transparent keep the original GIF, renamed with
    // ".clear1.gif" (background only) or ".clear2.gif" (also enclosed areas), and are cleared
    // again each time they load. GIF itself can't store soft edges, so the original is the safest copy.

    static func clearMode(forFile name: String) -> Int {
        let lower = name.lowercased()
        if lower.hasSuffix(".clear1.gif") { return 1 }
        if lower.hasSuffix(".clear2.gif") { return 2 }
        return 0
    }

    static func clearName(_ name: String, holes: Bool) -> String {
        var base = name
        if clearMode(forFile: name) != 0 {
            base = String(name.dropLast(11))
        } else if let dot = name.lastIndex(of: ".") {
            base = String(name[..<dot])
        }
        return base + (holes ? ".clear2.gif" : ".clear1.gif")
    }
}
