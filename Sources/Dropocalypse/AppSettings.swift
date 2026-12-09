import DropocalypseCore
import SwiftUI

/// User-adjustable settings, persisted with UserDefaults.
final class AppSettings: ObservableObject {
    // Audio
    @AppStorage("inputDeviceUID") var inputDeviceUID: String = ""
    @AppStorage("sensitivity") var sensitivity: Double = AudioTuning.defaultSensitivity
    @AppStorage("beatThreshold") var beatThreshold: Double = AudioTuning.defaultBeatThreshold

    // Scenes
    @AppStorage("sceneIndex") var sceneIndex: Int = 0
    @AppStorage("autoCycle") var autoCycle: Bool = true
    @AppStorage("cycleSeconds") var cycleSeconds: Double = 30
    @AppStorage("changeSceneOnDrop") var changeSceneOnDrop: Bool = false
    /// Names of styles left out of auto-cycle (unchecked in the style list). Stored as names, so
    /// styles added in later versions are included automatically.
    @AppStorage("cycleSkip") var cycleSkip: String = ""
    /// MilkDrop presets from the user's own folder take part in auto-cycle only when this is on.
    @AppStorage("cycleUserPresets") var cycleUserPresets: Bool = false
    /// The folder of the user's own MilkDrop presets (a security-scoped bookmark).
    @AppStorage("milkFolderBookmark") var milkFolderBookmark: Data = Data()
    /// Set by the model: styles from here on are the user's presets (nil = none).
    var userPresetStart: Int?
    /// Check GitHub for a newer version once a day and show "Update available" in the toolbar.
    @AppStorage("checkForUpdates") var checkForUpdates: Bool = true
    @AppStorage("recordQuality") var recordQuality: Int = 1          // 0 = 720p, 1 = 1080p, 2 = 4K
    /// 0 = landscape (fills the window). 1 = portrait, a centered 9:16 frame. Recordings match it.
    @AppStorage("pictureOrientation") var pictureOrientation: Int = 0
    @AppStorage("recordFolderBookmark") var recordFolderBookmark: Data = Data()
    /// Serve the phone remote on the local network (PhoneRemote.swift).
    @AppStorage("phoneRemote") var phoneRemote: Bool = false
    /// Paired phones (one token per line), so they reconnect after a restart without scanning again.
    @AppStorage("phoneTokens") var phoneTokens: String = ""
    /// The network address the QR code uses; empty = automatic.
    @AppStorage("phoneAddress") var phoneAddress: String = ""
    /// Keep the screen on (no dimming, sleep, screen saver or lock) while full screen.
    @AppStorage("keepAwakeFullScreen") var keepAwakeFullScreen: Bool = true

    private var cachedCycleSkipKey: String?
    private var cachedSkipped: Set<String> = []

    private var skipped: Set<String> {
        let raw = cycleSkip
        if cachedCycleSkipKey != raw {
            cachedCycleSkipKey = raw
            cachedSkipped = Set(raw.split(separator: "\n").map(String.init))
        }
        return cachedSkipped
    }

    func isInCycle(_ name: String) -> Bool { !skipped.contains(name) }

    func setInCycle(_ name: String, _ on: Bool) {
        var s = skipped
        if on { s.remove(name) } else { s.insert(name) }
        cycleSkip = s.sorted().joined(separator: "\n")
    }

    func setAllInCycle(_ on: Bool) {
        let fixed = VisualScene.all.prefix(userPresetStart ?? VisualScene.all.count)
        cycleSkip = on ? "" : fixed.map(\.name).joined(separator: "\n")
    }

    /// The next checked style after `index`. If nothing is checked, cycles through all of them.
    /// The user's own presets join in only when `cycleUserPresets` is on.
    func nextCycleIndex(after index: Int) -> Int {
        SceneCycle.nextIndex(after: index, names: VisualScene.all.map(\.name), skipped: skipped,
                             cycleable: cycleUserPresets ? nil : userPresetStart)
    }

    // Logo
    @AppStorage("showLogo") var showLogo: Bool = true
    @AppStorage("logoSize") var logoSize: Double = 0.32
    @AppStorage("pulse") var pulse: Double = 0.7
    @AppStorage("squash") var squash: Double = 0.6
    @AppStorage("bounce") var bounce: Double = 0.5
    @AppStorage("slide") var slide: Double = 0.4
    @AppStorage("wobble") var wobble: Double = 0.35
    @AppStorage("glow") var glow: Double = 0.6
    @AppStorage("logoTrails") var logoTrails: Bool = false
    @AppStorage("logoTint") var logoTint: Double = 0.0
    /// Logo layers (LogoLayers.swift): how hard each move is, 0 (none) to 100 (super wild).
    @AppStorage("layerWave") var layerWave: Double = AppSettings.legacyLayer(1)
    @AppStorage("layerExplode") var layerExplode: Double = AppSettings.legacyLayer(2)
    @AppStorage("layerBands") var layerBands: Double = AppSettings.legacyLayer(3)
    @AppStorage("layerScatter") var layerScatter: Double = AppSettings.legacyLayer(4)

    var layerAmounts: LayerAmounts {
        LayerAmounts(wave: Float(layerWave), explode: Float(layerExplode), bands: Float(layerBands),
                     scatter: Float(layerScatter))
    }

    /// 1.6.0 had one move at a time ("layerMode"); that move starts at 50 after updating.
    static func legacyLayer(_ mode: Int) -> Double {
        UserDefaults.standard.integer(forKey: "layerMode") == mode ? 50 : 0
    }

    // Look
    @AppStorage("beatFlash") var beatFlash: Double = 0.4
    @AppStorage("brightness") var brightness: Double = 1.0
    @AppStorage("showStatus") var showStatus: Bool = true
    /// 0 matches the display. 30 or 60 caps the visualizer to use less CPU.
    @AppStorage("frameCap") var frameCap: Int = 0

    func resetMotion() {
        logoSize = 0.32; pulse = 0.7; squash = 0.6; bounce = 0.5; slide = 0.4
        wobble = 0.35; glow = 0.6; logoTrails = false; logoTint = 0
        layerWave = 0; layerExplode = 0; layerBands = 0; layerScatter = 0
        beatFlash = 0.4; brightness = 1.0
    }
}
