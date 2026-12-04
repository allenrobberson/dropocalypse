import Foundation

/// SHA-256 listings in the `sha256sum` format published with each release: "<hash>  <file>"
/// or "<hash> *<file>" (binary mode).
public enum Checksums {
    public static func sha256(for file: String, in listing: String) -> String? {
        for line in listing.split(whereSeparator: \.isNewline) {
            let trimmed = line.drop(while: { $0 == " " || $0 == "\t" })
            guard let sep = trimmed.firstIndex(where: { $0 == " " || $0 == "\t" }) else { continue }
            let hash = trimmed[..<sep]
            guard !hash.isEmpty, hash.allSatisfy({ $0.isHexDigit }) else { continue }
            var rest = trimmed[sep...].drop(while: { $0 == " " || $0 == "\t" })
            if rest.first == "*" { rest = rest.dropFirst() }
            if rest == file { return String(hash) }
        }
        return nil
    }
}
