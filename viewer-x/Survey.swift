import SwiftUI

// Read-only optical study. No coordinator credentials or MutSea calls.
struct SurveyRecord: Decodable {
  struct Sample: Decodable { let pixel: [Int], unsupported: Int, maxHole: Double }
  struct Ray: Decodable { let pixel: [Int], previous, current, height: Double }
  struct Site: Decodable {
    let id: String, before, after: Sample, status: String, nearRays: Int
    let witness: Ray?
  }
  let candidates: [Site], choice: String
  struct Verdict: Decodable { let model, validated: String, accepted: Bool }
  static func resource(_ name: String, _ hash: String) throws -> Data {
    guard let url = Bundle.main.resourceURL?.appendingPathComponent(name) else {
      throw LabError.invalid
    }
    return try ObservationPack.read(url, hash, 2_000_000)
  }
  static let record = try? JSONDecoder().decode(
    Self.self,
    from:
      resource("result.json", "96f9453bf930c06ad6392b2965dcdbfa58a7c47db2dbd146709775ba9dcafdc7"))
  static let photos: [NSImage?] = [
    ("original.png", "56472305afeb1af27767e36e6274125ad553c5d9e79d65497f2ec90fa2ad56d7"),
    ("later.png", "298eaeeaeb359764d7bf1435fe9ec08b274dda519e00c4e1742289f2d626ef9c"),
    ("change.png", "968cc6057515c1d6e527909e2677c12e6a42c9c629b5731ce9f982d4da7110ac"),
  ].map { name, hash in try? NSImage(data: resource(name, hash)) }
}

@MainActor final class SurveyQuestion: ObservableObject {
  @Published var answer = ""
  @Published var busy = false
  var active: Process?
  func stop() {
    if let p = active, p.isRunning { p.terminate() }
    active = nil
    busy = false
    answer = ""
  }
  func verifyFixture() async -> Bool {
    guard PraxisWalk.active else { return false }
    return await Task.detached {
      let p = Process()
      let output = Pipe()
      let home = FileManager.default.homeDirectoryForCurrentUser
      p.executableURL = home.appendingPathComponent("FinalProjects/_runtime/research/bin/python")
      p.currentDirectoryURL = home.appendingPathComponent(".codex/worktrees/praxis11b/finalverse")
      p.arguments = ["-m", "tools.praxis.table"]
      p.standardOutput = output
      do {
        try p.run()
        let data = output.fileHandleForReading.readDataToEndOfFile()
        p.waitUntilExit()
        guard p.terminationStatus == 0,
          let row = try JSONSerialization.jsonObject(with: data) as? [String: Any],
          row["staleDenied"] as? Bool == true,
          let restored = row["restored"] as? [String: Any], restored["revision"] as? Int == 3
        else { return false }
        NSLog("Disposable survey stale denied, restored %@", restored["head"] as? String ?? "")
        return true
      } catch { return false }
    }.value
  }
  func ask(_ index: Int) {
    stop()
    let p = Process()
    let output = Pipe()
    let home = FileManager.default.homeDirectoryForCurrentUser
    p.executableURL = home.appendingPathComponent("FinalProjects/_runtime/gateway/bin/python")
    p.currentDirectoryURL = home.appendingPathComponent(".codex/worktrees/praxis11b/finalverse")
    p.arguments = ["-m", "tools.praxis.consult", index == 0 ? "0" : "1"]
    p.standardOutput = output
    p.standardError = FileHandle.nullDevice
    busy = true
    active = p
    p.terminationHandler = { task in
      let data = output.fileHandleForReading.readDataToEndOfFile()
      let verdict = try? JSONDecoder().decode(SurveyRecord.Verdict.self, from: data)
      DispatchQueue.main.async {
        guard self.active === task else { return }
        self.busy = false
        self.active = nil
        guard task.terminationStatus == 0, let result = verdict else {
          self.answer = "Assistant unavailable. Geometry only."
          return
        }
        self.answer =
          result.accepted
          ? "Model and geometry agree on " + result.validated
          : "Model proposed \(result.model). Validation chose \(result.validated) instead."
        NSLog("Survey answer %@", self.answer)
      }
    }
    do { try p.run() } catch {
      stop()
      answer = "Local provider unavailable."
    }
  }
}

struct SurveyPanel: View {
  @Binding var stage: Int
  @ObservedObject var assistant: SurveyQuestion
  @State private var selection = 0
  @State private var all = false
  private let mint = Color(red: 0.54, green: 0.90, blue: 0.79)
  var body: some View {
    if let record = SurveyRecord.record, let photo = SurveyRecord.photos[stage] {
      let sites = record.candidates
      HStack(spacing: 24) {
        VStack(spacing: 14) {
          Picker("Observation", selection: $stage) {
            Text("Earlier   ·   16:23:08").tag(0)
            Text("105 seconds later").tag(1)
            Text("Depth change").tag(2)
          }.pickerStyle(.segmented).labelsHidden().disabled(PraxisWalk.active)
          Spacer(minLength: 0)
          Image(nsImage: photo).resizable().aspectRatio(4 / 3, contentMode: .fit)
            .overlay {
              GeometryReader { geo in
                ForEach(sites.indices, id: \.self) { i in
                  let site = sites[i]
                  let color: Color =
                    stage == 0 || site.status == "supported"
                    ? mint : site.status == "blocked" ? .orange : .white
                  if all || i == 0 || i == 1 || site.id == record.choice || i == selection {
                    if selection == i {
                      Ellipse().stroke(color, lineWidth: 2)
                        .frame(width: 54 * geo.size.width / 640, height: 42 * geo.size.height / 480)
                        .position(
                          x: CGFloat(site.before.pixel[0]) * geo.size.width / 640,
                          y: CGFloat(site.before.pixel[1]) * geo.size.height / 480
                        )
                        .allowsHitTesting(false)
                    }
                    Button {
                      selection = i
                    } label: {
                      Text(site.id).font(.caption.monospaced().bold())
                        .foregroundColor(color).padding(5).background(
                          .black.opacity(0.78), in: Capsule()
                        )
                        .overlay(Capsule().stroke(color, lineWidth: selection == i ? 2 : 0))
                    }.buttonStyle(.plain)
                      .position(
                        x: CGFloat(site.before.pixel[0]) * geo.size.width / 640,
                        y: CGFloat(site.before.pixel[1]) * geo.size.height / 480)
                  }
                }
              }
            }.clipShape(RoundedRectangle(cornerRadius: 12))
          Spacer(minLength: 0)
          Text(
            stage == 0
              ? "31 candidate centres frozen before comparison"
              : "Mint   supported     /     Amber   obstruction     /     White   withhold"
          )
          .foregroundColor(mint)
        }
        ScrollView {
          VStack(alignment: .leading, spacing: 15) {
            Text("PHYSICAL OBSERVATION").font(.caption.bold()).tracking(2).foregroundColor(mint)
            Text("Can the lamp still go here?").font(.title.bold())
            Text(
              stage == 0
                ? "Start at \(sites[0].id), nearest to the table centre."
                : "Withhold \(sites[0].id). \(sites[0].after.unsupported) samples lack support. Try \(record.choice)."
            )
            .font(.title3)
            Button("Check with local AI") { assistant.ask(stage) }.disabled(assistant.busy)
            if assistant.busy { Button("Stop") { assistant.stop() } }
            if !assistant.answer.isEmpty { Text(assistant.answer).foregroundColor(mint) }
            Toggle("Show all candidates", isOn: $all)
            Divider()
            let site = sites[selection]
            Text(site.id + "   /   " + (stage == 0 ? "initial fit" : site.status)).font(.headline)
            let sample = stage == 0 ? site.before : site.after
            Text(String(format: "Largest support gap   %.1f mm", sample.maxHole * 1000))
            if stage > 0 {
              Text("\(site.nearRays) closer rays inside the test volume")
              if let ray = site.witness {
                Text(
                  String(
                    format: "Pixel %d, %d   ·   %.3f → %.3f m\n%.0f mm above the plane",
                    ray.pixel[0], ray.pixel[1], ray.previous, ray.current, 1000 * ray.height))
              }
              HStack {
                Button("Inspect overlap") {
                  selection = sites.firstIndex(where: { $0.status == "blocked" }) ?? 0
                }
                Button("Suggested") {
                  selection = sites.firstIndex(where: { $0.id == record.choice }) ?? 0
                }
              }
            }
            Divider()
            Text(
              "Selection ring is approximate. 45 mm radius + 7 mm margin. Fixed camera, measured surface only. No lamp has been installed."
            ).font(.callout)
            Text(
              "OCID   /   ARID20 · sequence 11\nSuchi et al. · CC BY 4.0\nIndependent tabletop study. Separate from Freiburg."
            ).font(.caption).foregroundStyle(.secondary)
          }.frame(maxWidth: .infinity, alignment: .leading).padding(.trailing, 8)
        }.frame(width: 310)
      }.onChange(of: stage) { new in
        assistant.stop()
        selection = new == 2 ? (sites.firstIndex(where: { $0.status == "blocked" }) ?? 0) : 0
      }.onDisappear { assistant.stop() }
    } else {
      Text("Observation integrity check failed.")
    }
  }
}
