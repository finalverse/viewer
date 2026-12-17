#if PRAXIS_TEST
  import Foundation
  @main struct PrivateTest {
    @MainActor static func main() async throws {
      let s = OperatorSession()
      let root = FileManager.default.homeDirectoryForCurrentUser.appendingPathComponent(
        "FinalProjects/_workspace/praxis/" + s.directory)
      try FileManager.default.createDirectory(at: root, withIntermediateDirectories: false)
      defer { try? FileManager.default.removeItem(at: root) }
      @MainActor func wait(_ label: String) async throws {
        let start = Date()
        while s.busy && Date().timeIntervalSince(start) < 40 {
          try await Task.sleep(nanoseconds: 20_000_000)
        }
        guard !s.busy, s.message.isEmpty, let d = s.data else {
          throw CocoaError(.fileReadCorruptFile)
        }
        print(
          label, Date().timeIntervalSince(start), d.state.world, d.state.revision, d.state.edition,
          d.state.scope, d.state.suggest, s.answer)
      }
      s.send("inspect")
      try await wait("inspect")
      let initial = s.data!.state
      precondition(initial.revision == 1 && initial.suggest == "East")
      s.send("prepare", text: "test", op: "design", target: "East")
      try await wait("preview")
      s.send("cancel")
      try await wait("cancel")
      precondition(s.pending == nil && s.data!.state.head == initial.head)
      s.send("prepare", text: "parcel", op: "observe", target: 2)
      try await wait("scenario")
      s.send("commit")
      try await wait("admit")
      precondition(s.data!.state.head == initial.head && s.data!.state.suggest == "West")
      s.send("ask", page: 2, text: "Compare desk lamp placements and recommend one for reading.")
      try await wait("inference")
      s.send("prepare", text: "changed", op: "design", target: "West")
      try await wait("adapt")
      s.send("commit")
      try await wait("save")
      s.send("inspect")
      try await wait("reopen")
      precondition(s.data!.state.edition == "West" && s.data!.state.revision == 2)
      s.send("prepare", text: "restore", op: "design", target: "Original")
      try await wait("restore")
      s.send("commit")
      try await wait("restored")
      precondition(
        s.data!.state.edition == "Original" && s.data!.state.revision == 3
          && s.data!.observations == 1)
      print("PASS synthetic actor, disposable edition")
    }
  }
#endif
