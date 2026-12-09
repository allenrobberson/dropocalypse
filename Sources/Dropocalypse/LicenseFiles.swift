import AppKit

/// Opens the license and third-party notices that ship inside the app bundle (Contents/Resources).
/// Falls back to the license on GitHub when the files are missing (for example in a `swift run` build).
enum LicenseFiles {
    static let onlineLicense = URL(string: "https://github.com/allenrobberson/dropocalypse/blob/main/LICENSE")!

    static func open() {
        let urls = ["LICENSE.txt", "THIRD-PARTY-NOTICES.txt"].compactMap {
            Bundle.main.url(forResource: $0, withExtension: nil)
        }
        if urls.isEmpty {
            NSWorkspace.shared.open(onlineLicense)
            return
        }
        for url in urls { NSWorkspace.shared.open(url) }
    }
}
