import Foundation
import os

/// Logging for debugging, through the system log. Read it in Console.app (filter on
/// "dropocalypse") or with:
///
///     log stream --predicate 'subsystem == "io.github.allenrobberson.dropocalypse"' --level debug
///
/// Log events (a device opened, an error, a setting loaded), never something per frame or per
/// audio block. Windows and Linux use shared/core/log.h.
enum Log {
    static let subsystem = Bundle.main.bundleIdentifier ?? "io.github.allenrobberson.dropocalypse"
    static let app = Logger(subsystem: subsystem, category: "app")
    static let audio = Logger(subsystem: subsystem, category: "audio")
    static let recording = Logger(subsystem: subsystem, category: "recording")
    static let update = Logger(subsystem: subsystem, category: "update")
    static let input = Logger(subsystem: subsystem, category: "input")
}
