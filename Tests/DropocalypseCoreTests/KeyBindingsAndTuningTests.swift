import DropocalypseCore
import XCTest

final class KeyBindingsAndTuningTests: XCTestCase {
    func testShortcutsMatchTheOldOnes() {
        XCTAssertEqual(KeyBindings.action(keyCode: 124, characters: nil), .nextStyle)
        XCTAssertEqual(KeyBindings.action(keyCode: 123, characters: nil), .previousStyle)
        XCTAssertEqual(KeyBindings.action(keyCode: 53, characters: "\u{1b}"), .escape)
        // Letter keys by character (key codes depend on the keyboard layout), either case.
        let letters: [String: KeyAction] = [
            "f": .toggleFullScreen, "s": .toggleToolbar, "h": .toggleToolbar, "t": .toggleToolbar,
            "l": .chooseLogo, "a": .toggleAutoCycle, "g": .toggleLogo, "d": .toggleDetach, "r": .toggleRecording,
        ]
        for (ch, action) in letters {
            XCTAssertEqual(KeyBindings.action(keyCode: 0xFFFF, characters: ch), action, ch)
            XCTAssertEqual(KeyBindings.action(keyCode: 0xFFFF, characters: ch.uppercased()), action, ch)
        }
        for ch in ["b", "c", "e", "o", "q", "z", "1", " ", ""] {
            XCTAssertNil(KeyBindings.action(keyCode: 0xFFFF, characters: ch), ch)
        }
        XCTAssertNil(KeyBindings.action(keyCode: 0xFFFF, characters: nil))
    }

    func testEveryActionHasAKey() {
        let bound = Set(KeyBindings.byKeyCode.values).union(KeyBindings.byCharacter.values)
        for action in KeyAction.allCases {
            XCTAssertTrue(bound.contains(action), "\(action) has no key")
        }
    }

    func testTuningIsConsistent() {
        XCTAssertLessThan(AudioTuning.bassCutoffHz, AudioTuning.midCutoffHz)
        XCTAssertEqual(AudioTuning.ringSize & (AudioTuning.ringSize - 1), 0, "ring size must be a power of two")
        XCTAssertTrue(AudioTuning.sensitivityRange.contains(AudioTuning.defaultSensitivity))
        XCTAssertTrue(AudioTuning.beatThresholdRange.contains(AudioTuning.defaultBeatThreshold))
        XCTAssertGreaterThan(AudioTuning.minSensitivity, 0)
        XCTAssertLessThanOrEqual(Double(AudioTuning.minSensitivity), AudioTuning.sensitivityRange.lowerBound)
    }
}
