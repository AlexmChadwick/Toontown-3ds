// Qt can recreate the window after Launch Services has handled open -j.
// Hide only the test process. No Accessibility or screen capture permission.
import AppKit

guard CommandLine.arguments.count == 2, let pid = Int32(CommandLine.arguments[1]) else {
    exit(1)
}
var hiddenTicks = 0
for _ in 0..<120 {
    // The process can appear in ps before Launch Services registers it.
    guard let app = NSRunningApplication(processIdentifier: pid),
          let executable = app.executableURL else {
        hiddenTicks = 0
        RunLoop.current.run(until: Date(timeIntervalSinceNow: 0.05))
        continue
    }
    guard executable.path == "/Applications/Azahar.app/Contents/MacOS/azahar" else { exit(1) }
    if app.isTerminated { exit(1) }
    if !app.isHidden { app.hide() }
    RunLoop.current.run(until: Date(timeIntervalSinceNow: 0.1))
    hiddenTicks = app.isFinishedLaunching && app.isHidden && !app.isActive ? hiddenTicks + 1 : 0
    if hiddenTicks == 12 { exit(0) }
}
fputs("Could not keep the Azahar test hidden.\n", stderr)
exit(1)
