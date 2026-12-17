import MetalKit
import SwiftUI

struct LabState: Decodable {
  let world, head, evidence, edition, suggest: String
  let revision, scope: Int
}
struct LabResponse: Decodable {
  let state: LabState
  let token, answer: String?
  let timeline: [String]
  let observations: Int
}
struct Review {
  let token, operation, title: String
}
final class OperatorSession: ObservableObject {
  @Published var data: LabResponse?
  @Published var pending: Review?
  @Published var busy = false
  @Published var message = ""
  @Published var answer = ""
  @Published var opened = 0
  #if PRAXIS_TEST
    let testID = UUID().uuidString.lowercased()
    var directory: String { "praxis-test-" + testID }
  #else
    let fixture: String? =
      CommandLine.arguments.contains("--praxis-walk") && !PraxisRoute.enabled
      ? UUID().uuidString.lowercased() : nil
    var directory: String { fixture.map { "praxis-test-" + $0 } ?? "review" }
  #endif
  private var job: Process?
  func stopQuestion() {
    if let p = job, p.isRunning { p.terminate() }
    job = nil
    busy = false
    answer = "Question cancelled."
  }
  func send(_ action: String, page: Int = 0, text: String = "", op: String = "", target: Any = 0) {
    guard !busy else { return }
    var input: [String: Any] = ["action": action]
    if action == "ask" {
      input["question"] = text
      input["page"] = page
      answer = ""
    }
    if action == "prepare" {
      guard let s = data?.state else { return }
      input["request"] =
        [
          "id": UUID().uuidString.lowercased(), "op": op, "target": target,
          "world": s.world, "head": s.head, "evidence": s.evidence,
        ] as [String: Any]
    }
    let home = FileManager.default.homeDirectoryForCurrentUser
    let base = home.appendingPathComponent("FinalProjects")
    if action == "cancel" || action == "commit" {
      guard let proposal = pending else { return }
      input["token"] = proposal.token
      if action == "commit" {
        let file = base.appendingPathComponent(
          "_workspace/praxis/" + directory + "/praxis-private/local.key")
        guard let key = try? Data(contentsOf: file), key.count == 32 else {
          message = "Missing operator identity"
          return
        }
        input["credential"] = key.map { String(format: "%02x", $0) }.joined()
        input["decision"] = [
          "operation": proposal.operation, "actor": "local-owner", "confirm": proposal.token,
        ]
      }
    }
    busy = true
    message = ""
    let p = Process()
    if action == "ask" { job = p }
    let pipe = Pipe()
    let reply = Pipe()
    p.executableURL = base.appendingPathComponent("_runtime/research/bin/python")
    let study = Bundle.main.url(forResource: "lens", withExtension: "json") != nil
    p.currentDirectoryURL = home.appendingPathComponent(
      study ? ".codex/worktrees/praxis11b/finalverse" : ".codex/worktrees/praxis/finalverse")
    if study {
      p.environment = ProcessInfo.processInfo.environment.merging(["PRAXIS_STUDY": "1"]) { _, new in
        new
      }
    }
    #if PRAXIS_TEST
      p.arguments = ["-m", "tools.praxis.probe", testID]
    #else
      p.arguments = fixture.map { ["-m", "tools.praxis.probe", $0] } ?? ["-m", "tools.praxis.api"]
    #endif
    p.standardInput = pipe
    p.standardOutput = reply
    p.standardError = FileHandle.nullDevice
    let packet = try? JSONSerialization.data(withJSONObject: input)
    DispatchQueue.global(qos: .userInitiated).async {
      var result: LabResponse?
      do {
        try p.run()
        try pipe.fileHandleForWriting.write(contentsOf: packet ?? Data())
        try pipe.fileHandleForWriting.close()
        let bytes = reply.fileHandleForReading.readDataToEndOfFile()
        p.waitUntilExit()
        if p.terminationStatus == 0 {
          result = try JSONDecoder().decode(LabResponse.self, from: bytes)
        }
      } catch {}
      let value = result
      DispatchQueue.main.async {
        if action == "ask" && self.job !== p { return }
        self.busy = false
        self.job = nil
        guard let v = value else {
          self.message = "Request unavailable or stale. Refresh before retrying."
          self.pending = nil
          return
        }
        self.data = v
        if let a = v.answer {
          self.answer = a
          return
        }
        self.pending = v.token.map { Review(token: $0, operation: op, title: text) }
        if ["commit", "inspect", "cancel"].contains(action) {
          self.opened += 1
          self.answer = ""
        }
      }
    }
  }
  var asking: Bool { job != nil }
}
