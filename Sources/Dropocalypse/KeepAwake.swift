import Foundation
import IOKit.pwr_mgt

/// Keeps the screen on while Dropocalypse is full screen: no dimming, no display sleep, no screen
/// saver and no idle lock, until full screen is turned off.
final class KeepAwake {
    static let shared = KeepAwake()

    private var displayAssertion: IOPMAssertionID = 0
    private var activityAssertion: IOPMAssertionID = 0
    private var holding = false
    private var activityTimer: Timer?
    private let reason = "Dropocalypse is showing visuals full screen" as CFString

    private init() {}

    func setActive(_ on: Bool) {
        if on && !holding {
            // Stops display dimming and display sleep (and with it, idle system sleep).
            holding = IOPMAssertionCreateWithName(kIOPMAssertionTypePreventUserIdleDisplaySleep as CFString,
                                                  IOPMAssertionLevel(kIOPMAssertionLevelOn),
                                                  reason, &displayAssertion) == kIOReturnSuccess
            // The screen saver and the idle lock follow the user-idle timer, so reset it now and then.
            declareActivity()
            let t = Timer(timeInterval: 30, repeats: true) { [weak self] _ in self?.declareActivity() }
            RunLoop.main.add(t, forMode: .common)
            activityTimer = t
        } else if !on && (holding || activityTimer != nil) {
            if holding { IOPMAssertionRelease(displayAssertion) }
            holding = false
            activityTimer?.invalidate()
            activityTimer = nil
            if activityAssertion != 0 { IOPMAssertionRelease(activityAssertion); activityAssertion = 0 }
        }
    }

    private func declareActivity() {
        IOPMAssertionDeclareUserActivity(reason, kIOPMUserActiveLocal, &activityAssertion)
    }
}
