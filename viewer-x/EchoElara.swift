import AVFoundation
import MetalKit

/// Elara's invitation lives in the performance, never in the deed ledger.
extension EchoChapter {
  enum Invitation { case silent, asking, listening, interrupted, accepted }
  var offline: Bool { CommandLine.arguments.contains("--echo-offline") }
  var portrait: Bool { CommandLine.arguments.contains("--elara-portrait") }
  var measuring: Bool { automation && CommandLine.arguments.contains("--echo-measure") }
  var waitingText: String {
    switch invitation {
    case .asking: return line.isEmpty ? " " : line
    case .listening:
      return line.isEmpty ? "I know that tune. It usually goes a little farther." : line
    case .accepted: return line.isEmpty ? " " : line
    case .interrupted: return "I’ll stay by the water."
    case .silent: return "Touch the crystal. Choose the light you’d like to carry."
    }
  }
  func direct(_ event: String) {
    stopDirection()
    guard !offline, let s = state, s.stage == 1 else { return }
    let proc = Process()
    let inbox = Pipe()
    let out = Pipe()
    let token = directionID
    let request = [
      "actor": s.actor, "edition": s.edition, "head": s.head, "event": event,
      "token": token.uuidString,
    ]
    proc.executableURL = home.appendingPathComponent("_runtime/research/bin/python")
    proc.currentDirectoryURL = FileManager.default.homeDirectoryForCurrentUser
      .appendingPathComponent(".codex/worktrees/titan12c/finalverse")
    proc.arguments = ["-m", "tools.elara.resident", player, variant ? "variant" : "base"]
    proc.environment = [
      "HOME": FileManager.default.homeDirectoryForCurrentUser.path,
      "PATH": "/opt/homebrew/bin:/usr/bin:/bin:/usr/sbin:/sbin", "OLLAMA_HOST": "127.0.0.1:11434",
    ]
    proc.standardInput = inbox
    proc.standardOutput = out
    let deadline = CACurrentMediaTime() + 12
    proc.terminationHandler = { [weak self] p in
      guard p.terminationStatus == 0 else { return }
      let data = out.fileHandleForReading.readDataToEndOfFile()
      struct Reply: Decodable {
        let token, event, line: String
        let valid: Bool
      }
      guard let r = try? JSONDecoder().decode(Reply.self, from: data), r.valid,
        r.token == token.uuidString, r.event == event
      else { return }
      DispatchQueue.main.async { [weak self] in
        guard let self, self.directionID == token, CACurrentMediaTime() <= deadline,
          self.state?.head == s.head, self.state?.actor == s.actor, !self.pause,
          self.stage == 1, self.near
        else { return }
        self.suggestion = r.line
        self.live = true
        NSLog("Elara • grounded %@ %.3f", event, CACurrentMediaTime())
      }
    }
    do {
      try proc.run()
      director = proc
      try inbox.fileHandleForWriting.write(contentsOf: JSONEncoder().encode(request))
      try inbox.fileHandleForWriting.close()
    } catch { stopDirection() }
  }
  func stopDirection() {
    directionID = UUID()
    if director?.isRunning == true { director?.terminate() }
    director = nil
    suggestion = ""
    live = false
  }
  func invite() {
    guard stage == 1, near, abs(surface.yaw) < 0.61, !busy else {
      instruction = "Turn back toward the pool and listen again."
      return
    }
    invitation = .asking
    line = ""
    caption = ""
    instruction = ""
    surface.cue = 0
    timeline = [
      (elapsed + 0.75, "a", 0.13), (elapsed + 2.03, "c", 0.13), (elapsed + 3.31, "-", 0),
      (elapsed + 10.95, "f", 0), (elapsed + 12.04, "g", 0),
    ]
    direct("listen")
  }
  func interrupt() {
    guard invitation == .asking || invitation == .listening else { return }
    invitation = .interrupted
    stopDirection()
    line = ""
    instruction = ""
    caption = ""
    timeline = []
    NSLog("Elara • invitation withdrawn %.3f", elapsed)
  }
  func perform(_ dt: Double) {
    let v = surface
    if portrait {
      if !still { v.takeTime = min(119 / 24, v.takeTime + Float(dt)) }
      return
    }
    if stage == 1 && (!near || abs(v.yaw) > 0.62) { interrupt() }
    if invitation == .asking {
      v.cue = min(17.999, v.cue + Float(dt))
      if v.cue >= 15.8 { invitation = .listening }
    } else if invitation == .interrupted {
      v.cue = max(-1, v.cue - Float(dt) * 3.5)
    } else if invitation == .accepted {
      v.cue = min(24, v.cue + Float(dt))
    }
    if stage == 1 && line.isEmpty {
      if invitation == .listening {
        line =
          suggestion.isEmpty ? "I know that tune. It usually goes a little farther." : suggestion
      }
      if invitation == .accepted && v.cue > 19.1 {
        line = suggestion.isEmpty ? "There. Did you see how far it went?" : suggestion
      }
    }
    let follow: Float = invitation == .asking && v.cue > 6 && v.cue < 14 && !still ? 0.84 : 0
    v.closeUp += (follow - v.closeUp) * (1 - exp(-Float(dt) * 1.8))
    v.emphasis = live ? 1 : 0
    let glance: Float = returning && elapsed - calfTime < 3 ? 1 : 0
    v.greeting += (glance - v.greeting) * (1 - exp(-Float(dt) * 5))
  }
  func poolNote(_ note: String) {
    guard let index = Int(note), (1...3).contains(index) else { return }
    if stage == 0 {
      surface.signature = Float(index - 1)
      queue(note)
      instruction = ["A ripple of jade.", "A glint of amber.", "A spark of sunlight."][index - 1]
    } else if invitation == .listening && abs(surface.yaw) < 0.61 {
      invitation = .accepted
      line = ""
      instruction = ""
      surface.cue = 18
      queue(note)
      direct("answer")
      NSLog("Elara • answer %@ %.3f", note, elapsed)
    }
  }
  func inspectWork(_ note: String) {
    guard let id = Int(note), (1...3).contains(id) else { return }
    instruction =
      [
        "The carved wake ends at a bare patch of stone.",
        "Two chisel marks sit side by side. The third is only chalk.",
        "A little piece of marble waits by the bench.",
      ][id - 1]
    queue(["h", "tt-", "t"][id - 1])
    surface.yaw = [-0.23, 0, 0.29][id - 1]
  }
  func playTake() {
    surface.takeTime = 0
    guide?.stop()
    guard let url = Bundle.main.url(forResource: "Echo.Actor", withExtension: "wav") else { return }
    guide = try? AVAudioPlayer(contentsOf: url)
    guide?.volume = mute ? 0 : Float(volume)
    guide?.play()
  }
  /// Drive the real chapter controls and audio while the separate load runner owns the workers.
  func measure() async {
    let start = CACurrentMediaTime()
    let duration = ProcessInfo.processInfo.environment["SOAK"] == "yes" ? 1210.0 : 128.0
    let lock = NSLock()
    print(
      "D,\(surface.window?.screen?.maximumFramesPerSecond ?? 0),\(surface.drawableSize),\(surface.device!.name),\(start)"
    )
    surface.trace = { row in
      lock.lock()
      print(row)
      lock.unlock()
    }
    var last = -3.0
    var n = 0
    while CACurrentMediaTime() - start < duration {
      let t = CACurrentMediaTime() - start
      if !busy && state != nil && t - last > 0.68 {
        let now = CACurrentMediaTime()
        if goal == nil {
          if stage == 1 && invitation == .asking {
            turn(Float(sin(t * 2)) * 0.04)
          } else if stage == 1 && invitation == .listening {
            press("3")
          } else if stage == 1 && surface.cue < 23 {
            turn(0.01)
          } else if (stage == 5 || stage == 7) && near {
            press(String(phrase[phrase.index(phrase.startIndex, offsetBy: input.count)]))
          } else if stage == 9 {
            if n % 4 == 0 { go([Float(12), 0, -12, 0][(n / 4) % 4]) } else { press("r") }
            n += 1
          } else {
            press(" ")
          }
        } else {
          turn(Float(sin(t)) * 0.036)
          if stage == 9 { press("r") }
        }
        print(
          "I,\(now),\(CACurrentMediaTime()),\(stage),\(sound.healthy),\(surface.cue),\(revision)")
        last = t
      }
      try? await Task.sleep(nanoseconds: 35_000_000)
    }
    print("END,\(stage),\(sound.healthy)")
    fflush(stdout)
    exit(stage == 9 && sound.healthy ? 0 : 42)
  }
}
