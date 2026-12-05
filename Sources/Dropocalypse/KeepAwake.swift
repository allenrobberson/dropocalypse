import Foundation
import IOKit.ps
import IOKit.pwr_mgt

/// Keeps the screen on while Dropocalypse runs and the Mac is plugged in: no dimming, no display
/// sleep, no screen saver and no idle lock. On battery the Mac's own energy settings apply again.
/// Follows power changes as they happen (plugging in or out).
final class KeepAwake {
    static let shared = KeepAwake()

    private var enabled = false
    private var displayAssertion: IOPMAssertionID = 0
    private var holding = false
    private var activityAssertion: IOPMAssertionID = 0
    private var activityTimer: Timer?
    private var powerSource: CFRunLoopSource?

    private init() {}

    func setEnabled(_ on: Bool) {
        enabled = on
        watchPower()
        update()
    }

    /// True on a desktop Mac, or a laptop on its charger. Unknown counts as plugged in.
    static var onPower: Bool {
        guard let info = IOPSCopyPowerSourcesInfo()?.takeRetainedValue(),
              let type = IOPSGetProvidingPowerSourceType(info)?.takeUnretainedValue() as String? else { return true }
        return type == kIOPMACPowerKey
    }

    private func watchPower() {
        guard powerSource == nil else { return }
        let ctx = Unmanaged.passUnretained(self).toOpaque()
        guard let src = IOPSNotificationCreateRunLoopSource({ ctx in
            guard let ctx else { return }
            Unmanaged<KeepAwake>.fromOpaque(ctx).takeUnretainedValue().update()
        }, ctx)?.takeRetainedValue() else { return }
        CFRunLoopAddSource(CFRunLoopGetMain(), src, .defaultMode)
        powerSource = src
    }

    private func update() {
        let want = enabled && Self.onPower
        if want && !holding {
            // Stops display dimming and display sleep (and with it, idle system sleep).
            holding = IOPMAssertionCreateWithName(kIOPMAssertionTypePreventUserIdleDisplaySleep as CFString,
                                                  IOPMAssertionLevel(kIOPMAssertionLevelOn),
                                                  "Dropocalypse is showing visuals" as CFString,
                                                  &displayAssertion) == kIOReturnSuccess
            // The screen saver and the idle lock follow the user-idle timer, so reset it now and then.
            declareActivity()
            let t = Timer(timeInterval: 30, repeats: true) { [weak self] _ in self?.declareActivity() }
            RunLoop.main.add(t, forMode: .common)
            activityTimer = t
        } else if !want && holding {
            IOPMAssertionRelease(displayAssertion)
            holding = false
            activityTimer?.invalidate()
            activityTimer = nil
            if activityAssertion != 0 { IOPMAssertionRelease(activityAssertion); activityAssertion = 0 }
        }
    }

    private func declareActivity() {
        IOPMAssertionDeclareUserActivity("Dropocalypse is showing visuals" as CFString,
                                         kIOPMUserActiveLocal, &activityAssertion)
    }
}
