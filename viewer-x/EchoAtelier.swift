import SwiftUI

extension EchoChapter {
  var atelier: Bool {
    CommandLine.arguments.contains("--live-layers")
      && !CommandLine.arguments.contains("--weave-story")
  }
  func openAtelier() {
    surface.position = 12
    surface.target = 12
    surface.range = 5.5
    surface.phase = 6
    surface.bloom = 1
    surface.layers?.changed = { [weak self] n, op, names in
      guard let self else { return }
      layerNames = names
      revision = n
      selection = op
      NSLog("Flip %d • %@ • %@ • %.3f", n, op, names.joined(separator: " "), CACurrentMediaTime())
    }
    surface.key = { [weak self] key in
      guard let self else { return }
      if ["a", "d", "w", "s", "q", "e"].contains(key) { self.press(key) }
    }
    if #available(macOS 15.0, *), CommandLine.arguments.contains("--layer-proof") {
      Task { await proveLayers() }
    }
  }
  func commission(_ op: String) {
    guard !working || ["cancel", "freeze"].contains(op) else { return }
    let p = Process()
    p.executableURL = home.appendingPathComponent("_runtime/research/bin/python")
    p.currentDirectoryURL = FileManager.default.homeDirectoryForCurrentUser.appendingPathComponent(
      ".codex/worktrees/titan12b/finalverse")
    p.arguments = ["-m", "tools.resonance.studio", op, surface.position > 9 ? "grove" : "workshop"]
    p.environment = [
      "HOME": FileManager.default.homeDirectoryForCurrentUser.path,
      "PATH": "/opt/homebrew/bin:/usr/bin:/bin:/usr/sbin:/sbin",
      "PYTHONDONTWRITEBYTECODE": "1", "OLLAMA_HOST": "127.0.0.1:11434",
    ]
    let id = UUID()
    layerTask = id
    working = true
    progress = op == "live" ? "Checking the view with local Ollama…" : "Preparing \(op)…"
    let result = Pipe()
    p.standardOutput = result
    p.terminationHandler = { [weak self] proc in
      let data = result.fileHandleForReading.readDataToEndOfFile()
      let last = String(decoding: data, as: UTF8.self).split(separator: "\n").last.map(String.init)
      DispatchQueue.main.async { [weak self] in
        guard let self, self.layerTask == id else { return }
        self.working = false
        if proc.terminationStatus == 0 {
          self.progress =
            (op == "live" ? last : nil)
            ?? (op == "export"
              ? "Saved Atelier.recipe.json in the 12B folder" : "Ready · \(op.capitalized)")
          if op == "freeze" || op == "resume" { self.hold = op == "freeze" }
        } else {
          self.progress = "No change available. The last complete view is still here."
        }
      }
    }
    if op == "study" || op == "live" {
      Task { [weak self] in
        let start = CACurrentMediaTime()
        while let self, self.layerTask == id && self.working {
          try? await Task.sleep(nanoseconds: 1_000_000_000)
          guard self.working && self.layerTask == id else { return }
          self.progress =
            "\(op=="live" ? "Local direction":"Building study")   ·   \(Int(CACurrentMediaTime()-start)) s / 900 s    ·    \(self.selection.capitalized)"
        }
      }
    }
    do { try p.run() } catch {
      working = false
      progress = "The local builder is unavailable."
    }
  }
  @available(macOS 15.0, *)
  func proveLayers() async {
    guard let path = ProcessInfo.processInfo.environment["ECHO_OUTPUT"],
      path.hasPrefix(home.path + "/_evidence/TITAN-12B/")
    else { exit(70) }
    func wait(_ ms: Int) async { try? await Task.sleep(nanoseconds: UInt64(ms) * 1_000_000) }
    await wait(1400)
    guard let w = surface.window, revision > 0 else { exit(71) }
    do {
      for op in ["clear", "pin", "study", "compare", "compare", "leaves", "undo", "clear"] {
        let r = revision
        commission(op)
        for _ in 0..<1400 {
          if !working && revision > r { break }
          await wait(100)
        }
        guard !working, revision > r else { exit(73) }
        await wait(550)
        try await echoShot(w, path + "/layer-\(revision).png")
        if op == "study" && !layerNames.contains("sprays") { exit(74) }
      }
      exit(0)
    } catch { exit(75) }
  }
}
extension EchoView {
  var atelierBar: some View {
    VStack(spacing: 11) {
      HStack {
        Text("F I N A L V E R S E").font(.system(size: 12, weight: .bold))
        Text(" /  Living Atelier").font(.system(size: 22, design: .serif))
        Spacer()
        Label("Character locked", systemImage: "lock.fill").font(.caption)
        Text("  R\(game.revision)  ·  \(game.selection.uppercased())").font(.caption.monospaced())
        chip(game.hold ? "Resume" : "Freeze", lit: game.hold) {
          game.commission(game.hold ? "resume" : "freeze")
        }
      }.padding(.horizontal, 23).padding(.top, 15)
      Spacer()
      Text(game.progress).font(.system(size: 17, design: .serif)).lineLimit(2)
      HStack {
        chip("Whisperwood") { game.go(12) }
        chip("Workshop") { game.go(0) }
        if game.working {
          ProgressView().controlSize(.small)
          chip("Stop builders") { game.commission("cancel") }
        } else {
          chip("Direct with Ollama", lit: true) { game.commission("live") }.disabled(game.hold)
          chip("Build study") { game.commission("study") }.disabled(game.hold)
          chip("Pin") { game.commission("pin") }
          chip("Compare") { game.commission("compare") }
          chip("Only leaves") { game.commission("leaves") }.disabled(
            !game.layerNames.contains("sprays"))
          chip("Undo") { game.commission("undo") }
          chip("Export") { game.commission("export") }
        }
      }
      Text(
        "Last light before nightfall   ·   Protect the silhouette   ·   Two builders   ·   15 min   ·   12 attempts   ·   3 per layer"
      ).font(.caption)
    }.padding(.bottom, 13)
  }
}
