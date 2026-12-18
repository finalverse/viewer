import MetalKit
import ScreenCaptureKit

@available(macOS 15.0, *)
@MainActor func echoShot(_ w: NSWindow, _ path: String) async throws {
  let available = try await SCShareableContent.currentProcess
  guard
    let own = available.windows.first(where: {
      Int($0.windowID) == w.windowNumber && $0.owningApplication?.processID == getpid()
    })
  else { throw CocoaError(.fileReadUnknown) }
  let filter = SCContentFilter(desktopIndependentWindow: own)
  let config = SCStreamConfiguration()
  config.width = Int(own.frame.width) * 2
  config.height = Int(own.frame.height) * 2
  config.ignoreShadowsSingleWindow = true
  config.showsCursor = false
  let image = try await SCScreenshotManager.captureImage(
    contentFilter: filter, configuration: config)
  try NSBitmapImageRep(cgImage: image).representation(using: .png, properties: [:])!.write(
    to: URL(fileURLWithPath: path))
}

#if ECHO_TRIAL
  @main struct EchoTrial {
    @MainActor static func main() throws {
      if CommandLine.arguments.count == 3 && CommandLine.arguments[1] == "--critic" {
        let v = EchoSurface(
          frame: NSRect(x: 0, y: 0, width: 1440, height: 810),
          device: MTLCreateSystemDefaultDevice())
        let height = Int(ProcessInfo.processInfo.environment["HEIGHT"] ?? "") ?? 810
        try v.prepare(CGSize(width: height * 16 / 9, height: height))
        let env = ProcessInfo.processInfo.environment
        v.phase = Int(env["PHASE"] ?? "6") ?? 6
        v.bloom = v.phase >= 6 ? 1 : v.phase == 5 ? 0.24 : 0
        v.melody = 2
        v.position = env["PLACE"] == "workshop" ? 0 : 12
        v.target = 0
        v.range = 5.5
        v.yaw = Float(ProcessInfo.processInfo.environment["ECHO_YAW"] ?? "0") ?? 0
        v.position = Float(env["AT"] ?? "") ?? v.position
        v.studio = env["STUDIO"] != nil
        v.closeUp = Float(env["CLOSE"] ?? "") ?? 0
        v.cue = Float(env["CUE"] ?? "") ?? -1
        v.takeTime = Float(env["TAKE"] ?? "") ?? -1
        v.projects = Float(v.phase)
        v.rehearsalTime = Double(env["TIME"] ?? "")
        let frames = Int(env["FRAMES"] ?? "") ?? 1
        for i in 0..<frames {
          autoreleasepool {
            if frames > 1 {
              if let track = env["ROUTE"] {
                let t = Float(i) / 24
                v.rehearsalTime = Double(t)
                if track == "walk" {
                  let u = min(1, t / 9)
                  let q: Float =
                    u < 0.1 ? 5 * u * u : u > 0.9 ? 0.9 - 5 * (1 - u) * (1 - u) : u - 0.05
                  v.position = -12 + q * 12 / 0.9
                  v.roadSpeed = 1.48 * min(1, min(u, 1 - u) * 10)
                } else if track == "fly" {
                  v.position = 12
                  v.bloom = min(1, max(0, t / 2 - 1))
                } else if track == "pass" {
                  v.position = 6 - 6 * cos(2 * Float.pi * t / 15)
                }
              } else if env["TAKE"] != nil {
                v.takeTime = Float(i) / 24
              } else if env["STUDIO"] != nil {
                v.yaw = Float(i) * 2 * Float.pi / Float(frames)
              } else {
                v.cue = Float(i) / 24
              }
            }
          }
          let path = CommandLine.arguments[2] + (frames == 1 ? "" : String(format: "/%04d.png", i))
          try v.inspect(URL(fileURLWithPath: path))
        }
        return
      }
      let app = NSApplication.shared
      app.setActivationPolicy(.regular)
      let args = CommandLine.arguments
      let w = NSWindow(
        contentRect: NSRect(x: 0, y: 0, width: 1184, height: 666), styleMask: [.titled, .closable],
        backing: .buffered, defer: false)
      w.title = "Finalverse Viewer X   •   Terra Nova   /   Storm"
      let v = EchoSurface(frame: w.contentView!.bounds, device: MTLCreateSystemDefaultDevice())
      w.contentView = v
      w.center()
      w.makeKeyAndOrderFront(nil)
      app.activate(ignoringOtherApps: true)
      let h = Int(args[1])!
      try v.prepare(CGSize(width: h * 16 / 9, height: h))
      let duration = ProcessInfo.processInfo.environment["SOAK"] == "yes" ? Float(1210) : 128
      let start = CACurrentMediaTime()
      let lock = NSLock()
      let screen = w.screen!
      print(
        "D,\(screen.frame),\(screen.backingScaleFactor),\(screen.maximumFramesPerSecond),\(v.device!.name),\(start)"
      )
      if args.count == 2 {
        v.trace = { row in
          lock.lock()
          print(row)
          lock.unlock()
        }
        v.clock = { _ in
          let t = Float(CACurrentMediaTime() - start)
          v.position = 12 * sin(t * 0.27)
          v.target = v.position
          v.range = 5.2 + 0.4 * cos(t)
          v.yaw = 0.18 * cos(t * 0.53)
          v.phase = [0, 4, 6, 7, 8, 10][Int(t / 4) % 6]
          v.melody = Int(t / 8) % 2 + 1
          if t > duration {
            fflush(stdout)
            exit(0)
          }
        }
      } else {
        if #available(macOS 15.0, *) {
          _ = Task { @MainActor in
            for (i, x) in [Float(-12), 12, 0, 0, 0, 0, 0, 0, 0, 0, -12, 12, 0].enumerated() {
              v.position = x
              v.target = x
              v.phase = [0, 4, 2, 7, 8, 10, 10, 10, 10, 2, 0, 4, 8][i]
              v.melody = [0, 0, 0, 1, 2, 1, 2, 1, 2, 0, 0, 0, 1][i]
              v.yaw = [0, 0, 0, 0, 0, 0, 0, 0.48, 0.48, 0.48, 0.69, 0.69, 0.69][i]
              try await Task.sleep(nanoseconds: 500_000_000)
              try await echoShot(w, args[2] + "/\(i).png")
            }
            exit(0)
          }
        }
      }
      app.run()
    }
  }
#endif
