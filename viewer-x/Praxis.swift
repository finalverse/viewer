import MetalKit
import SwiftUI

struct RealityLab: View {
  @ObservedObject var camera: AtlasCamera
  @ObservedObject var study = CaptureStudy.shared
  @StateObject private var session = OperatorSession()
  @StateObject private var walk = PraxisWalk()
  @State private var question = ""
  @State private var witness = ""
  @State private var start: CaptureSettings?
  private let mint = Color(red: 0.54, green: 0.90, blue: 0.79)
  private let ink = Color(red: 0.038, green: 0.062, blue: 0.081)
  private let titles = ["Desk", "Repeat sweep", "Parcel scenario"]
  private let modes = ["Mesh", "Points", "Hybrid", "Source", "World Diff", "Support", "Light"]
  private var s: CaptureSettings { study.settings }
  private var frozen: Bool { session.busy || session.pending != nil }
  private func show(_ page: Int, _ lamp: Int = -1) {
    study.settings = CaptureSettings(shot: page, mode: 2, lamp: lamp, power: 1)
    witness = ""
    session.answer = ""
  }
  var body: some View {
    if PraxisRoute.enabled {
      ZStack {
        Color.black
        if let r = study.renderer {
          LabSurface(renderer: r, settings: study.settings, scale: camera.renderScale)
            .aspectRatio(16 / 9, contentMode: .fit)
        } else {
          ProgressView("Loading measurement route…")
        }
      }.onAppear { study.load() }
    } else {
      workspace.allowsHitTesting(!PraxisWalk.active)
    }
  }
  private var workspace: some View {
    VStack(spacing: 14) {
      if PraxisWalk.active {
        HStack {
          Text("DISPOSABLE TEST").bold().foregroundColor(.orange)
          Divider().frame(height: 18)
          Text(walk.caption).font(.headline)
          Spacer()
        }.padding(10).background(mint.opacity(0.10), in: RoundedRectangle(cornerRadius: 8))
      }
      HStack(spacing: 16) {
        Button("‹  Atlas") { camera.lab = false }.disabled(frozen)
        Text("P R A X I S").font(.headline).foregroundStyle(mint)
        Text("Reality Lab   /   Freiburg").foregroundStyle(.secondary)
        Spacer()
        Label("Private edition", systemImage: "lock").font(.callout)
        Button("Refresh") { session.send("inspect") }.disabled(frozen)
      }
      Divider()
      if let r = study.renderer {
        HStack(alignment: .top, spacing: 20) {
          VStack(spacing: 12) {
            HStack {
              ForEach(titles.indices, id: \.self) { i in
                Button(titles[i]) { show(i) }.foregroundColor(s.shot == i ? mint : .secondary)
              }
              Spacer()
              Text(s.shot == 2 ? "SYNTHETIC CHANGE" : "RGB-D   /   RECONSTRUCTED").tracking(1).font(
                .caption
              ).foregroundColor(s.shot == 2 ? .orange : mint)
            }.disabled(frozen)
            Picker("Display", selection: $study.settings.mode) {
              ForEach(modes.indices, id: \.self) { i in Text(modes[i]).tag(i) }
            }.pickerStyle(.segmented).labelsHidden().disabled(session.pending != nil)
            Spacer(minLength: 0)
            surface(r)
            Spacer(minLength: 0)
            legend
            HStack {
              Text("Drag to shift viewpoint").foregroundStyle(.secondary)
              Slider(value: $study.settings.zoom, in: 1...2).disabled(s.mode >= 3)
              Button("Home") {
                study.settings.x = 0
                study.settings.y = 0
                study.settings.zoom = 1
              }
            }
            Text(
              witness.isEmpty
                ? "Select a ray at the home view  ·  Dark gaps have no reliable depth." : witness
            )
            .font(.callout.monospacedDigit()).foregroundStyle(mint).frame(
              maxWidth: .infinity, alignment: .leading)
          }
          Divider()
          ScrollView {
            VStack(alignment: .leading, spacing: 16) {
              if let data = session.data { authority(data) }
              if !session.message.isEmpty { Text(session.message).foregroundColor(.orange) }
              if session.busy { ProgressView().controlSize(.small) }
              alternatives(r.pack.views[s.shot])
              Divider()
              assistant
              Divider()
              if let data = session.data {
                Text("WorldLine").font(.headline)
                Text("R1   Original desk").foregroundStyle(.secondary)
                ForEach(data.timeline, id: \.self) { row in Text(row).font(.caption.monospaced()) }
                Text("Desk   " + r.pack.views[s.shot].entity).textSelection(.enabled).font(.caption)
              }
              Text(
                "Derived from TUM RGB-D • Sturm et al. • CC BY 4.0. Original lighting is baked in. The lamp and parcel are generated."
              ).foregroundStyle(.secondary).font(.caption)
            }.padding(.trailing, 9).frame(maxWidth: .infinity, alignment: .leading)
          }.frame(width: 316)
        }
      } else if study.failure {
        Text("Capture integrity or Metal initialization failed.")
        Button("Retry") { study.load() }
      } else {
        ProgressView("Checking local evidence…")
      }
    }.padding(20).tint(mint).preferredColorScheme(.dark).background(ink)
      .onAppear {
        study.load()
        if PraxisWalk.active {
          Task { await walk.run(study, session) }
        } else {
          session.send("inspect")
        }
      }
      .onChange(of: session.opened) { _ in
        guard let state = session.data?.state else { return }
        show(state.scope, state.edition == state.suggest ? (state.edition == "East" ? 0 : 1) : -1)
      }
  }
  private func surface(_ r: CaptureRenderer) -> some View {
    Color.black.aspectRatio(4 / 3, contentMode: .fit).overlay {
      GeometryReader { g in
        LabSurface(renderer: r, settings: s, scale: Int(camera.renderScale))
          .contentShape(Rectangle())
          .gesture(
            DragGesture().onChanged { v in
              guard s.mode < 3 else { return }
              let origin = start ?? s
              start = origin
              study.settings.x = max(
                -0.05, min(0.05, origin.x - Float(v.translation.width) * 0.00028))
              study.settings.y = max(
                -0.035, min(0.035, origin.y - Float(v.translation.height) * 0.00028))
              witness = ""
            }.onEnded { _ in start = nil }
          )
          .onTapGesture(coordinateSpace: .local) { pt in
            guard
              s.mode != 3 && (s.mode >= 4 || (s.x == 0 && s.y == 0 && s.zoom == 1 && s.lamp < 0))
            else {
              witness = "Pick the unedited hybrid at Home or use World Diff."
              return
            }
            let x = min(639, max(0, Int(pt.x * 640 / g.size.width)))
            let y = min(479, max(0, Int(pt.y * 480 / g.size.height)))
            let ptr = r.pages[s.shot].points.contents().advanced(by: 16 * (y * 640 + x))
            let z = ptr.load(as: Float.self)
            let n = ptr.load(fromByteOffset: 7, as: UInt8.self)
            let tag = Int(ptr.load(fromByteOffset: 11, as: UInt8.self))
            let status = ["unknown", "stable", "nearer", "farther", "newly visible", "uncertain"][
              tag]
            let value =
              z <= 0
              ? "unknown"
              : n == 0 ? "generated parcel" : String(format: "%.3f m  ·  %d sources", z, Int(n))
            let region: String
            if n == 0 && z > 0 {
              region = "Parcel · generated"
            } else if s.shot == 1 {
              region = "Repeat ray"
            } else if (260..<398).contains(x) && y < 94 {
              region = "Monitor A ROI"
            } else if (481..<611).contains(x) && (10..<158).contains(y) {
              region = "Monitor B ROI"
            } else if (200...375).contains(x) && (232...327).contains(y) {
              region = "Keyboard zone"
            } else if hypot(Double(x - 467), Double(y - 395)) < 25 {
              region = "East base zone"
            } else if hypot(Double(x - 280), Double(y - 426)) < 25 {
              region = "West base zone"
            } else {
              region = "Desk scene"
            }
            witness = "\(region)  ·  \(x), \(y)   /   \(value)   /   \(status)"
          }
      }
    }.clipShape(RoundedRectangle(cornerRadius: 10))
  }
  @ViewBuilder private var legend: some View {
    switch s.mode {
    case 3: Text("Original reference  ·  Frame 708  ·  No proposals")
    case 4:
      HStack {
        Text("Stable").foregroundStyle(mint)
        Text("Nearer").foregroundStyle(.orange)
        Text("Farther").foregroundStyle(.red)
        Text("New view").foregroundStyle(.purple)
        Text("Uncertain").foregroundStyle(.blue)
        Text("Dark = unknown")
      }
    case 5: Text("Source support   /   Black → mint   ·   0–20 depth contributors")
    case 6:
      Text(
        s.lamp < 0
          ? "Select East or West to see the fixture."
          : "Simulated direct light  ·  Navy 0   /   Teal 300   /   Gold 600 lx")
    default:
      Text(
        "Storm   /   640 × 480 source rays   ·   "
          + (s.lamp < 0 ? "No lamp" : s.lamp == 0 ? "East lamp" : "West lamp"))
    }
  }
  @ViewBuilder private func authority(_ d: LabResponse) -> some View {
    let state = d.state
    VStack(alignment: .leading, spacing: 8) {
      Text("Private desk   /   R\(state.revision)").font(.title2.bold())
      Text("\(titles[state.scope])  ·  \(state.edition)  ·  \(d.observations) evidence updates")
      if let latest = d.timeline.last {
        Text("WorldLine   ·   " + latest).font(.caption.monospaced()).foregroundStyle(mint)
      }
      if state.edition != "Original" && state.edition != state.suggest {
        Text("Saved lamp needs review. Hidden until resolved.").foregroundStyle(.orange)
      }
      Text("World \(state.world.prefix(8))   •   Head \(state.head.prefix(10))").font(
        .caption.monospaced())
      if let p = session.pending {
        Text(p.title).foregroundStyle(mint).bold()
        Text("local-owner   /   \(p.operation)   /   Expires in 5 min").font(.caption)
        Text("World " + state.world + "\nHead " + state.head + "\nEvidence " + state.evidence)
          .textSelection(.enabled).font(.caption.monospaced()).fixedSize(
            horizontal: false, vertical: true)
        Text("Plan " + p.token).textSelection(.enabled).font(.caption.monospaced())
        HStack {
          Button("Cancel") { session.send("cancel") }
          Button("Confirm privately") { session.send("commit") }.buttonStyle(.borderedProminent)
        }.disabled(session.busy)
      } else if s.shot != state.scope {
        Button("Review evidence switch") {
          study.settings.lamp = -1
          study.settings.mode = 4
          session.send(
            "prepare",
            text: "Switch evidence to \(titles[s.shot]) only. Saved placement stays unchanged.",
            op: "observe", target: s.shot)
        }.disabled(frozen)
      } else if state.edition != "Original" {
        Button("Review restoration") {
          show(state.scope)
          session.send(
            "prepare", text: "Restore the unedited desk in a new revision.", op: "design",
            target: "Original")
        }.disabled(frozen)
      }
    }.padding(14).frame(maxWidth: .infinity, alignment: .leading).background(
      mint.opacity(0.085), in: RoundedRectangle(cornerRadius: 12))
  }
  @ViewBuilder private func alternatives(_ o: Observation) -> some View {
    let best = o.designs.filter { $0.admissible }.max { ($0.gain ?? 0) < ($1.gain ?? 0) }
    Text("Reading light").font(.title3.bold())
    Text(
      [
        "Original • frame 708", "Earlier sweep • about 2 s before frame 708",
        "Authored test • 100 × 90 × 120 mm parcel",
      ][s.shot]
    ).font(.caption).foregroundStyle(.secondary)
    if let best = best {
      Text("Suggested   /   " + best.name).foregroundColor(mint)
      HStack {
        Button("No lamp") { show(s.shot) }
        ForEach(o.designs.indices, id: \.self) { i in
          Button(o.designs[i].name) { show(s.shot, i) }.foregroundColor(
            s.lamp == i ? mint : .primary)
        }
      }.disabled(frozen)
      ForEach(o.designs.indices, id: \.self) { i in
        let d = o.designs[i]
        let gap = s.shot == 2 ? d.gap! : d.clearance!
        VStack(alignment: .leading, spacing: 4) {
          Text(d.name + (d.admissible ? "   /   Eligible" : "   /   Overlap")).bold()
            .foregroundColor(d.admissible ? .primary : .orange)
          Text(
            String(
              format: "%+.0f mm to %@  ·  +%.0f lx", gap * 1000,
              s.shot == 2 ? "parcel" : "protected zone", d.lux!)
          ).monospacedDigit()
          Text("\(d.valid) / \(d.samples) base samples   ·   3 sightlines").font(.caption)
            .foregroundStyle(.secondary)
        }
      }
      Text(
        "Full-power direct fixture, 220 lx baseline. Limited to the fitted plane and tested obstacles."
      ).font(.callout).foregroundStyle(.secondary)
      if o.designs.indices.contains(s.lamp) {
        let item = o.designs[s.lamp]
        HStack {
          Text("Preview")
          Slider(value: $study.settings.power, in: 0...1)
          Text("\(Int(s.power*100))%")
        }.disabled(frozen)
        if let st = session.data?.state,
          st.scope == s.shot && item.name == best.name && st.edition != item.name
        {
          Button("Review \(item.name) placement") {
            show(s.shot, s.lamp)
            session.send(
              "prepare",
              text: "Save the virtual \(item.name) lamp at full power in this edition only.",
              op: "design", target: item.name)
          }.disabled(frozen)
        }
      }
    } else {
      Text("No proposal. The repeat sweep has incomplete coverage and no verified support fit.")
        .foregroundColor(.orange)
    }
  }
  private var assistant: some View {
    VStack(alignment: .leading, spacing: 10) {
      Label("Ask locally", systemImage: "waveform").font(.headline)
      TextField("Compare the placements", text: $question).textFieldStyle(.roundedBorder)
        .onSubmit { ask() }.disabled(frozen)
      if session.asking {
        Button("Stop") { session.stopQuestion() }
      } else {
        Button("Ask about this view") { ask() }.disabled(frozen)
      }
      Text(session.answer.isEmpty ? "Read only  ·  No authority to save changes." : session.answer)
        .foregroundColor(mint)
    }
  }
  private func ask() {
    guard !frozen else { return }
    session.send(
      "ask", page: s.shot,
      text: question.isEmpty
        ? "Compare desk lamp placements and recommend one for reading." : question)
  }
}
