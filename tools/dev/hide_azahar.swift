// Qt can recreate the window after Launch Services has handled open -j.
// Hide only the test process. No Accessibility or screen capture permission.
import AppKit

// Before AppKit finishes launching it can report hidden=false and reject
// hide() even when the test has no window. Check only window ownership,
// never window titles or pixels. If the list is unavailable, fail closed.
func hasWindow(_ pid: pid_t) -> Bool {
    guard let windows = CGWindowListCopyWindowInfo([.optionOnScreenOnly, .excludeDesktopElements],
                                                   kCGNullWindowID) as? [[String: Any]] else { return true }
    return windows.contains { ($0[kCGWindowOwnerPID as String] as? NSNumber)?.int32Value == pid }
}

struct HiddenStartup {
    enum Decision { case wait, ready, stop }
    private var hiddenSince: TimeInterval?
    private var exposedSince: TimeInterval?

    mutating func check(at time: TimeInterval, launched: Bool, hidden: Bool, active: Bool,
                        onScreen: Bool = false) -> Decision {
        // Give a hidden, inactive process time to finish launch under load.
        // A window that keeps focus gets no such grace period.
        if active || onScreen || (launched && !hidden) {
            hiddenSince = nil
            if exposedSince == nil { exposedSince = time }
            if time - (exposedSince ?? time) >= 1.0 { return .stop }
        } else {
            exposedSince = nil
            if launched {
                if hiddenSince == nil { hiddenSince = time }
                if time - (hiddenSince ?? time) >= 1.2 { return .ready }
            } else {
                hiddenSince = nil
            }
        }
        return time >= 30 ? .stop : .wait
    }
}

var state = HiddenStartup()
if CommandLine.arguments.dropFirst().first == "--self-test" {
    precondition(state.check(at: 15, launched: false, hidden: true, active: false) == .wait)
    precondition(state.check(at: 16, launched: true, hidden: true, active: false) == .wait)
    precondition(state.check(at: 17, launched: true, hidden: false, active: false) == .wait)
    precondition(state.check(at: 17.1, launched: true, hidden: true, active: false) == .wait)
    precondition(state.check(at: 18.4, launched: true, hidden: true, active: false) == .ready)
    precondition(state.check(at: 19, launched: false, hidden: false, active: true) == .wait)
    precondition(state.check(at: 20, launched: false, hidden: false, active: true) == .stop)
    precondition(state.check(at: 30, launched: false, hidden: true, active: false) == .stop)
    state = HiddenStartup()
    precondition(state.check(at: 1, launched: false, hidden: false, active: false) == .wait)
    precondition(state.check(at: 8, launched: false, hidden: false, active: false) == .wait)
    precondition(state.check(at: 9, launched: false, hidden: false, active: false, onScreen: true) == .wait)
    precondition(state.check(at: 10, launched: false, hidden: false, active: false, onScreen: true) == .stop)
    exit(0)
}

guard CommandLine.arguments.count == 2, let pid = Int32(CommandLine.arguments[1]) else {
    exit(1)
}
let start = ProcessInfo.processInfo.systemUptime
while true {
    let elapsed = ProcessInfo.processInfo.systemUptime - start
    // The process can appear in ps before Launch Services registers it.
    guard let app = NSRunningApplication(processIdentifier: pid),
          let executable = app.executableURL else {
        if elapsed >= 5 {
            fputs("Azahar registration unavailable after \(elapsed) seconds.\n", stderr)
            exit(1)
        }
        state = HiddenStartup()
        RunLoop.current.run(until: Date(timeIntervalSinceNow: 0.05))
        continue
    }
    guard !app.isTerminated else {
        fputs("Azahar exited during launch.\n", stderr)
        exit(1)
    }
    guard executable.path == "/Applications/Azahar.app/Contents/MacOS/azahar" else {
        fputs("Refused to hide an unrelated application.\n", stderr)
        exit(1)
    }
    let hideAccepted = (app.isHidden && !app.isActive) || app.hide()
    let launched = app.isFinishedLaunching, hidden = app.isHidden, active = app.isActive
    let onScreen = autoreleasepool { hasWindow(pid) }
    switch state.check(at: elapsed, launched: launched, hidden: hidden, active: active, onScreen: onScreen) {
    case .ready:
        print("Azahar test hidden and inactive after launch")
        exit(0)
    case .stop:
        fputs("Azahar stopped after \(elapsed) s (launched=\(launched), hidden=\(hidden), active=\(active), visible or unknown=\(onScreen), hide accepted=\(hideAccepted)).\n", stderr)
        exit(1)
    case .wait:
        RunLoop.current.run(until: Date(timeIntervalSinceNow: 0.1))
    }
}
