import SwiftUI

extension EchoChapter {
  var atelier: Bool {
    CommandLine.arguments.contains("--live-layers")
      && !CommandLine.arguments.contains("--weave-story")
  }
  func openAtelier() {
    surface.position = 0
    surface.target = 0
    surface.range = 5.8
    surface.phase = 2
    surface.layers?.changed = { [weak self] n, op, names in
      guard let self else { return }
      layerNames = names
      revision = n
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
    guard !working || op == "cancel" else { return }
    let p = Process()
    p.executableURL = home.appendingPathComponent("_runtime/research/bin/python")
    p.currentDirectoryURL = FileManager.default.homeDirectoryForCurrentUser.appendingPathComponent(
      ".codex/worktrees/titan12a/finalverse")
    p.arguments = ["-m", "tools.echo.layers", op]
    p.environment = [
      "HOME": FileManager.default.homeDirectoryForCurrentUser.path,
      "PATH": "/opt/homebrew/bin:/usr/bin:/bin:/usr/sbin:/sbin", "PYTHONDONTWRITEBYTECODE": "1",
      "OLLAMA_HOST": "127.0.0.1:11434",
    ]
    let taskID = UUID()
    layerTask = taskID
    working = true
    progress = op == "live" ? "Reviewing with Ollama and building in Blender…" : "Preparing layers…"
    p.terminationHandler = { [weak self] proc in
      DispatchQueue.main.async { [weak self] in
        guard let self, self.layerTask == taskID else { return }
        self.working = false
        self.progress =
          proc.terminationStatus == 0
          ? (op == "cancel" ? "Cancelled" : "Ready")
          : "Build stopped. Last verified layers retained."
      }
    }
    do { try p.run() } catch {
      working = false
      progress = "The local worker could not start."
    }
  }
  @available(macOS 15.0, *)
  func proveLayers() async {
    guard let path = ProcessInfo.processInfo.environment["ECHO_OUTPUT"],
      path.hasPrefix(home.path + "/_evidence/TITAN-12A/")
    else { exit(70) }
    func wait(_ ms: Int) async { try? await Task.sleep(nanoseconds: UInt64(ms) * 1_000_000) }
    await wait(1400)
    guard let w = surface.window, revision > 0 else { exit(71) }
    do {
      for op in ["clear", "live", "rollback", "rollback"] {
        let r = revision
        commission(op)
        for _ in 0..<1000 {
          if !working && revision > r { break }
          await wait(100)
        }
        guard !working, revision > r else { exit(73) }
        await wait(580)
        try await echoShot(w, path + "/layer-\(revision).png")
        if op == "live" && layerNames.count != 4 { exit(74) }
      }
      exit(0)
    } catch { exit(75) }
  }
}

extension EchoView {
  var atelierBar: some View {
    VStack {
      HStack {
        Text("F I N A L V E R S E").font(.system(size: 12, weight: .bold))
        Text("  /  Live atelier").font(.system(size: 22, design: .serif))
        Spacer()
        Text("LOCAL PREVIEW     •     R\(game.revision)").font(.caption.monospaced())
      }.padding(24)
      Spacer()
      HStack {
        ForEach(["stonework", "workbench", "wildflowers", "willow"], id: \.self) { name in
          Label(
            name.capitalized,
            systemImage: game.layerNames.contains(name) ? "checkmark.circle.fill" : "circle"
          )
          .foregroundStyle(game.layerNames.contains(name) ? Color.mint : .white)
        }
      }.font(.system(size: 14, weight: .medium))
      Text(game.progress).font(.system(size: 19, design: .serif))
      HStack {
        if game.working {
          ProgressView().controlSize(.small)
          chip("Cancel remaining") { game.commission("cancel") }
        } else {
          chip("Build with Ollama", lit: true) { game.commission("live") }
          chip("Clear layers") { game.commission("clear") }
          chip("Undo last change") { game.commission("rollback") }.disabled(game.revision == 0)
        }
        chip("Pool") { game.go(-12) }
        chip("Workshop") { game.go(0) }
        chip("Grove") { game.go(12) }
      }.padding(.bottom, 22)
    }
  }
}
