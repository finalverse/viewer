#if RIVERSONG
  import AppKit
  import MetalKit

  /// A second Storm camera over an editable Cycles set. Forecasting never writes a deed.
  @main @MainActor final class Riversong: NSObject, NSApplicationDelegate {
    struct Shift: Decodable { let resident, kind: String }
    struct Reading: Decodable { let stage: Int, worker: String, saved: Bool }
    var panel: NSWindow!
    var scene: EchoSurface!
    var progress = 0.0
    var walking = true
    var forward: Float = 1
    var forecast = false
    var hour = 0.0
    var completed = 0
    var settled = false
    var plan = [Shift]()
    var until = 0.0
    var loading = false
    var issue = false
    static func main() throws {
      let app = NSApplication.shared
      let control = Riversong()
      app.delegate = control
      app.setActivationPolicy(.regular)
      let size = NSSize(width: 1216, height: 684)
      let win = NSWindow(
        contentRect: NSRect(origin: .zero, size: size),
        styleMask: [.titled, .closable, .miniaturizable, .resizable], backing: .buffered,
        defer: false)
      win.contentAspectRatio = size
      win.contentMinSize = NSSize(width: 640, height: 360)
      control.panel = win
      let v = EchoSurface(frame: win.contentView!.bounds, device: MTLCreateSystemDefaultDevice())
      win.contentView = v
      control.scene = v
      let shot = CommandLine.arguments.dropFirst().first == "--study"
      let height = shot ? 1080 : (CommandLine.arguments.contains("--4k") ? 2160 : 1080)
      try v.prepare(CGSize(width: height * 16 / 9, height: height))
      control.plan = try JSONDecoder().decode(
        [Shift].self,
        from: Data(contentsOf: Bundle.main.resourceURL!.appendingPathComponent("Echo.Civic.json")))
      guard control.plan.count == 10 else { throw CocoaError(.fileReadCorruptFile) }
      v.position = -4.84
      v.yaw = 0.49
      v.focusHeight = 0.938
      v.elevation = 1.38
      v.lens = 3.85
      v.range = 4.97
      v.phase = 6
      v.bloom = 1
      v.greeting = 0.51
      if CommandLine.arguments.dropFirst().first == "--film" {
        let out = URL(fileURLWithPath: CommandLine.arguments[2], isDirectory: true)
        for frame in 0..<192 {
          try autoreleasepool {
            let t = Float(frame) / 24
            v.rehearsalTime = Double(t)
            v.position = -4.84 + 1.16 * t
            v.roadSpeed = 1.16
            v.projects = 4
            v.greeting = 0.42 + 0.3 * sin(t * 1.15)
            try v.inspect(out.appendingPathComponent(String(format: "%04d.png", frame)))
          }
        }
        return
      }
      if shot {
        let out = URL(fileURLWithPath: CommandLine.arguments[2], isDirectory: true)
        for (i, x) in [Float(-4.3), -2.6, -0.56, 1.4, 3.27].enumerated() {
          v.position = x
          v.rehearsalTime = Double(i) * 1.42
          v.roadSpeed = 1.16
          v.projects = Float(i) * 2
          try v.inspect(out.appendingPathComponent("Riversong-\(i).png"))
        }
        return
      }
      v.key = { [weak control] key in control?.key(key) }
      v.drag = { [weak control] dx in control?.rotate(-dx * 0.004) }
      v.clock = { [weak control] dt in control?.advance(dt) }
      control.title()
      win.center()
      win.makeKeyAndOrderFront(nil)
      win.makeFirstResponder(v)
      app.activate(ignoringOtherApps: true)
      if CommandLine.arguments.contains("--sample") {
        v.trace = { row in if !row.hasPrefix("K,") { print(row) } }
        for (t, k) in [
          (0.4, "c"), (4.8, " "), (5.25, "a"), (5.8, "d"), (6.2, " "), (7.1, "p"), (7.8, "p"),
          (9.75, "c"), (11.0, "r"),
        ] {
          DispatchQueue.main.asyncAfter(deadline: .now() + t) {
            control.key(k)
            print("KEY", k, control.panel.title)
          }
        }
        DispatchQueue.main.asyncAfter(deadline: .now() + 12) {
          print("END", v.position, v.projects)
          fflush(stdout)
          app.terminate(nil)
        }
      }
      app.run()
      withExtendedLifetime(control) {}
    }
    func applicationShouldTerminateAfterLastWindowClosed(_ sender: NSApplication) -> Bool { true }
    func rotate(_ da: Float) { scene.yaw = min(1.03, max(-0.96, scene.yaw + da)) }
    func key(_ k: String) {
      switch k {
      case " ": walking.toggle()
      case "a", "d":
        walking = false
        forward = k == "a" ? -1 : 1
        scene.position = min(4.95, max(-5.18, scene.position + 0.29 * forward))
      case "q", "e": rotate(k == "q" ? -0.053 : 0.053)
      case "w", "s": scene.range = min(6.18, max(3.67, scene.range + (k == "w" ? -0.14 : 0.14)))
      case "p": scene.frozen.toggle()
      case "r":
        scene.yaw = 0.49
        scene.range = 4.97
      case "c":
        forecast.toggle()
        hour = 0
        scene.civicStage = Float(completed)
        until = 0
      case "\u{1b}": panel.close()
      default: break
      }
      title()
    }
    func title() {
      let index = min(9, Int(scene.civicStage))
      let who = plan[index].resident
      let work =
        [
          "PublicSpace": "cedar bench", "Exploration": "survey cairn",
          "Shelter": "riverside shelter", "Infrastructure": "stone path", "Ecology": "willow grove",
        ][plan[index].kind] ?? "work"
      let mode = forecast ? "Forecast" : issue ? "Last reading" : settled ? "Chapter" : "Study"
      let activity = scene.civicStage >= 10 ? "Ten shifts complete" : "\(who) · \(work)"
      panel.title =
        "Riversong     /     \(mode)    \(activity)      ·      Space  \(walking ? "stop":"walk")      C  \(forecast ? "return":"forecast")      P  \(scene.frozen ? "resume":"pause")"
    }
    func advance(_ dt: Double) {
      progress += dt
      if walking {
        let p = scene.position + forward * 1.16 * Float(dt)
        scene.position = min(4.95, max(-5.18, p))
        if p != scene.position { forward = -forward }
      }
      scene.greeting = 0.42 + 0.3 * sin(Float(progress) * 1.15)
      if forecast {
        hour += dt
        if hour >= 4.4 && scene.civicStage < 10 {
          scene.civicStage += 1
          hour = 0
          title()
        }
      } else if !loading && progress >= until {
        until = progress + 5.0
        loading = true
        DispatchQueue.global(qos: .utility).async { [weak self] in
          let current = Self.read()
          DispatchQueue.main.async { [weak self] in
            guard let self else { return }
            self.loading = false
            guard !self.forecast else { return }
            guard let current, self.plan.indices.contains(current.stage),
              self.plan[current.stage].resident == current.worker
            else {
              self.issue = true
              self.title()
              return
            }
            self.issue = false
            self.completed = current.stage
            self.settled = current.saved
            self.scene.civicStage = Float(self.completed)
            self.title()
          }
        }
      }
    }
    nonisolated static func read() -> Reading? {
      let home = FileManager.default.homeDirectoryForCurrentUser
      let p = Process()
      p.currentDirectoryURL = home.appendingPathComponent(".codex/worktrees/titan12c/finalverse")
      p.executableURL = home.appendingPathComponent("FinalProjects/_runtime/research/bin/python")
      p.arguments = ["-m", "tools.elara.watch"]
      let output = Pipe()
      p.standardOutput = output
      do {
        try p.run()
        let data = output.fileHandleForReading.readDataToEndOfFile()
        p.waitUntilExit()
        guard p.terminationStatus == 0 else { return nil }
        return try JSONDecoder().decode(Reading.self, from: data)
      } catch { return nil }
    }
  }
#endif
