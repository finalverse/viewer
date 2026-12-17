import CoreMedia
import ScreenCaptureKit
import SwiftUI

@available(macOS 15.0, *)
private final class WindowMovie: NSObject, SCRecordingOutputDelegate {
  var finished = false
  func recordingOutputDidFinishRecording(_ output: SCRecordingOutput) {
    DispatchQueue.main.async { self.finished = true }
  }
  func recordingOutput(_ output: SCRecordingOutput, didFailWithError error: Error) {
    NSLog("Movie failure %@", String(describing: error))
    exit(5)
  }
}

@MainActor final class PraxisWalk: ObservableObject {
  static let active = CommandLine.arguments.contains("--praxis-walk") && !PraxisRoute.enabled
  @Published var caption = "Checking capture and disposable edition"
  @Published var survey = false
  @Published var stage = 0
  let assistant = SurveyQuestion()
  private var started = false
  func run(_ lab: CaptureStudy, _ session: OperatorSession) async {
    guard Self.active, !started else { return }
    started = true
    guard #available(macOS 15.0, *), let id = session.fixture,
      let movie = ProcessInfo.processInfo.environment["PRAXIS_MOVIE"], movie.hasSuffix(".mov"),
      !FileManager.default.fileExists(atPath: movie)
    else { exit(3) }
    func sleep(_ ms: Int) async { try? await Task.sleep(nanoseconds: UInt64(ms) * 1_000_000) }
    func ready() async {
      for _ in 0..<750 {
        if !session.message.isEmpty || lab.failure {
          NSLog("Lab failure %@", session.message)
          exit(8)
        }
        if lab.renderer != nil && !session.busy && session.data != nil { return }
        await sleep(50)
      }
      exit(9)
    }
    func step(_ text: String, _ delay: Int = 1900) async {
      caption = text
      if let d = session.data {
        NSLog(
          "WALK %@ R%d %@ %@ %@ %@", text, d.state.revision, d.state.world, d.state.edition,
          d.state.head, d.state.evidence)
      }
      await sleep(delay)
    }
    do {
      let folder = FileManager.default.homeDirectoryForCurrentUser.appendingPathComponent(
        "FinalProjects/_workspace/praxis/praxis-test-" + id)
      try FileManager.default.createDirectory(
        at: folder, withIntermediateDirectories: false, attributes: [.posixPermissions: 0o700])
      session.send("inspect")
      await ready()
      guard
        let win = NSApp.windows.first(where: { $0.title == "Finalverse Viewer X" && $0.isVisible }),
        let screen = win.screen, let initial = session.data?.state, initial.revision == 1,
        initial.scope == 0
      else { exit(4) }
      let rect = screen.visibleFrame.insetBy(dx: 24, dy: 20)
      win.setFrame(rect, display: true)
      await sleep(900)
      let available = try await SCShareableContent.currentProcess
      guard
        let own = available.windows.first(where: {
          Int($0.windowID) == win.windowNumber && $0.owningApplication?.processID == getpid()
        })
      else { exit(4) }
      let filter = SCContentFilter(desktopIndependentWindow: own)
      let config = SCStreamConfiguration()
      config.width = Int(own.frame.width) * 2
      config.height = Int(own.frame.height) * 2
      config.minimumFrameInterval = CMTime(value: 1, timescale: 24)
      config.ignoreShadowsSingleWindow = true
      config.capturesAudio = false
      config.showsCursor = false
      let stream = SCStream(filter: filter, configuration: config, delegate: nil)
      let options = SCRecordingOutputConfiguration()
      options.outputURL = URL(fileURLWithPath: movie)
      let delegate = WindowMovie()
      let output = SCRecordingOutput(configuration: options, delegate: delegate)
      try stream.addRecordingOutput(output)
      try await stream.startCapture()
      await step("01    Original desk   /   Reconstructed from measured depth")
      for i in 0..<100 {
        let a = Float(i) * Float.pi / 50
        lab.settings.x = 0.012 * sin(a)
        lab.settings.zoom = 1 + 0.045 * (1 - cos(a))
        await sleep(20)
      }
      if lab.renderer?.lens != nil {
        lab.settings = CaptureSettings(mode: 3)
        await step("Source   /   withheld frame 708, for inspection only")
        lab.settings = CaptureSettings(appearance: 0)
        await step("Old fusion   /   identical camera")
        lab.settings = CaptureSettings()
        await step("Reprojection   /   training RGB on supported geometry")
        survey = true
        await step("Independent tabletop   /   original candidates")
        for i in 0...1 {
          stage = i
          await sleep(400)
          assistant.ask(i)
          for _ in 0..<400 {
            if !assistant.busy { break }
            await sleep(50)
          }
          guard !assistant.busy, !assistant.answer.isEmpty else { exit(21) }
          await step("Observed tabletop   /   " + assistant.answer, 2700)
        }
        stage = 2
        await step("Closer surfaces   /   inspect the physical overlap at L02", 3000)
        guard await assistant.verifyFixture() else { exit(22) }
        await step(
          "Disposable survey   /   Stale approval refused   ·   Restored R3 with both scans", 2700)
        survey = false
      }
      lab.settings = CaptureSettings(mode: 5)
      await step("02    Source support   /   Dark gaps remain unknown")
      lab.settings = CaptureSettings(shot: 1)
      await step("03    Earlier sweep   /   Insufficient evidence for a placement")
      lab.settings = CaptureSettings(lamp: 0, power: 1)
      caption = "04    Asking the local model to compare placements…"
      session.send(
        "ask", page: 0, text: "Compare desk lamp placements and recommend one for reading.")
      await ready()
      await step("04    " + session.answer, 2300)
      lab.settings.mode = 6
      await step("05    East   /   Direct fixture estimate only")
      lab.settings.mode = 2
      session.send(
        "prepare", text: "Preview East on the original desk.", op: "design", target: "East")
      await ready()
      await step("06    Preview East   /   No saved change")
      session.send("cancel")
      await ready()
      await sleep(300)
      guard session.data?.state.head == initial.head && session.pending == nil else { exit(12) }
      lab.settings = CaptureSettings(shot: 2, mode: 4)
      await step("07    Synthetic parcel   /   Amber rays are closer to the camera")
      session.send(
        "prepare", text: "Admit the authored parcel scenario only.", op: "observe", target: 2)
      await ready()
      await step("08    Evidence review   /   This does not place a lamp")
      session.send("commit")
      await ready()
      await sleep(350)
      guard session.data?.state.scope == 2 && session.data?.state.head == initial.head else {
        exit(13)
      }
      lab.settings = CaptureSettings(shot: 2, lamp: 0, power: 1)
      await step("09    East rejected   /   17 mm overlap with the parcel")
      caption = "10    Rechecking the same question with changed evidence…"
      session.send(
        "ask", page: 2, text: "Compare desk lamp placements and recommend one for reading.")
      await ready()
      lab.settings = CaptureSettings(shot: 2, lamp: 1, power: 1)
      await step("10    " + session.answer, 2300)
      session.send(
        "prepare", text: "Save West in the disposable edition.", op: "design", target: "West")
      await ready()
      await step("11    Separate design approval   /   Test operator only", 2500)
      session.send("commit")
      await ready()
      await sleep(350)
      guard let saved = session.data?.state, saved.edition == "West", saved.revision == 2 else {
        exit(14)
      }
      await step("12    West saved   /   Revision 2")
      // Each request starts a new coordinator process and reopens the Rust authority.
      session.data = nil
      lab.settings = CaptureSettings()
      caption = "13    Reopening the edition from disk in a new process…"
      await sleep(450)
      session.send("inspect")
      await ready()
      await sleep(300)
      guard session.data?.state.head == saved.head, session.data?.state.world == initial.world,
        session.data?.state.evidence == saved.evidence, lab.settings.lamp == 1
      else { exit(15) }
      await step("13    Reopened revision 2   /   Same world, head and evidence")
      lab.settings.lamp = -1
      session.send(
        "prepare", text: "Remove the virtual lamp in a new revision.", op: "design",
        target: "Original")
      await ready()
      await step("14    Review restoration   /   Keep the observation history")
      session.send("commit")
      await ready()
      await sleep(300)
      session.send("inspect")
      await ready()
      guard session.data?.state.revision == 3, session.data?.state.edition == "Original",
        session.data?.observations == 1, session.data?.timeline.count == 2
      else { exit(16) }
      await step("15    Restored at revision 3   /   Parcel evidence retained", 2300)
      lab.settings = CaptureSettings()
      await step("16    Original capture   /   Physical desk unchanged", 2100)
      try await stream.stopCapture()
      for _ in 0..<120 {
        if delegate.finished {
          NSLog("COMPLETE %@", id)
          exit(0)
        }
        await sleep(100)
      }
      exit(10)
    } catch {
      NSLog("Walk failure %@", String(describing: error))
      exit(7)
    }
  }
}
