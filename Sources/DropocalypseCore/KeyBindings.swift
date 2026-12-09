// The Mac's keyboard shortcuts, as one table. Windows and Linux have the same shortcuts in
// shared/core/key_bindings.h. Shortcuts that use ⌘, ⌃ or ⌥ belong to the menus, not here.

public enum KeyAction: CaseIterable, Sendable {
    case nextStyle
    case previousStyle
    case toggleFullScreen
    case escape            // hide the toolbar, or leave full screen
    case toggleToolbar
    case toggleDetach      // detach / attach the controls window
    case toggleRecording
    case chooseLogo
    case toggleLogo
    case toggleAutoCycle
}

public enum KeyBindings {
    /// Keys without a character, by macOS virtual key code.
    public static let byKeyCode: [UInt16: KeyAction] = [
        124: .nextStyle,       // →
        123: .previousStyle,   // ←
        53: .escape,           // esc
    ]

    /// Letter keys, lower case.
    public static let byCharacter: [String: KeyAction] = [
        "f": .toggleFullScreen,
        "s": .toggleToolbar, "h": .toggleToolbar, "t": .toggleToolbar,
        "l": .chooseLogo,
        "a": .toggleAutoCycle,
        "g": .toggleLogo,
        "d": .toggleDetach,
        "r": .toggleRecording,
    ]

    /// The action for a key press without modifiers, or nil when the key does nothing.
    public static func action(keyCode: UInt16, characters: String?) -> KeyAction? {
        if let action = byKeyCode[keyCode] { return action }
        guard let characters else { return nil }
        return byCharacter[characters.lowercased()]
    }
}
