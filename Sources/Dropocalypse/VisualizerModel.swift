import AppKit
import DropocalypseCore
import DropoRemote
import ImageIO
import SwiftUI
import UniformTypeIdentifiers

/// App-level state shared by the window, the settings panel and the renderer.
final class VisualizerModel: NSObject, ObservableObject {
    /// First, so it sees the settings as they were before this launch touches them.
    let whatsNew = WhatsNew()
    let settings = AppSettings()
    let capture = AudioCapture()
    let updates = UpdateChecker()
    /// The phone remote (PhoneRemote.swift).
    private(set) lazy var phone = PhoneRemote(model: self)

    // Top toolbar auto-hide.
    @Published private(set) var toolbarVisible = true
    @Published var openPopover: String?          // a toolbar drop-down is open → stay visible
    @Published var pointerOverToolbar = false
    @Published private(set) var isFullScreen = false {
        didSet { updateKeepAwake() }
    }

    /// The screen stays on while full screen (KeepAwake.swift), unless turned off in Look.
    func updateKeepAwake() {
        KeepAwake.shared.setActive(isFullScreen && settings.keepAwakeFullScreen)
    }
    /// Height of the camera notch (MacBook Pro) when the visuals are full screen on that display:
    /// the toolbar sits below it so nothing hides behind the notch.
    @Published private(set) var topSafeInset: CGFloat = 0
    /// The toolbar lives in its own window (so it can stay on the main screen while the visuals
    /// play full screen on another display).
    @Published private(set) var controlsDetached = false

    // Recording
    private(set) var recorder: Recorder?
    @Published private(set) var isRecording = false
    private var isFinishingRecording = false
    @Published private(set) var recordingElapsed: TimeInterval = 0
    @Published var recordMessage: String?
    @Published private(set) var lastRecordingURL: URL?
    private var recordTimer: Timer?
    private var recordFolderAccess: URL?
    private var cachedRecordFolderBookmark: Data?
    private var cachedRecordFolderURL: URL?
    private let ioQueue = DispatchQueue(label: "Dropocalypse.io", qos: .utility)
    private var saveItemsWork: DispatchWorkItem?
    private var saveCornersWork: DispatchWorkItem?
    private var milkScanToken = 0
    private var controlsWindow: NSWindow?
    private var lastActivity = Date()
    private var hideTimer: Timer?
    static let hideDelay: TimeInterval = 2.5
    static let revealZone: CGFloat = 90          // points from the top edge that reveal the bar
    @Published var currentSceneName = VisualScene.builtIn[0].name

    // MilkDrop presets (Milkdrop.swift): bundled ones, then the user's folder.
    @Published private(set) var milkCatalog = MilkCatalog()
    /// Changes whenever the list is rebuilt, so the renderer loads the current preset again.
    @Published private(set) var milkGeneration = 0
    @Published private(set) var milkFolder: URL?
    @Published private(set) var milkScanning = false
    private var milkFolderAccess: URL?
    /// Nil when presets can be played; otherwise why not.
    let milkEngineError: String? = MilkdropHost.engineAvailable ? nil
        : "The MilkDrop engine (projectM) isn't included in this build."
    @Published var errorMessage: String?
    /// Logos and text items, left to right (top to bottom in portrait). Up to OverlayLayout.maxItems.
    @Published private(set) var items: [OverlayItem] = []
    /// The next image chosen in the file panel replaces this item instead of being added.
    private var pendingReplace: UUID?
    private var imageCache: [UUID: NSImage] = [:]
    /// Animated GIF items (AnimatedLogo.swift); `animChecked` remembers files that aren't one.
    private var animCache: [UUID: AnimatedLogo] = [:]
    private var animChecked: Set<UUID> = []
    /// While the "transparent background" preview is open for an animated item or corner.
    private var animPreview: [UUID: AnimatedLogo] = [:]

    var hasCustomLogo: Bool { !items.isEmpty }
    var canAddItem: Bool { items.count < OverlayLayout.maxItems }

    /// The toolbar's Logo menu label.
    var logoMenuTitle: String {
        switch items.count {
        case 0: return "Add Logo"
        case 1: return items[0].isText ? "Text: \(items[0].name)" : items[0].name
        default: return "Logos (\(items.count))"
        }
    }

    weak var renderer: Renderer? {
        didSet { pushItems(); pushCorners() }
    }

    private var keyMonitor: Any?

    override init() {
        super.init()
        items = Self.loadSavedItems()
        refreshMilkdrop()
        installKeyMonitor()
        startHideTimer()
        updates.presentPanel = { [weak self] in
            guard let self else { return }
            self.noteActivity(reveal: true)
            self.openPopover = "update"
        }
        updates.checkAutomatically(enabled: settings.checkForUpdates)
        _ = phone   // starts the server when Phone remote was left on
        if UserDefaults.standard.bool(forKey: "controlsDetached") {
            DispatchQueue.main.asyncAfter(deadline: .now() + 0.4) { [weak self] in self?.detachControls() }
        }
    }

    deinit {
        hideTimer?.invalidate()
        recordTimer?.invalidate()
        saveItemsWork?.cancel()
        saveCornersWork?.cancel()
        if let keyMonitor { NSEvent.removeMonitor(keyMonitor) }
        recordFolderAccess?.stopAccessingSecurityScopedResource()
        milkFolderAccess?.stopAccessingSecurityScopedResource()
    }

    // MARK: Recording

    /// The real ~/Movies (inside the App Store sandbox, too).
    static var moviesFolder: URL {
        if let pw = getpwuid(getuid()), let home = pw.pointee.pw_dir {
            return URL(fileURLWithPath: String(cString: home)).appendingPathComponent("Movies", isDirectory: true)
        }
        return FileManager.default.urls(for: .moviesDirectory, in: .userDomainMask).first!
    }

    /// The folder recordings are saved to (a folder the user picked, or Movies).
    /// Cached per bookmark so reading `recordFolderName` in SwiftUI doesn't resolve bookmarks every redraw.
    var recordFolder: URL {
        let bm = settings.recordFolderBookmark
        if cachedRecordFolderBookmark == bm, let cached = cachedRecordFolderURL {
            return cached
        }
        cachedRecordFolderBookmark = bm
        if !bm.isEmpty {
            var stale = false
            if let url = try? URL(resolvingBookmarkData: bm, options: [.withSecurityScope],
                                  relativeTo: nil, bookmarkDataIsStale: &stale) {
                if stale, let fresh = try? url.bookmarkData(options: [.withSecurityScope],
                                                            includingResourceValuesForKeys: nil, relativeTo: nil) {
                    settings.recordFolderBookmark = fresh
                    cachedRecordFolderBookmark = fresh
                }
                cachedRecordFolderURL = url
                return url
            }
        }
        cachedRecordFolderURL = Self.moviesFolder
        return Self.moviesFolder
    }

    var recordFolderName: String {
        let url = recordFolder
        return url.path.replacingOccurrences(of: NSHomeDirectory(), with: "~")
    }

    func chooseRecordFolder() {
        let panel = NSOpenPanel()
        panel.title = "Choose where to save recordings"
        panel.canChooseDirectories = true
        panel.canChooseFiles = false
        panel.canCreateDirectories = true
        panel.allowsMultipleSelection = false
        panel.directoryURL = recordFolder
        panel.prompt = "Choose"
        if panel.runModal() == .OK, let url = panel.url,
           let data = try? url.bookmarkData(options: [.withSecurityScope], includingResourceValuesForKeys: nil,
                                             relativeTo: nil) {
            settings.recordFolderBookmark = data
            cachedRecordFolderBookmark = data
            cachedRecordFolderURL = url
            objectWillChange.send()
        }
    }

    func useMoviesFolder() {
        settings.recordFolderBookmark = Data()
        cachedRecordFolderBookmark = Data()
        cachedRecordFolderURL = Self.moviesFolder
        objectWillChange.send()
    }

    func toggleRecording() {
        isRecording ? stopRecording() : startRecording()
    }

    func startRecording() {
        guard !isRecording, !isFinishingRecording else { return }
        guard let device = renderer?.device else { return }
        let folder = recordFolder
        let scoped = folder.startAccessingSecurityScopedResource()
        try? FileManager.default.createDirectory(at: folder, withIntermediateDirectories: true)
        let f = DateFormatter()
        f.dateFormat = "yyyy-MM-dd 'at' HH.mm.ss"
        let url = folder.appendingPathComponent("Dropocalypse \(f.string(from: Date())).mp4")
        let quality = Recorder.Quality(rawValue: settings.recordQuality) ?? .p1080
        let recorder = Recorder()
        do {
            try recorder.start(url: url, quality: quality, portrait: settings.pictureOrientation != 0, device: device)
        } catch {
            if scoped { folder.stopAccessingSecurityScopedResource() }
            Log.recording.error("couldn't start: \(error.localizedDescription, privacy: .public)")
            recordMessage = "Couldn't start recording: \(error.localizedDescription)"
            return
        }
        Log.recording.info("started \(url.lastPathComponent, privacy: .public)")
        recordFolderAccess = scoped ? folder : nil
        self.recorder = recorder
        RecordingAudioTap.shared.attach(recorder)
        isRecording = true
        recordMessage = nil
        recordingElapsed = 0
        recordTimer = Timer.scheduledTimer(withTimeInterval: 0.5, repeats: true) { [weak self] _ in
            guard let self, let r = self.recorder else { return }
            self.recordingElapsed = r.elapsed
        }
    }

    func stopRecording() {
        guard isRecording, let finishedRecorder = recorder else { return }
        let folderAccess = recordFolderAccess
        recordFolderAccess = nil
        RecordingAudioTap.shared.attach(nil)
        recordTimer?.invalidate()
        recordTimer = nil
        isRecording = false
        isFinishingRecording = true
        recordMessage = "Finishing the video…"
        finishedRecorder.stop { [weak self] url, error in
            folderAccess?.stopAccessingSecurityScopedResource()
            guard let self else { return }
            if self.recorder === finishedRecorder { self.recorder = nil }
            self.isFinishingRecording = false
            if let url {
                Log.recording.info("saved \(url.lastPathComponent, privacy: .public)")
                self.lastRecordingURL = url
                self.recordMessage = "Saved \(url.lastPathComponent)"
            } else {
                Log.recording.error("failed: \(error?.localizedDescription ?? "unknown error", privacy: .public)")
                self.recordMessage = "Recording failed: \(error?.localizedDescription ?? "unknown error")"
            }
            let message = self.recordMessage
            DispatchQueue.main.asyncAfter(deadline: .now() + 8) { [weak self] in
                if self?.recordMessage == message { self?.recordMessage = nil }
            }
        }
    }

    func showLastRecording() {
        if let url = lastRecordingURL { NSWorkspace.shared.activateFileViewerSelecting([url]) }
    }

    func openRecordFolder() {
        let folder = recordFolder
        let scoped = folder.startAccessingSecurityScopedResource()
        try? FileManager.default.createDirectory(at: folder, withIntermediateDirectories: true)
        NSWorkspace.shared.open(folder)
        if scoped { folder.stopAccessingSecurityScopedResource() }
    }

    static func timeLabel(_ t: TimeInterval) -> String {
        let s = Int(t)
        return String(format: "%d:%02d", s / 60, s % 60)
    }

    // MARK: Detached controls window

    func toggleControlsDetached() {
        controlsDetached ? attachControls() : detachControls()
    }

    func detachControls() {
        if let w = controlsWindow { w.makeKeyAndOrderFront(nil); return }
        let view = TopToolbar(model: self, settings: settings, capture: capture, updates: updates, vertical: true)
        let window = NSWindow(contentRect: NSRect(x: 0, y: 0, width: 370, height: 800),
                              styleMask: [.titled, .closable, .miniaturizable, .resizable],
                              backing: .buffered, defer: false)
        window.title = "Dropocalypse Controls"
        window.isReleasedWhenClosed = false
        window.contentView = NSHostingView(rootView: view)
        window.contentMinSize = NSSize(width: 350, height: 360)
        window.appearance = NSAppearance(named: .darkAqua)
        window.delegate = self
        // Start on the main screen (the one with the menu bar), near its right edge.
        if !window.setFrameUsingName("DropocalypseControls"), let screen = NSScreen.screens.first {
            let vf = screen.visibleFrame
            let h = min(800, vf.height - 40)
            window.setFrame(NSRect(x: vf.maxX - 370 - 24, y: vf.maxY - h - 24, width: 370, height: h), display: false)
        }
        window.setFrameAutosaveName("DropocalypseControls")
        controlsWindow = window
        openPopover = nil
        withAnimation(.easeOut(duration: 0.18)) {
            controlsDetached = true
            toolbarVisible = false
        }
        UserDefaults.standard.set(true, forKey: "controlsDetached")
        window.makeKeyAndOrderFront(nil)
    }

    func attachControls() {
        guard controlsDetached else { return }
        openPopover = nil
        controlsDetached = false
        UserDefaults.standard.set(false, forKey: "controlsDetached")
        let w = controlsWindow
        controlsWindow = nil
        w?.delegate = nil
        w?.close()
        noteActivity(reveal: true)
    }

    /// Screens the visuals can be shown on, main screen first.
    var screens: [NSScreen] { NSScreen.screens }

    var visualsScreen: NSScreen? { targetWindow?.screen }

    func screenName(_ screen: NSScreen) -> String {
        let size = "\(Int(screen.frame.width)) × \(Int(screen.frame.height))"
        let main = screen == NSScreen.screens.first ? " · main" : ""
        return "\(screen.localizedName) (\(size))\(main)"
    }

    /// Moves the visuals to a screen and makes them full screen there.
    func showVisuals(on screen: NSScreen) {
        guard let window = targetWindow else { return }
        if isFullScreen { exitFullScreen() }
        let vf = screen.visibleFrame
        let size = NSSize(width: min(window.frame.width, vf.width), height: min(window.frame.height, vf.height))
        window.setFrame(NSRect(x: vf.midX - size.width / 2, y: vf.midY - size.height / 2,
                               width: size.width, height: size.height), display: true)
        enterFullScreen()
    }

    // MARK: Toolbar auto-hide

    /// Call on any user activity. `nearTop` reveals the toolbar; other activity only keeps it alive.
    func noteActivity(reveal: Bool) {
        lastActivity = Date()
        if reveal && !toolbarVisible && !controlsDetached {
            withAnimation(.easeOut(duration: 0.18)) { toolbarVisible = true }
        }
    }

    func pointerMoved(toY y: CGFloat) {
        noteActivity(reveal: y < Self.revealZone + topSafeInset)
    }

    func toggleToolbar() {
        guard !controlsDetached else { controlsWindow?.makeKeyAndOrderFront(nil); return }
        lastActivity = Date()
        withAnimation(.easeOut(duration: 0.18)) { toolbarVisible.toggle() }
    }

    private func startHideTimer() {
        hideTimer = Timer.scheduledTimer(withTimeInterval: 0.25, repeats: true) { [weak self] _ in
            guard let self else { return }
            let pinned = self.openPopover != nil || self.pointerOverToolbar
            if pinned { self.lastActivity = Date(); return }
            if self.toolbarVisible, Date().timeIntervalSince(self.lastActivity) > Self.hideDelay {
                withAnimation(.easeIn(duration: 0.3)) { self.toolbarVisible = false }
                NSCursor.setHiddenUntilMouseMoves(true)
            }
        }
    }

    // MARK: Full screen
    //
    // macOS's built-in full screen keeps a black band under the camera notch on newer MacBooks and
    // can leave the menu-bar strip unused. Instead we turn the window itself into a frameless window
    // the exact size of its screen and hide the menu bar and Dock, so the visuals cover every pixel.

    private weak var window: NSWindow?
    private var savedFrame: NSRect?
    private var savedStyle: NSWindow.StyleMask = []
    private var savedMinSize = NSSize(width: 640, height: 400)
    private var savedMaxSize = NSSize(width: CGFloat.greatestFiniteMagnitude, height: CGFloat.greatestFiniteMagnitude)
    private var savedMovable = true
    private let zoomTarget = ButtonTarget()

    /// Called once the Metal view is inside its window.
    func attachWindow(_ window: NSWindow?) {
        guard let window, self.window !== window else { return }
        self.window = window
        // Route every full-screen path (green button, F key, toolbar, menu) through our own mode.
        window.collectionBehavior.remove(.fullScreenPrimary)
        window.collectionBehavior.insert(.fullScreenNone)
        hookZoomButton()
    }

    private func hookZoomButton() {
        zoomTarget.action = { [weak self] in self?.toggleFullScreen() }
        if let zoom = window?.standardWindowButton(.zoomButton) {
            zoom.target = zoomTarget
            zoom.action = #selector(ButtonTarget.fire)
        }
    }

    private var targetWindow: NSWindow? {
        window ?? NSApp.windows.first { $0.isVisible && $0.canBecomeMain && $0 !== controlsWindow }
    }

    func toggleFullScreen() {
        isFullScreen ? exitFullScreen() : enterFullScreen()
    }

    func enterFullScreen() {
        guard !isFullScreen, let window = targetWindow else { return }
        if window.styleMask.contains(.fullScreen) { window.toggleFullScreen(nil) } // leave any system full screen first
        guard let screen = window.screen ?? NSScreen.main else { return }
        savedFrame = window.frame
        savedStyle = window.styleMask
        savedMinSize = window.contentMinSize
        savedMaxSize = window.contentMaxSize
        savedMovable = window.isMovable

        // Hide the menu bar and Dock only when the visuals cover the screen they live on; on a
        // second display they stay available for the controls window.
        let isMainScreen = screen == NSScreen.screens.first
        NSApp.presentationOptions = isMainScreen ? [.hideDock, .hideMenuBar] : []
        // .resizable (without .titled) keeps the window able to take keyboard focus.
        window.styleMask = [.resizable, .fullSizeContentView]
        window.isMovable = false
        window.contentMinSize = screen.frame.size
        window.contentMaxSize = screen.frame.size
        window.setFrame(screen.frame, display: true)
        window.makeKeyAndOrderFront(nil)
        isFullScreen = true
        topSafeInset = Self.notchHeight(of: screen)
        NotificationCenter.default.addObserver(self, selector: #selector(screensChanged),
                                               name: NSApplication.didChangeScreenParametersNotification, object: nil)
    }

    func exitFullScreen() {
        guard isFullScreen, let window = targetWindow else { return }
        NotificationCenter.default.removeObserver(self, name: NSApplication.didChangeScreenParametersNotification, object: nil)
        isFullScreen = false
        topSafeInset = 0
        window.styleMask = savedStyle
        window.contentMinSize = savedMinSize
        window.contentMaxSize = savedMaxSize
        window.isMovable = savedMovable
        if let frame = savedFrame { window.setFrame(frame, display: true) }
        NSApp.presentationOptions = []
        window.makeKeyAndOrderFront(nil)
        hookZoomButton()   // the title-bar buttons are rebuilt when the frame comes back
    }

    /// Resolution changed or a display was plugged in or out: re-fit to the screen we're on.
    @objc private func screensChanged() {
        guard isFullScreen, let window = targetWindow, let screen = window.screen ?? NSScreen.main else { return }
        window.contentMinSize = screen.frame.size
        window.contentMaxSize = screen.frame.size
        window.setFrame(screen.frame, display: true)
        topSafeInset = Self.notchHeight(of: screen)
    }

    static func notchHeight(of screen: NSScreen) -> CGFloat {
        if #available(macOS 12.0, *) { return screen.safeAreaInsets.top }
        return 0
    }

    func startAudio() {
        capture.start(deviceUID: settings.inputDeviceUID.isEmpty ? nil : settings.inputDeviceUID)
    }

    func reportError(_ message: String) {
        DispatchQueue.main.async { [weak self] in self?.errorMessage = message }
    }

    // MARK: Scenes

    func nextScene(_ delta: Int = 1) {
        let n = VisualScene.all.count
        settings.sceneIndex = ((settings.sceneIndex + delta) % n + n) % n
    }

    // MARK: MilkDrop presets

    /// Looks through the bundled presets and the user's folder (in the background) and rebuilds
    /// the MilkDrop part of the style list.
    func refreshMilkdrop() {
        guard milkEngineError == nil else { return }
        milkScanToken += 1
        let token = milkScanToken
        let prevAccess = milkFolderAccess
        milkFolderAccess = nil
        var folder: URL?
        if !settings.milkFolderBookmark.isEmpty {
            var stale = false
            if let url = try? URL(resolvingBookmarkData: settings.milkFolderBookmark, options: [.withSecurityScope],
                                  relativeTo: nil, bookmarkDataIsStale: &stale) {
                // Kept open: presets are read whenever one is shown.
                if url.startAccessingSecurityScopedResource() { milkFolderAccess = url }
                folder = url
            }
        }
        milkFolder = folder
        milkScanning = true
        DispatchQueue.global(qos: .userInitiated).async { [weak self] in
            let catalog = MilkCatalog.scan(bundled: MilkCatalog.bundledFolder, user: folder)
            DispatchQueue.main.async {
                prevAccess?.stopAccessingSecurityScopedResource()
                guard let self, self.milkScanToken == token else { return }
                self.milkCatalog = catalog
                VisualScene.setMilkdrop(names: catalog.presets.map(\.name))
                self.settings.userPresetStart = catalog.userCount > 0
                    ? VisualScene.builtInCount + catalog.bundledCount : nil
                self.milkGeneration += 1
                self.milkScanning = false
            }
        }
    }

    func chooseMilkFolder() {
        let panel = NSOpenPanel()
        panel.title = "Choose the folder with your MilkDrop presets (.milk files)"
        panel.message = "Subfolders are searched too. A \"Textures\" folder next to the presets is used as well."
        panel.canChooseDirectories = true
        panel.canChooseFiles = false
        panel.allowsMultipleSelection = false
        panel.directoryURL = milkFolder
        panel.prompt = "Use Folder"
        if panel.runModal() == .OK, let url = panel.url,
           let data = try? url.bookmarkData(options: [.withSecurityScope], includingResourceValuesForKeys: nil,
                                             relativeTo: nil) {
            settings.milkFolderBookmark = data
            refreshMilkdrop()
        }
    }

    func removeMilkFolder() {
        settings.milkFolderBookmark = Data()
        if settings.sceneIndex >= VisualScene.builtInCount + milkCatalog.bundledCount { settings.sceneIndex = 0 }
        refreshMilkdrop()
    }

    func openMilkFolder() {
        if let milkFolder { NSWorkspace.shared.open(milkFolder) }
    }

    // MARK: Logo

    static let supportDirectory: URL = {
        let base = FileManager.default.urls(for: .applicationSupportDirectory, in: .userDomainMask).first!
        let dir = base.appendingPathComponent("Dropocalypse", isDirectory: true)
        let fm = FileManager.default
        if !fm.fileExists(atPath: dir.path) {
            // Carry over a logo saved by the app's earlier name ("Logo Visualizer").
            let old = base.appendingPathComponent("LogoVisualizer", isDirectory: true)
            if fm.fileExists(atPath: old.path) { try? fm.copyItem(at: old, to: dir) }
        }
        try? fm.createDirectory(at: dir, withIntermediateDirectories: true)
        return dir
    }()

    static var savedLogoURL: URL { supportDirectory.appendingPathComponent("logo.png") }
    static var itemsURL: URL { supportDirectory.appendingPathComponent("items.json") }

    private static func isSafeSupportFile(_ name: String) -> Bool {
        !name.isEmpty && name != "." && name != ".." && URL(fileURLWithPath: name).lastPathComponent == name
    }

    /// Saved items. The first time 1.3 runs, a logo saved by an earlier version becomes item 1.
    private static func loadSavedItems() -> [OverlayItem] {
        let fm = FileManager.default
        if let data = try? Data(contentsOf: itemsURL),
           let saved = try? JSONDecoder().decode([OverlayItem].self, from: data) {
            return Array(saved.filter { item in
                item.isText ? !OverlayLayout.cleanText(item.text).isEmpty
                            : (isSafeSupportFile(item.file) && fm.fileExists(atPath: supportDirectory.appendingPathComponent(item.file).path))
            }.prefix(OverlayLayout.maxItems))
        }
        if fm.fileExists(atPath: savedLogoURL.path) {
            let name = UserDefaults.standard.string(forKey: "logoName") ?? "Your logo"
            return [OverlayItem(image: "logo.png", name: name)]
        }
        return []
    }

    private func saveItems() {
        let snapshot = items
        saveItemsWork?.cancel()
        let work = DispatchWorkItem {
            if let data = try? JSONEncoder().encode(snapshot) {
                try? data.write(to: Self.itemsURL, options: .atomic)
            }
        }
        saveItemsWork = work
        ioQueue.asyncAfter(deadline: .now() + 0.15, execute: work)
    }

    private func image(for item: OverlayItem) -> NSImage? {
        if let cached = imageCache[item.id] { return cached }
        let image = NSImage(contentsOf: Self.supportDirectory.appendingPathComponent(item.file))
        imageCache[item.id] = image
        return image
    }

    /// The animation of a GIF item with two or more frames (nil for everything else).
    private func anim(for item: OverlayItem) -> AnimatedLogo? {
        if let preview = animPreview[item.id] { return preview }
        if let cached = animCache[item.id] { return cached }
        guard !item.isText, !animChecked.contains(item.id), item.file.lowercased().hasSuffix(".gif"),
              Self.isSafeSupportFile(item.file) else { return nil }
        animChecked.insert(item.id)
        let anim = AnimatedLogo(url: Self.supportDirectory.appendingPathComponent(item.file))
        animCache[item.id] = anim
        return anim
    }

    /// Sends the current items to the renderer and saves them.
    private func pushItems() {
        let sources: [Renderer.ItemSource] = items.compactMap { (item: OverlayItem) -> Renderer.ItemSource? in
            if item.isText {
                return Renderer.ItemSource.text(OverlayLayout.cleanText(item.text), font: item.font, color: item.color)
            }
            if let anim = self.anim(for: item) {
                return Renderer.ItemSource.animated(key: self.imageKeyOverride[item.id] ?? item.file, anim)
            }
            guard let picture = self.image(for: item) else { return nil }
            return Renderer.ItemSource.image(key: self.imageKeyOverride[item.id] ?? item.file, picture)
        }
        renderer?.setItems(sources)
        pushScales()
        saveItems()
    }

    /// Each shown item's own Size, in the same order as the renderer's items.
    private func pushScales() {
        renderer?.itemScales = items.compactMap { item -> Float? in
            item.isText || image(for: item) != nil ? OverlayLayout.clampItemScale(Float(item.scale)) : nil
        }
    }

    /// An item's own Size slider (and the phone remote's).
    func setScale(_ id: UUID, _ scale: Double) {
        guard let i = items.firstIndex(where: { $0.id == id }) else { return }
        let clamped = Double(OverlayLayout.clampItemScale(Float(scale)))
        guard items[i].scale != clamped else { return }
        items[i].scale = clamped
        pushScales()
        saveItems()
    }

    /// Adds a logo (or, after Replace…, swaps one). L, ⌘O and the Logo menu all come here.
    func chooseLogo() {
        guard canAddItem || pendingReplace != nil else {
            errorMessage = "That's the most: \(OverlayLayout.maxItems) logos or text items at once. Remove one to add another."
            return
        }
        let panel = NSOpenPanel()
        panel.title = pendingReplace == nil ? "Add a logo" : "Choose a logo to replace this one"
        panel.message = "PNG with a transparent background works best."
        panel.allowedContentTypes = [.png, .jpeg, .tiff, .heic, .gif, .bmp, .pdf, .svg, .image]
        panel.allowsMultipleSelection = pendingReplace == nil
        panel.canChooseDirectories = false
        if panel.runModal() == .OK {
            for url in panel.urls { loadLogo(from: url) }
        }
        pendingReplace = nil
    }

    func replaceItem(_ id: UUID) {
        pendingReplace = id
        chooseLogo()
    }

    func loadLogo(from url: URL) {
        if let data = try? Data(contentsOf: url), AnimatedLogo.isGIF(data) {
            do {
                setAnimatedLogo(data: data, anim: try AnimatedLogo(data: data), name: url.lastPathComponent)
                return
            } catch AnimatedLogo.LoadError.tooLarge(let message) {
                errorMessage = message
                return
            } catch {}   // a GIF with one frame: a still picture
        }
        guard let image = NSImage(contentsOf: url) else {
            errorMessage = "Couldn't open \(url.lastPathComponent) as an image."
            return
        }
        setLogo(image, name: url.lastPathComponent)
    }

    /// Adds an animated GIF as a new item (or replaces the one picked with Replace…). The GIF
    /// itself is copied, so it keeps animating after a restart.
    func setAnimatedLogo(data: Data, anim: AnimatedLogo, name: String?) {
        let file = "logo-\(UUID().uuidString).gif"
        guard (try? data.write(to: Self.supportDirectory.appendingPathComponent(file))) != nil else {
            errorMessage = "Couldn't save a copy of that GIF."
            return
        }
        let item = OverlayItem(image: file, name: name ?? "Animated logo")
        let first = anim.firstImage
        imageCache[item.id] = first
        animCache[item.id] = anim
        if let target = pendingReplace ?? (canAddItem ? nil : items.last?.id),
           let index = items.firstIndex(where: { $0.id == target }) {
            forgetItem(items[index].id)
            deleteFile(of: items[index])
            items[index] = item
            pendingReplace = nil
        } else {
            items.append(item)
        }
        settings.showLogo = true
        errorMessage = nil
        pushItems()
        if let first { offerClearBackground(for: item.id, image: first) }
    }

    /// Drops everything cached for an item that's going away.
    private func forgetItem(_ id: UUID) {
        imageCache[id] = nil
        animCache[id] = nil
        animChecked.remove(id)
        animPreview[id] = nil
    }

    /// Adds an image as a new item (or replaces the one picked with Replace…). When all slots
    /// are full, a new image replaces the last one.
    func setLogo(_ image: NSImage, name: String?, askBackground: Bool = true) {
        // Save a PNG copy so the logo is still there next launch.
        let file = "logo-\(UUID().uuidString).png"
        guard let tiff = image.tiffRepresentation,
              let rep = NSBitmapImageRep(data: tiff),
              let png = rep.representation(using: .png, properties: [:]),
              (try? png.write(to: Self.supportDirectory.appendingPathComponent(file))) != nil else {
            errorMessage = "Couldn't save a copy of that image."
            return
        }
        let item = OverlayItem(image: file, name: name ?? "Logo")
        imageCache[item.id] = image
        if let target = pendingReplace ?? (canAddItem ? nil : items.last?.id),
           let index = items.firstIndex(where: { $0.id == target }) {
            forgetItem(items[index].id)
            deleteFile(of: items[index])
            items[index] = item
            pendingReplace = nil
        } else {
            items.append(item)
        }
        settings.showLogo = true
        errorMessage = nil
        pushItems()
        if askBackground { offerClearBackground(for: item.id, image: image) }
    }

    // MARK: Corner logos (still pictures in the corners: a venue, sponsors)

    struct CornerLogo: Codable, Equatable {
        var on = false
        var file = ""    // a PNG copy in the support folder; empty: no picture yet
        var name = ""
        var size = Double(OverlayLayout.cornerSizeDefault)
    }
    /// Top left, top right, bottom left, bottom right.
    @Published private(set) var corners: [CornerLogo] = VisualizerModel.loadCorners()
    /// The "Corner logos" checkbox: shows the corner logos and their settings.
    @Published var cornersEnabled: Bool = UserDefaults.standard.bool(forKey: "cornersEnabled") {
        didSet {
            UserDefaults.standard.set(cornersEnabled, forKey: "cornersEnabled")
            pushCorners()
        }
    }
    private var cornerImages: [NSImage?] = Array(repeating: nil, count: OverlayLayout.cornerCount)
    /// Animated GIF corners (nil: a still picture, or not loaded yet; see cornerAnim).
    private var cornerAnims: [AnimatedLogo?] = Array(repeating: nil, count: OverlayLayout.cornerCount)
    private var cornerAnimChecked: [String] = Array(repeating: "", count: OverlayLayout.cornerCount)
    private var cornerAnimPreview: [AnimatedLogo?] = Array(repeating: nil, count: OverlayLayout.cornerCount)
    private var cornerKeyOverride: [String?] = Array(repeating: nil, count: OverlayLayout.cornerCount)

    static var cornersURL: URL { supportDirectory.appendingPathComponent("corners.json") }

    private static func loadCorners() -> [CornerLogo] {
        var list = Array(repeating: CornerLogo(), count: OverlayLayout.cornerCount)
        if let data = try? Data(contentsOf: cornersURL),
           let saved = try? JSONDecoder().decode([CornerLogo].self, from: data) {
            for (c, corner) in saved.prefix(OverlayLayout.cornerCount).enumerated() {
                var kept = corner
                kept.size = Double(OverlayLayout.clampCornerSize(Float(kept.size)))
                if !kept.file.isEmpty,
                   !FileManager.default.fileExists(atPath: supportDirectory.appendingPathComponent(kept.file).path) {
                    kept = CornerLogo()   // its picture has gone missing
                }
                list[c] = kept
            }
        }
        return list
    }

    private func saveCorners() {
        let snapshot = corners
        saveCornersWork?.cancel()
        let work = DispatchWorkItem {
            if let data = try? JSONEncoder().encode(snapshot) {
                try? data.write(to: Self.cornersURL, options: .atomic)
            }
        }
        saveCornersWork = work
        ioQueue.asyncAfter(deadline: .now() + 0.15, execute: work)
    }

    private func cornerImage(_ c: Int) -> NSImage? {
        guard Self.isSafeSupportFile(corners[c].file) else { return nil }
        if cornerImages[c] == nil {
            cornerImages[c] = NSImage(contentsOf: Self.supportDirectory.appendingPathComponent(corners[c].file))
        }
        return cornerImages[c]
    }

    private func cornerAnim(_ c: Int) -> AnimatedLogo? {
        if let preview = cornerAnimPreview[c] { return preview }
        let file = corners[c].file
        if cornerAnimChecked[c] != file {
            cornerAnimChecked[c] = file
            cornerAnims[c] = file.lowercased().hasSuffix(".gif") && Self.isSafeSupportFile(file)
                ? AnimatedLogo(url: Self.supportDirectory.appendingPathComponent(file)) : nil
        }
        return cornerAnims[c]
    }

    private func pushCorners() {
        guard let renderer else { return }
        for c in 0..<OverlayLayout.cornerCount {
            let image = cornerImage(c)
            renderer.setCorner(c, image: image, key: corners[c].file + (cornerKeyOverride[c] ?? ""), anim: cornerAnim(c))
            renderer.cornerOn[c] = cornersEnabled && corners[c].on && image != nil
            renderer.cornerSizes[c] = OverlayLayout.clampCornerSize(Float(corners[c].size))
        }
    }

    private func deleteCornerFile(_ file: String) {
        guard Self.isSafeSupportFile(file) else { return }
        try? FileManager.default.removeItem(at: Self.supportDirectory.appendingPathComponent(file))
    }

    /// Saves a PNG copy in the support folder; returns its file name.
    private static func savePNG(_ image: NSImage, prefix: String) -> String? {
        let file = "\(prefix)-\(UUID().uuidString).png"
        guard let tiff = image.tiffRepresentation, let rep = NSBitmapImageRep(data: tiff),
              let png = rep.representation(using: .png, properties: [:]),
              (try? png.write(to: supportDirectory.appendingPathComponent(file))) != nil else { return nil }
        return file
    }

    /// The switch next to a corner: turning on a corner with no picture asks for one first.
    func setCornerOn(_ c: Int, _ on: Bool) {
        guard corners.indices.contains(c) else { return }
        if on && corners[c].file.isEmpty { chooseCornerLogo(c); return }
        corners[c].on = on
        saveCorners()
        pushCorners()
    }

    func setCornerSize(_ c: Int, _ size: Double) {
        guard corners.indices.contains(c) else { return }
        let clamped = Double(OverlayLayout.clampCornerSize(Float(size)))
        guard corners[c].size != clamped else { return }
        corners[c].size = clamped
        saveCorners()
        pushCorners()
    }

    func chooseCornerLogo(_ c: Int) {
        let panel = NSOpenPanel()
        panel.title = "Choose the \(OverlayLayout.cornerNames[c].lowercased()) corner logo"
        panel.message = "A still picture, like a venue logo. PNG with a transparent background works best."
        panel.allowedContentTypes = [.png, .jpeg, .tiff, .heic, .gif, .bmp, .pdf, .svg, .image]
        panel.allowsMultipleSelection = false
        panel.canChooseDirectories = false
        if panel.runModal() == .OK, let url = panel.url { setCornerLogo(c, from: url) }
    }

    func setCornerLogo(_ c: Int, from url: URL) {
        guard corners.indices.contains(c) else { return }
        if let data = try? Data(contentsOf: url), AnimatedLogo.isGIF(data) {
            let anim: AnimatedLogo?
            do { anim = try AnimatedLogo(data: data) } catch AnimatedLogo.LoadError.tooLarge(let message) {
                errorMessage = message
                return
            } catch { anim = nil }   // a GIF with one frame: a still picture
            if let anim, let first = anim.firstImage {
                let file = "corner-\(c)-\(UUID().uuidString).gif"
                guard (try? data.write(to: Self.supportDirectory.appendingPathComponent(file))) != nil else {
                    errorMessage = "Couldn't save a copy of that GIF."
                    return
                }
                deleteCornerFile(corners[c].file)
                corners[c] = CornerLogo(on: true, file: file, name: url.lastPathComponent, size: corners[c].size)
                cornerImages[c] = first
                cornerAnims[c] = anim
                cornerAnimChecked[c] = file
                cornerAnimPreview[c] = nil
                cornerKeyOverride[c] = nil
                errorMessage = nil
                saveCorners()
                pushCorners()
                if let (rgba, w, h) = Self.rgbaPixels(of: first), logo_has_transparency(rgba, Int32(w), Int32(h)) == 0 {
                    backgroundPrompt = BackgroundPrompt(itemID: UUID(), corner: c, original: first, rgba: rgba, width: w, height: h)
                }
                return
            }
        }
        guard let image = NSImage(contentsOf: url) else {
            errorMessage = "Couldn't open \(url.lastPathComponent) as an image."
            return
        }
        guard let file = Self.savePNG(image, prefix: "corner-\(c)") else {
            errorMessage = "Couldn't save a copy of that image."
            return
        }
        deleteCornerFile(corners[c].file)
        corners[c] = CornerLogo(on: true, file: file, name: url.lastPathComponent, size: corners[c].size)
        cornerImages[c] = image
        cornerKeyOverride[c] = nil
        errorMessage = nil
        saveCorners()
        pushCorners()
        if let (rgba, w, h) = Self.rgbaPixels(of: image), logo_has_transparency(rgba, Int32(w), Int32(h)) == 0 {
            backgroundPrompt = BackgroundPrompt(itemID: UUID(), corner: c, original: image, rgba: rgba,
                                                width: w, height: h)
        }
    }

    func removeCornerLogo(_ c: Int) {
        guard corners.indices.contains(c) else { return }
        if backgroundPrompt?.corner == c { backgroundPrompt = nil }
        deleteCornerFile(corners[c].file)
        corners[c] = CornerLogo(size: corners[c].size)
        cornerImages[c] = nil
        cornerAnims[c] = nil
        cornerAnimChecked[c] = ""
        cornerAnimPreview[c] = nil
        cornerKeyOverride[c] = nil
        saveCorners()
        pushCorners()
    }

    /// "Remove background…" next to a corner logo: straight to the preview.
    func clearCornerBackground(_ c: Int) {
        guard corners.indices.contains(c), let image = cornerImage(c),
              let (rgba, w, h) = Self.rgbaPixels(of: image) else { return }
        backgroundPrompt = BackgroundPrompt(itemID: UUID(), corner: c, original: image, rgba: rgba, width: w, height: h)
        previewClearBackground(holes: false)
    }

    // MARK: Transparent background (shared/remote/logo_background.cpp does the work)

    /// "Make the background transparent?" for a picture with a solid background. While it's
    /// open the item shows the result live on the visuals.
    struct BackgroundPrompt {
        let itemID: UUID
        var corner: Int? = nil   // set when it's for a corner logo instead of an item
        let original: NSImage
        let rgba: [UInt8]       // straight RGBA, as the remover wants it
        let width: Int
        let height: Int
        var previewing = false
        var holes = false
        var clear: NSImage?
    }
    @Published private(set) var backgroundPrompt: BackgroundPrompt?
    /// While previewing, the renderer gets a different key so it takes the new picture.
    private var imageKeyOverride: [UUID: String] = [:]

    private func offerClearBackground(for id: UUID, image: NSImage) {
        guard let (rgba, w, h) = Self.rgbaPixels(of: image),
              logo_has_transparency(rgba, Int32(w), Int32(h)) == 0 else { return }
        backgroundPrompt = BackgroundPrompt(itemID: id, original: image, rgba: rgba, width: w, height: h)
    }

    /// Yes: show the transparent version (again, after the "enclosed areas" switch changes).
    func previewClearBackground(holes: Bool) {
        guard var prompt = backgroundPrompt else { return }
        let item = items.first(where: { $0.id == prompt.itemID })
        if prompt.corner == nil && item == nil {
            backgroundPrompt = nil
            return
        }
        var out = [UInt8](repeating: 0, count: prompt.rgba.count)
        logo_remove_background(prompt.rgba, &out, Int32(prompt.width), Int32(prompt.height), holes ? 1 : 0)
        guard let clear = Self.image(fromRGBA: out, width: prompt.width, height: prompt.height) else { return }
        prompt.previewing = true
        prompt.holes = holes
        prompt.clear = clear
        backgroundPrompt = prompt
        // Animated GIFs: every frame loses the same background color (AnimatedLogo.swift).
        let mode = holes ? 2 : 1
        if let c = prompt.corner, cornerAnim(c) != nil || cornerAnimPreview[c] != nil {
            cornerAnimPreview[c] = AnimatedLogo(url: Self.supportDirectory.appendingPathComponent(corners[c].file), clearMode: mode)
            cornerKeyOverride[c] = "#clear\(mode)"
            pushCorners()
            return
        }
        if prompt.corner == nil, let item, anim(for: item) != nil {
            animPreview[item.id] = AnimatedLogo(url: Self.supportDirectory.appendingPathComponent(item.file), clearMode: mode)
            imageKeyOverride[item.id] = item.file + "#clear\(mode)"
            pushItems()
            return
        }
        if let c = prompt.corner {
            cornerImages[c] = clear
            cornerKeyOverride[c] = "#clear\(holes ? 2 : 1)"
            pushCorners()
            return
        }
        guard let item else { return }
        imageCache[item.id] = clear
        imageKeyOverride[item.id] = item.file + "#clear\(holes ? 2 : 1)"
        pushItems()
    }

    /// Use it (saved as a PNG, so it stays after a restart) or go back to the original.
    func finishClearBackground(keep: Bool) {
        guard let prompt = backgroundPrompt else { return }
        backgroundPrompt = nil
        if finishAnimatedClearBackground(prompt, keep: keep) { return }
        if let c = prompt.corner {
            cornerKeyOverride[c] = nil
            if keep, let clear = prompt.clear, let file = Self.savePNG(clear, prefix: "corner-\(c)") {
                deleteCornerFile(corners[c].file)
                corners[c].file = file
                cornerImages[c] = clear
            } else {
                cornerImages[c] = prompt.original
            }
            saveCorners()
            pushCorners()
            return
        }
        imageKeyOverride[prompt.itemID] = nil
        guard let index = items.firstIndex(where: { $0.id == prompt.itemID }) else { return }
        if keep, let clear = prompt.clear, let tiff = clear.tiffRepresentation,
           let rep = NSBitmapImageRep(data: tiff), let png = rep.representation(using: .png, properties: [:]) {
            let file = "logo-\(UUID().uuidString).png"
            if (try? png.write(to: Self.supportDirectory.appendingPathComponent(file))) != nil {
                deleteFile(of: items[index])
                items[index].file = file
                imageCache[prompt.itemID] = clear
            }
        } else {
            imageCache[prompt.itemID] = prompt.original
        }
        pushItems()
    }

    /// "Use it" / "Use the original" for an animated GIF: keeps a copy of the original GIF named
    /// ".clear1.gif" or ".clear2.gif" (cleared again each time it loads). False when it's not one.
    private func finishAnimatedClearBackground(_ prompt: BackgroundPrompt, keep: Bool) -> Bool {
        let dir = Self.supportDirectory
        func keepCopy(of file: String) -> String? {
            let dest = AnimatedLogo.clearName(file, holes: prompt.holes)
            guard dest != file else { return dest }
            do {
                try? FileManager.default.removeItem(at: dir.appendingPathComponent(dest))
                try FileManager.default.copyItem(at: dir.appendingPathComponent(file), to: dir.appendingPathComponent(dest))
                return dest
            } catch { return nil }
        }
        if let c = prompt.corner {
            guard let preview = cornerAnimPreview[c] else { return false }
            cornerAnimPreview[c] = nil
            cornerKeyOverride[c] = nil
            if keep, let dest = keepCopy(of: corners[c].file) {
                if dest != corners[c].file { deleteCornerFile(corners[c].file) }
                corners[c].file = dest
                cornerAnims[c] = preview
                cornerAnimChecked[c] = dest
                saveCorners()
            }
            pushCorners()
            return true
        }
        guard let preview = animPreview[prompt.itemID] else { return false }
        animPreview[prompt.itemID] = nil
        imageKeyOverride[prompt.itemID] = nil
        if keep, let index = items.firstIndex(where: { $0.id == prompt.itemID }), let dest = keepCopy(of: items[index].file) {
            if dest != items[index].file { deleteFile(of: items[index]) }
            items[index].file = dest
            animCache[prompt.itemID] = preview
        }
        pushItems()
        return true
    }

    /// The picture as straight RGBA bytes (at most 2048 pixels on the long side).
    private static func rgbaPixels(of image: NSImage) -> ([UInt8], Int, Int)? {
        var rect = CGRect(origin: .zero, size: image.size)
        guard let cg = image.cgImage(forProposedRect: &rect, context: nil, hints: nil) else { return nil }
        let scale = min(1, 2048 / Double(max(cg.width, cg.height)))
        let w = max(1, Int(Double(cg.width) * scale)), h = max(1, Int(Double(cg.height) * scale))
        var px = [UInt8](repeating: 0, count: w * h * 4)
        let ok = px.withUnsafeMutableBytes { buf -> Bool in
            guard let ctx = CGContext(data: buf.baseAddress, width: w, height: h, bitsPerComponent: 8, bytesPerRow: w * 4,
                                      space: CGColorSpace(name: CGColorSpace.sRGB)!,
                                      bitmapInfo: CGImageAlphaInfo.premultipliedLast.rawValue) else { return false }
            ctx.interpolationQuality = .high
            ctx.draw(cg, in: CGRect(x: 0, y: 0, width: w, height: h))
            return true
        }
        guard ok else { return nil }
        for p in stride(from: 0, to: px.count, by: 4) {   // un-premultiply
            let a = Int(px[p + 3])
            if a > 0 && a < 255 {
                for c in 0..<3 { px[p + c] = UInt8(min(255, (Int(px[p + c]) * 255 + a / 2) / a)) }
            }
        }
        return (px, w, h)
    }

    private static func image(fromRGBA px: [UInt8], width: Int, height: Int) -> NSImage? {
        guard let provider = CGDataProvider(data: Data(px) as CFData),
              let cg = CGImage(width: width, height: height, bitsPerComponent: 8, bitsPerPixel: 32, bytesPerRow: width * 4,
                               space: CGColorSpace(name: CGColorSpace.sRGB)!,
                               bitmapInfo: CGBitmapInfo(rawValue: CGImageAlphaInfo.last.rawValue),
                               provider: provider, decode: nil, shouldInterpolate: true, intent: .defaultIntent)
        else { return nil }
        return NSImage(cgImage: cg, size: NSSize(width: width, height: height))
    }

    /// Decodes an untrusted image safely capped at 2048 px on the long side (prevents PNG bomb OOM).
    private static func decodeBoundedImage(_ data: Data, maxPixelSize: Int = 2048) -> NSImage? {
        guard let src = CGImageSourceCreateWithData(data as CFData, nil) else { return nil }
        let opts: [CFString: Any] = [
            kCGImageSourceCreateThumbnailFromImageAlways: true,
            kCGImageSourceCreateThumbnailWithTransform: true,
            kCGImageSourceThumbnailMaxPixelSize: maxPixelSize,
            kCGImageSourceShouldCacheImmediately: true,
        ]
        if let cg = CGImageSourceCreateThumbnailAtIndex(src, 0, opts as CFDictionary) {
            return NSImage(cgImage: cg, size: NSSize(width: cg.width, height: cg.height))
        }
        return nil
    }

    /// A picture sent from the phone remote: added like a dropped file, or swapped into item
    /// `index` (the phone's Replace… button). Returns what went wrong, or nil.
    func addPhoneLogo(_ data: Data, name: String, replacing index: Int?) -> String? {
        guard let image = Self.decodeBoundedImage(data) else {
            return "Couldn't open that picture. Try a PNG or JPG."
        }
        if let index, items.indices.contains(index) {
            pendingReplace = items[index].id
        } else if !canAddItem {
            return "That's the most: \(OverlayLayout.maxItems) at once. Remove one to add another."
        }
        errorMessage = nil
        setLogo(image, name: name, askBackground: false)   // the phone already offered to clear it
        pendingReplace = nil
        return errorMessage
    }

    func addTextItem() {
        guard canAddItem else { return }
        items.append(OverlayItem(text: "YOUR TEXT", font: 1, color: 0))
        settings.showLogo = true
        errorMessage = nil
        pushItems()
        // The words are typed in the Logo panel.
        if !controlsDetached { openLogoPanel() }
    }

    func setText(_ id: UUID, _ text: String) {
        guard let i = items.firstIndex(where: { $0.id == id }) else { return }
        items[i].text = String(text.prefix(120))
        let clean = OverlayLayout.cleanText(text)
        if !clean.isEmpty {   // keep showing the last text until something is typed
            items[i].name = clean
            pushItems()
        }
    }

    func setFont(_ id: UUID, _ font: Int) {
        guard let i = items.firstIndex(where: { $0.id == id }) else { return }
        items[i].font = font
        pushItems()
    }

    func setColor(_ id: UUID, _ color: Int) {
        guard let i = items.firstIndex(where: { $0.id == id }) else { return }
        items[i].color = color
        pushItems()
    }

    func moveItem(_ id: UUID, by delta: Int) {
        guard let i = items.firstIndex(where: { $0.id == id }) else { return }
        let j = i + delta
        guard items.indices.contains(j) else { return }
        items.swapAt(i, j)
        pushItems()
    }

    func removeItem(_ id: UUID) {
        guard let i = items.firstIndex(where: { $0.id == id }) else { return }
        deleteFile(of: items[i])
        forgetItem(id)
        items.remove(at: i)
        errorMessage = nil
        pushItems()
    }

    /// Opens the Logo panel, where text items are typed and items are reordered.
    func openLogoPanel() {
        noteActivity(reveal: true)
        openPopover = "logo"
    }

    /// Removes every logo and text item.
    func clearLogo() {
        for item in items { deleteFile(of: item) }
        items.removeAll()
        imageCache.removeAll()
        animCache.removeAll()
        animChecked.removeAll()
        animPreview.removeAll()
        UserDefaults.standard.removeObject(forKey: "logoName")
        pushItems()
    }

    private func deleteFile(of item: OverlayItem) {
        guard !item.isText, Self.isSafeSupportFile(item.file) else { return }
        try? FileManager.default.removeItem(at: Self.supportDirectory.appendingPathComponent(item.file))
    }

    /// Handles files or images dragged onto the window.
    func handleDrop(_ providers: [NSItemProvider]) -> Bool {
        guard !providers.isEmpty else { return false }
        var handled = false
        for provider in providers.prefix(OverlayLayout.maxItems) where handleDrop(provider) { handled = true }
        return handled
    }

    private func handleDrop(_ provider: NSItemProvider) -> Bool {
        if provider.hasItemConformingToTypeIdentifier(UTType.fileURL.identifier) {
            provider.loadItem(forTypeIdentifier: UTType.fileURL.identifier, options: nil) { [weak self] item, _ in
                var url: URL?
                if let data = item as? Data { url = URL(dataRepresentation: data, relativeTo: nil) }
                else if let u = item as? URL { url = u }
                guard let url else { return }
                DispatchQueue.main.async { self?.loadLogo(from: url) }
            }
            return true
        }
        if provider.hasItemConformingToTypeIdentifier(UTType.image.identifier) {
            provider.loadDataRepresentation(forTypeIdentifier: UTType.image.identifier) { [weak self] data, _ in
                guard let data else { return }
                if AnimatedLogo.isGIF(data) {
                    do {
                        let anim = try AnimatedLogo(data: data)
                        DispatchQueue.main.async { self?.setAnimatedLogo(data: data, anim: anim, name: "Dropped GIF") }
                        return
                    } catch AnimatedLogo.LoadError.tooLarge(let message) {
                        DispatchQueue.main.async { self?.errorMessage = message }
                        return
                    } catch {}
                }
                guard let image = Self.decodeBoundedImage(data) else { return }
                DispatchQueue.main.async { self?.setLogo(image, name: "Dropped image") }
            }
            return true
        }
        return false
    }

    // MARK: Keyboard

    private func installKeyMonitor() {
        keyMonitor = NSEvent.addLocalMonitorForEvents(matching: [.keyDown, .leftMouseDown, .rightMouseDown, .scrollWheel]) { [weak self] event in
            guard let self else { return event }
            if event.type != .keyDown {
                // Clicks and scrolls count as activity and bring the toolbar back.
                self.noteActivity(reveal: true)
                return event
            }
            // Typing in a text field (a text item's words) is not a shortcut.
            if event.window?.firstResponder is NSTextView { return event }
            // Leave shortcuts that use ⌘/⌃/⌥ to the menus.
            if !event.modifierFlags.intersection([.command, .control, .option]).isEmpty { return event }
            // The table is KeyBindings (DropocalypseCore).
            guard let action = KeyBindings.action(keyCode: event.keyCode,
                                                  characters: event.charactersIgnoringModifiers) else { return event }
            guard self.run(action) else { return event }
            Log.input.debug("key \(event.keyCode) -> \(String(describing: action), privacy: .public)")
            return nil
        }
    }

    /// Runs a keyboard shortcut. Returns false when the key should go on to the window as usual.
    private func run(_ action: KeyAction) -> Bool {
        switch action {
        case .nextStyle: nextScene(1)
        case .previousStyle: nextScene(-1)
        case .escape:
            if toolbarVisible && openPopover == nil {
                lastActivity = .distantPast
            } else if isFullScreen && openPopover == nil {
                exitFullScreen()
            } else {
                return false
            }
        case .toggleFullScreen: toggleFullScreen()
        case .toggleToolbar: toggleToolbar()
        case .chooseLogo: chooseLogo()
        case .toggleAutoCycle: settings.autoCycle.toggle()
        case .toggleLogo: settings.showLogo.toggle()
        case .toggleDetach: toggleControlsDetached()
        case .toggleRecording: toggleRecording()
        }
        return true
    }
}

extension VisualizerModel: NSWindowDelegate {
    /// Closing the controls window puts the toolbar back on the visuals.
    func windowWillClose(_ notification: Notification) {
        guard (notification.object as? NSWindow) === controlsWindow else { return }
        DispatchQueue.main.async { [weak self] in self?.attachControls() }
    }
}

/// Lets an AppKit button call a Swift closure.
final class ButtonTarget: NSObject {
    var action: (() -> Void)?
    @objc func fire() { action?() }
}
