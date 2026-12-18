import AVFoundation
import GameController
import MetalKit
import SwiftUI

struct EchoState: Decodable {
  struct Beat: Decodable {
    let speaker, line, action, cue: String
    let x: Float
  }
  struct Story: Decodable {
    let beats: [Beat]
    let River, Stars, material: String
    let notes: [String]
  }
  struct Deed: Decodable {
    let head, id, motif, patch: String
    let revision: Int
  }
  struct Voice: Decodable {
    let line: String
    let valid: Bool
  }
  struct Civic: Decodable {
    let head, worker, work: String
    let tick, completed, reserved, available, spent: Int
    let turns: [String: Int]
  }
  let civic: Civic
  let actor, world, head, edition, motif, phrase, patch: String
  let stage, revision: Int
  let revoked: Bool
  let story: Story
  let deed: Deed?
  let voice: Voice?
}

@MainActor final class EchoChapter: ObservableObject {
  let surface = EchoSurface(
    frame: NSRect(x: 0, y: 0, width: 1184, height: 666), device: MTLCreateSystemDefaultDevice())
  let sound = EchoScore()
  @Published var invitation = Invitation.silent
  var directionID = UUID(), director: Process?, suggestion = ""
  var guide: AVAudioPlayer?
  @Published var hiddenHUD = false
  let home = FileManager.default.homeDirectoryForCurrentUser.appendingPathComponent("FinalProjects")
  var root: URL { home.appendingPathComponent("_workspace/titan12c") }
  @Published var state: EchoState?
  @Published var busy = false
  @Published var journal = false
  @Published var pause = false
  @Published var mute = false
  @Published var still = false
  @Published var confirm = false
  @Published var forget = false
  @Published var detail = false
  @Published var instruction = ""
  @Published var input = ""
  @Published var caption = ""
  @Published var selected = "River"
  @Published var line = ""
  @Published var volume = 0.52
  @Published var near = false
  @Published var place = ""
  @Published var live = false
  var stage: Int { state?.stage ?? 0 }
  var returning = false
  var page: Int { returning ? 10 : stage }
  var beat: EchoState.Beat? { state?.story.beats[page] }
  var preview: String {
    selected == "River" ? state?.story.River ?? "123" : state?.story.Stars ?? "321"
  }
  var phrase: String { stage == 4 ? preview : state?.phrase ?? "" }
  var sequence: String {
    phrase.map { ($0 == "1" ? "●" : $0 == "2" ? "◆" : "✦") }.joined(separator: "   ")
  }
  var goal: Float?
  var timeline = [(Double, Character, Float)]()
  var elapsed = 0.0, lastPulse = -2.0
  var session = UUID()
  var player = "owner"
  var reader: Process?
  @Published var revision = 0
  @Published var layerNames = [String]()
  @Published var progress = "Drag to orbit. Build a layer or step back one revision."
  @Published var working = false
  @Published var hold = false
  @Published var selection = "Original"
  var layerTask = UUID()
  var started = false
  var automation: Bool {
    player.hasPrefix("test-") && CommandLine.arguments.contains("--echo-review")
  }
  var variant: Bool { automation && player.hasPrefix("test-art-") }
  var pointer: URL { root.appendingPathComponent("active-telling") }
  func begin() {
    guard !started else { return }
    started = true
    do {
      if CommandLine.arguments.contains("--echo-review") {
        guard let name = ProcessInfo.processInfo.environment["ECHO_GUEST"], name.hasPrefix("test-")
        else { throw CocoaError(.fileReadUnknown) }
        player = name
      } else if FileManager.default.fileExists(atPath: pointer.path) {
        player = try String(contentsOf: pointer, encoding: .utf8)
        guard player.hasPrefix("owner-"), UUID(uuidString: String(player.dropFirst(6))) != nil
        else { throw CocoaError(.fileReadCorruptFile) }
      }
      let large = CommandLine.arguments.contains("--echo-4k")
      try surface.prepare(
        large ? CGSize(width: 3840, height: 2160) : CGSize(width: 1920, height: 1080))
      surface.key = { [weak self] key in self?.press(key) }
      surface.drag = { [weak self] delta in self?.turn(-delta * 0.006) }
      surface.clock = { [weak self] dt in self?.advance(dt) }
      hold = FileManager.default.fileExists(
        atPath: root.appendingPathComponent("layers/frozen").path)
      if portrait {
        surface.studio = true
        surface.closeUp = 1
        surface.range = 5.5
        surface.yaw = -0.063
        playTake()
        return
      }
      if atelier {
        openAtelier()
        return
      }
      if #available(macOS 15.0, *), automation, !measuring {
        surface.trace = { row in
          if row.hasPrefix("P,") || row.hasPrefix("S,") || row.hasPrefix("K,") {
            NSLog("Frame %@", row)
          }
        }
        if CommandLine.arguments.contains("--echo-still") {
          still = true
          surface.still = true
        }
        Task { await self.walk() }
      }
      if let layers = surface.layers {
        layers.changed = { [weak self] n, _, names in
          NSLog("Flip %d %.4f", n, CACurrentMediaTime())
          self?.revision = n
          self?.layerNames = names
        }
      }
      mute = CommandLine.arguments.contains("--echo-mute")
      sound.muted = mute
      sound.configure()
      if measuring { Task { await self.measure() } }
      send(open: true)
    } catch {
      instruction = "The private scene could not be verified. Reopen with the chapter launcher."
    }
  }
  func send(_ action: String? = nil, open: Bool = false) {
    guard !busy else { return }
    let recall = action == "recall"
    if !recall {
      busy = true
      reader?.terminateIfRunning()
      reader = nil
      session = UUID()
    }
    let token = session
    let proc = Process()
    let stdin = Pipe()
    let stdout = Pipe()
    var body = [String: Any]()
    if let a = action, let s = state {
      body = [
        "actor": s.actor, "world": s.world, "head": s.head, "edition": s.edition,
        "revision": s.revision, "x": surface.position, "z": surface.range, "action": a,
      ]
    }
    proc.executableURL = home.appendingPathComponent("_runtime/research/bin/python")
    proc.currentDirectoryURL = FileManager.default.homeDirectoryForCurrentUser
      .appendingPathComponent(".codex/worktrees/titan12c/finalverse")
    proc.environment = [
      "HOME": FileManager.default.homeDirectoryForCurrentUser.path,
      "PATH": "/opt/homebrew/bin:/usr/bin:/bin:/usr/sbin:/sbin", "PYTHONDONTWRITEBYTECODE": "1",
      "OLLAMA_HOST": "127.0.0.1:11434",
    ]
    proc.arguments = ["-m", "tools.echo.legend", player, variant ? "variant" : "base"]
    proc.standardInput = stdin
    proc.standardOutput = stdout
    if recall { reader = proc }
    do {
      try proc.run()
      stdin.fileHandleForWriting.write(try JSONSerialization.data(withJSONObject: body))
      try stdin.fileHandleForWriting.close()
    } catch {
      busy = false
      instruction = "The story worker is unavailable. Please reopen."
      return
    }
    DispatchQueue.global().async {
      let data = stdout.fileHandleForReading.readDataToEndOfFile()
      proc.waitUntilExit()
      let decoded = try? JSONDecoder().decode(EchoState.self, from: data)
      DispatchQueue.main.async {
        guard self.session == token else { return }
        if recall {
          self.reader = nil
          if let s = decoded, s.head == self.state?.head, s.actor == self.state?.actor,
            let v = s.voice, self.returning
          {
            self.line = v.line
            self.live = v.valid
            NSLog("Echo recall validated %d • %@", v.valid ? 1 : 0, v.line)
          }
          return
        }
        self.busy = false
        guard let s = decoded else {
          self.instruction = "No verified response. Close and reopen to check the saved chapter."
          return
        }
        self.stopDirection()
        guard s.civic.head == s.head, s.civic.completed == s.stage,
          s.civic.spent + s.civic.reserved + s.civic.available == 56
        else {
          self.instruction = "The settlement needs a verified world snapshot."
          return
        }
        self.state = s
        self.surface.civicStage = Float(s.civic.completed)
        if open { self.surface.projects = self.surface.civicStage }
        NSLog("Civic %@ • %@ • stage %d", s.civic.worker, s.civic.work, s.stage)
        if open {
          self.invitation = .silent
          self.surface.cue = -1
          self.surface.signature = 0
        }
        if s.stage > 1 { self.invitation = .silent }
        self.returning = s.stage == 9 && s.deed != nil && (open || self.returning)
        self.live = false
        self.line = ""
        self.input = ""
        self.instruction = ""
        let v = self.surface
        v.phase = self.page
        v.melody = s.motif == "River" ? 1 : s.motif == "Stars" ? 2 : 0
        v.iris = s.story.material == "iris"
        v.target = self.beat!.x
        if open {
          v.position = v.target
          v.yaw = 0
          v.range = 5.5
          self.goal = nil
        }
        self.sound.shade = s.stage == 7
        self.updatePlace()
        if self.page == 4 {
          self.queue("12-")
        } else if self.stage == 0 {
          self.queue("1-")
        } else if self.stage == 1 {
          self.invite()
        } else {
          self.replay()
        }
        if self.returning {
          self.line =
            s.motif == "River"
            ? "I kept your river note. See the little blue wake?"
            : "One star for this little one. I kept your high note."
          if !CommandLine.arguments.contains("--echo-offline") { self.send("recall") }
        }
        NSLog("Echo %@ R%d %@ %@", self.player, s.revision, s.motif, s.head)
      }
    }
  }
  func newTelling() {
    guard !busy else { return }
    let id = "owner-" + UUID().uuidString
    if !automation {
      do { try Data(id.utf8).write(to: pointer, options: .atomic) } catch {
        instruction = "Could not open a new telling."
        return
      }
    }
    player = automation ? "test-" + UUID().uuidString : id
    returning = false
    state = nil
    journal = false
    confirm = false
    send(open: true)
  }
  var calfTime = -12.0
  func queue(_ track: String) {
    timeline.removeAll()
    caption = ""
    for (i, ch) in track.enumerated() { timeline.append((elapsed + Double(i) * 0.56, ch, 0)) }
  }
  func replay() {
    if portrait {
      playTake()
      return
    }
    if page == 1 {
      invite()
      return
    }
    guard let b = beat else { return }
    switch b.cue {
    case "question": queue("12-")
    case "hammer": queue("tt-")
    case "preview": queue(phrase)
    case "shade": queue("h-" + phrase)
    case "bloom": queue("b" + phrase)
    case "duet":
      input = ""
      timeline = phrase.enumerated().map { (elapsed + Double($0.offset) * 0.56, $0.element, 0.75) }
    default: queue("ttth")
    }
  }
  func updatePlace() {
    let x = surface.position
    let here = abs(x - surface.target) < 1.53 && surface.range <= 6.5
    let loc =
      x < -9
      ? "Memory Grotto"
      : x < -3
        ? "Plaza of Echoes"
        : x < 3 ? "Weaver’s Landing" : x < 9 ? "River path" : "Whisperwood Grove"
    if near != here { near = here }
    if loc != place { place = loc }
    sound.location(x)
  }
  var held = Set<Int>()
  func advance(_ dt: Double) {
    elapsed += dt
    perform(dt)
    if portrait { return }
    if !atelier, let pad = GCController.controllers().first?.extendedGamepad {
      for (index, binding) in [
        (pad.buttonA, " "), (pad.buttonB, "1"), (pad.buttonX, "2"), (pad.buttonY, "3"),
        (pad.leftShoulder, "r"), (pad.rightShoulder, "j"), (pad.dpad.left, "1"),
        (pad.dpad.right, "2"),
      ].enumerated() {
        let (button, k) = binding
        if button.isPressed {
          if held.insert(index).inserted { press(k) }
        } else {
          held.remove(index)
        }
      }
      if abs(pad.leftThumbstick.xAxis.value) > 0.15 {
        move(pad.leftThumbstick.xAxis.value * Float(dt) * 3)
      }
      if abs(pad.rightThumbstick.xAxis.value) > 0.15 {
        turn(pad.rightThumbstick.xAxis.value * Float(dt))
      }
    }
    if let t = goal {
      let d = t - surface.position
      let step = Float(dt) * 1.48
      if abs(d) < step {
        surface.position = t
        goal = nil
      } else {
        surface.position += (d.sign == .minus ? -step : step)
      }
      updatePlace()
    }
    while let (time, ch, pan) = timeline.first, time <= elapsed {
      timeline.removeFirst()
      if ch != "-" {
        if pan < -0.8 { calfTime = elapsed }
        sound.play(ch, pan: pan)
        if measuring { print("A,\(CACurrentMediaTime()),\(elapsed),\(ch),\(sound.healthy)") }
        if automation {
          NSLog(
            "Cue %@ %.6f %.6f %.6f %d", String(ch), time, elapsed, CACurrentMediaTime(), revision)
        }
        lastPulse = elapsed
      }
      let names: [Character: String] = [
        "1": "●   Pool", "2": "◆   Leaf", "3": "✦   Star", "-": "·  ·  ·    A missing beat",
        "a": "Sprite   ·   First ripple", "c": "Sprite   ·   Second ripple",
        "f": "Elara   ·   Low flute", "g": "Elara   ·   High flute", "t": "Chisel", "b": "Blossom",
        "h": "Whale song",
      ]
      caption =
        (pan > 0 ? "Anya   " : pan < -0.8 ? "Calf   " : pan < 0 ? "Lumi   " : "")
        + (names[ch] ?? "")
    }
    if timeline.isEmpty && elapsed - lastPulse > 2.2 && !caption.isEmpty { caption = "" }
    surface.calf = still ? 0 : max(0, 1 - Float(elapsed - calfTime) * 2.2)
    surface.protectFocus =
      busy || journal || !timeline.isEmpty || elapsed - lastPulse < 0.34 || !input.isEmpty
    surface.health = atelier || sound.healthy
    surface.pulse = still ? 0 : max(0, 1 - Float(elapsed - lastPulse) * 3)
  }
  func turn(_ d: Float) { surface.yaw = max(-0.81, min(0.81, surface.yaw + d)) }
  func move(_ dx: Float) {
    goal = nil
    surface.position = max(-14, min(14, surface.position + dx))
    updatePlace()
  }
  func go(_ x: Float) {
    if stage == 1 && abs(x + 12) > 1 { interrupt() }
    goal = x
    instruction = ""
  }
  func answer(_ k: String) {
    guard !busy, near, goal == nil else { return }
    if stage <= 1 {
      poolNote(k)
      return
    }
    if stage == 2 {
      inspectWork(k)
      return
    }
    if returning && state?.deed != nil {
      guard !timeline.contains(where: { $0.2 < -0.8 }) else { return }
      timeline = [(elapsed, Character(k), -0.45)]
      input += k
      if !phrase.hasPrefix(input) { input = "" }
      if input == phrase {
        input = ""
        timeline.append((elapsed + 0.56, "h", -0.9))
      }
    } else if stage == 4 {
      if k == "1" || k == "2" {
        selected = k == "1" ? "River" : "Stars"
        replay()
      }
    } else if stage == 5 || stage == 7 {
      instruction = ""
      queue(k)
      input += k
      if !phrase.hasPrefix(input) {
        input = ""
        instruction = "A different sound. Try again, from the first symbol."
        return
      }
      if input == phrase { send(input) }
    } else {
      queue(k)
    }
  }
  func act() {
    guard let b = beat, !busy, !journal else { return }
    if !near || goal != nil {
      go(b.x)
      return
    }
    switch page {
    case 1:
      if invitation == .interrupted {
        if abs(surface.yaw) > 0.6 { surface.yaw = 0 }
        invite()
      } else if invitation == .accepted {
        send("act")
      } else if invitation == .listening {
        poolNote("3")
      }
    case 4: send(selected)
    case 5, 7: instruction = "Choose each symbol. Take as long as you like."
    case 9: NSApp.terminate(nil)
    case 10: replay()
    default: send("act")
    }
  }
  func press(_ k: String) {
    if k == "h" {
      hiddenHUD.toggle()
      return
    }
    if k == "x" {
      interrupt()
      return
    }
    if k == "u" && !offline {
      commission("undo")
      return
    }
    if k == "p" {
      pause.toggle()
      sound.pause(pause)
      if portrait { if pause { guide?.pause() } else { guide?.play() } }
      surface.frozen = pause
      return
    }
    if pause { return }
    if k == "m" {
      mute.toggle()
      sound.muted = mute
      guide?.volume = mute ? 0 : Float(volume)
      return
    }
    if k == "j" || k == "\u{1b}" {
      journal.toggle()
      return
    }
    if k == "r" {
      replay()
      return
    }
    guard !journal else { return }
    switch k {
    case "a": move(-0.24)
    case "d": move(0.24)
    case "w", "s":
      surface.range = min(6.5, max(3.45, surface.range + (k == "w" ? -0.19 : 0.19)))
      updatePlace()
    case "q", "e": turn(k == "q" ? -0.06 : 0.06)
    case "1", "2", "3": answer(k)
    case " ", "\r": act()
    case "f":
      if stage == 3 {
        go(-6)
        instruction = "Anya will wait. Return when you’re ready."
      }
    default: break
    }
  }
}
extension Process { fileprivate func terminateIfRunning() { if isRunning { terminate() } } }
