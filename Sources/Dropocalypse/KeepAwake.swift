import Foundation
import IOKit.pwr_mgt

/// Keeps the screen on while Dropocalypse is full screen: no dimming, no display sleep, and so no
/// screen saver or idle lock, until full screen is turned off. Uses the same display assertion as
/// video players. It deliberately does not declare user activity: that wakes the pointer and
/// brings the hidden menu bar and toolbar back.
final class KeepAwake {
    static let shared = KeepAwake()

    private var assertion: IOPMAssertionID = 0
    private var holding = false

    private init() {}

    func setActive(_ on: Bool) {
        if on && !holding {
            holding = IOPMAssertionCreateWithName(kIOPMAssertionTypePreventUserIdleDisplaySleep as CFString,
                                                  IOPMAssertionLevel(kIOPMAssertionLevelOn),
                                                  "Dropocalypse is showing visuals full screen" as CFString,
                                                  &assertion) == kIOReturnSuccess
        } else if !on && holding {
            IOPMAssertionRelease(assertion)
            holding = false
        }
    }
}
