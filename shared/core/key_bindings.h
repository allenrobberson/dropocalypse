// key_bindings.h: the keyboard shortcuts of the Windows and Linux apps, as one table.
//
// Each platform turns its own key code into a portable one (letters are their upper-case ASCII
// code, the arrows and function keys have the codes below), looks it up with findKeyBinding(),
// and runs the action it gets back. The Keys help panel lists kKeyHelp, so the help and the
// shortcuts live side by side. The Mac has the same shortcuts in
// Sources/DropocalypseCore/KeyBindings.swift.
#pragma once

#include <cstddef>

enum class KeyAction {
    NextStyle,
    PreviousStyle,
    ToggleFullscreen,
    Escape,            // hide the toolbar, or leave full screen
    ToggleToolbar,
    ToggleDetach,      // detach / attach the controls window
    ToggleRecording,
    ChooseLogo,
    ToggleLogo,
    ToggleAutoCycle,
    Quit,              // Linux only (Ctrl+Q); Windows closes with Alt+F4
};

/// Portable key codes. Letters use 'A'..'Z'; these are for keys that have no character.
enum PortableKey : int {
    kKeyNone = 0,
    kKeyLeft = 0x100,
    kKeyRight,
    kKeyEscape,
    kKeyF11,
};

/// Whether Ctrl must be held, must not be held, or doesn't matter.
enum class CtrlRule { Any, Without, With };

struct KeyBinding {
    int key;
    CtrlRule ctrl;
    KeyAction action;
};

inline constexpr KeyBinding kKeyBindings[] = {
    {kKeyRight, CtrlRule::Any, KeyAction::NextStyle},
    {kKeyLeft, CtrlRule::Any, KeyAction::PreviousStyle},
    {kKeyF11, CtrlRule::Any, KeyAction::ToggleFullscreen},
    {kKeyEscape, CtrlRule::Any, KeyAction::Escape},
    {'F', CtrlRule::Without, KeyAction::ToggleFullscreen},
    {'T', CtrlRule::Without, KeyAction::ToggleToolbar},
    {'S', CtrlRule::Without, KeyAction::ToggleToolbar},
    {'H', CtrlRule::Without, KeyAction::ToggleToolbar},
    {'D', CtrlRule::Without, KeyAction::ToggleDetach},
    {'R', CtrlRule::Without, KeyAction::ToggleRecording},
    {'L', CtrlRule::Without, KeyAction::ChooseLogo},
    {'O', CtrlRule::With, KeyAction::ChooseLogo},
    {'Q', CtrlRule::With, KeyAction::Quit},
    {'G', CtrlRule::Without, KeyAction::ToggleLogo},
    {'A', CtrlRule::Without, KeyAction::ToggleAutoCycle},
};

/// The binding for a key, or nullptr when the key (with or without Ctrl) does nothing.
inline const KeyBinding* findKeyBinding(int key, bool ctrl) {
    for (const KeyBinding& b : kKeyBindings) {
        if (b.key != key) continue;
        if (b.ctrl == CtrlRule::Without && ctrl) continue;
        if (b.ctrl == CtrlRule::With && !ctrl) continue;
        return &b;
    }
    return nullptr;
}

/// Rows of the Keys help panel (toolbar and detached controls).
struct KeyHelp {
    const char* keys;
    const char* what;
    KeyAction action;
};

inline constexpr KeyHelp kKeyHelp[] = {
    {"F / F11", "Full screen", KeyAction::ToggleFullscreen},
    {"T / S", "Show / hide toolbar", KeyAction::ToggleToolbar},
    {"Esc", "Hide toolbar / exit full screen", KeyAction::Escape},
    {"L", "Add a logo", KeyAction::ChooseLogo},
    {"G", "Show / hide logo", KeyAction::ToggleLogo},
    {"Left / Right", "Previous / next style", KeyAction::NextStyle},
    {"A", "Auto-cycle on / off", KeyAction::ToggleAutoCycle},
    {"D", "Detach / attach the controls", KeyAction::ToggleDetach},
    {"R", "Start / stop recording", KeyAction::ToggleRecording},
};
