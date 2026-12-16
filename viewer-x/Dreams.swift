import SwiftUI
import simd

extension Sanctuary {
  func timeline(_ camera: AtlasCamera) {
    call("urbanStatus") { data in
      self.cityState = data
      self.pendingCity = ""
      camera.scenario = data["edition"] as? String ?? "original"
    }
  }
  func cityAsk(_ camera: AtlasCamera) {
    let key = camera.selected
    call("urbanAsk", ["question": cityQuestion, "target": key]) { value in
      if key == camera.selected { self.cityAnswer = value["answer"] as? String ?? "" }
    }
  }
  func alternative(_ camera: AtlasCamera, _ key: String) {
    guard !busy else { return }
    pendingCity = ""
    if key == cityState["edition"] as? String {
      camera.scenario = key
      return
    }
    call("urbanPlan", ["edition": key]) { p in
      guard let token = p["plan"] as? String else { return }
      self.call("urbanPreview", ["plan": token]) { v in
        guard v["edition"] as? String == key,
          v["world"] as? String == self.cityState["world"] as? String
        else { return }
        camera.scenario = key
        self.pendingCity = token
      }
    }
  }
  func decideCity(_ camera: AtlasCamera, _ yes: Bool) {
    guard !pendingCity.isEmpty else { return }
    let args: Object =
      yes
      ? ["plan": pendingCity, "confirmation": "Approve private scenario " + pendingCity]
      : ["plan": pendingCity]
    call(yes ? "urbanCommit" : "urbanCancel", args) { data in
      self.pendingCity = ""
      self.cityState = data
      camera.scenario = data["edition"] as? String ?? "original"
    }
  }
}
extension AtlasCamera {
  func leave() {
    fly(4600, 5)
  }
  func viewpoint(_ index: Int) {
    yaw = [0, 0, 0.43, 0.13, 3.05, 1.57][index]
    pitch = [0, 0, -0.18, -0.18, 0.91, -0.18][index]
    walk = index == 5 ? SIMD2(50, -21) : index == 4 ? SIMD2(43, -18) : .zero
    approach([168, 36, 29, 16, 26, 14][index], 0.85)
  }
}
struct Dreams: View {
  @ObservedObject var c: AtlasCamera
  @ObservedObject var g: Sanctuary
  @State private var confirm = false
  @State private var last = CGSize.zero
  @State private var pan = false
  var show: Bool { g.studyOpen }
  let sea = Color(red: 0.6, green: 0.95, blue: 0.81)
  let ink = Color(red: 0.02, green: 0.062, blue: 0.084)
  var active: String { g.cityState["edition"] as? String ?? "…" }
  var revision: Int { g.cityState["revision"] as? Int ?? 0 }
  var panel: some View {
    VStack(alignment: .leading, spacing: 9) {
      HStack {
        Text("SUMMER SHADE").tracking(1.6).font(.caption.bold()).foregroundStyle(sea)
        Spacer()
        Menu("WorldLine   R\(revision)  ·  " + active.capitalized) {
          Button("Reload saved state") { g.timeline(c) }
          Button("R1    Original") { g.alternative(c, "original") }
          ForEach((g.cityState["history"] as? [Object] ?? []).indices, id: \.self) { i in
            let row = (g.cityState["history"] as? [Object] ?? [])[i]
            let name = row["edition"] as? String ?? ""
            Button("R\(i+2)    " + name.capitalized) { g.alternative(c, name) }
          }
        }.fixedSize()
      }
      Text("The east walk").font(.system(size: 26, weight: .medium, design: .serif))
      Text("New canopy over each route  /  one sun angle").font(.caption)
      ForEach(["original", "grove", "link"], id: \.self) { k in
        let results = g.cityState["results"] as? Object
        let list = results?["alternatives"] as? Object
        let item = list?[k] as? Object
        let pct = item?["shade_pct"] as? Double ?? 0
        let length = item?["walk_m"] as? Double ?? 0
        Button {
          c.viewpoint(4)
          g.alternative(c, k)
        } label: {
          HStack {
            Image(systemName: k == c.scenario ? "largecircle.fill.circle" : "circle")
            Text(k.capitalized).frame(width: 56, alignment: .leading)
            ProgressView(value: pct, total: 100).tint(sea)
            Text(String(format: "%4.1f%%   %.1f m", pct, length)).monospacedDigit()
          }.frame(height: 24).foregroundStyle(k == c.scenario ? sea : Color.white)
        }.buttonStyle(.plain)
      }
      Text(
        "Grove adds six trees. Link adds five and a shortcut. Flat ground, idealised crowns, existing shade excluded."
      ).font(.caption).foregroundStyle(.white.opacity(0.84)).fixedSize(
        horizontal: false, vertical: true)
      if !g.pendingCity.isEmpty {
        HStack {
          Button("Cancel") { g.decideCity(c, false) }
          Button("Review " + c.scenario.capitalized + "…") { confirm = true }
            .buttonStyle(.borderedProminent).tint(sea).foregroundStyle(.black)
        }
      }
    }.padding(16).frame(width: 330).background(
      ink.opacity(0.90), in: RoundedRectangle(cornerRadius: 16)
    ).disabled(g.busy)
  }
  var body: some View {
    ZStack {
      GeometryReader { geo in
        Color.clear.contentShape(Rectangle()).gesture(
          DragGesture(minimumDistance: 3).onChanged { v in
            let dx = Double(v.translation.width - last.width)
            let dy = Double(v.translation.height - last.height)
            if pan {
              let s = sin(c.yaw + 0.35)
              let co = cos(c.yaw + 0.35)
              c.walk.x = max(-63, min(63, c.walk.x + (dx * co + dy * s) * 0.027))
              c.walk.y = max(-55, min(55, c.walk.y + (dy * co - dx * s) * 0.027))
            } else {
              c.yaw += dx * 0.005
              c.pitch = min(1.28, max(-0.3, c.pitch + dy * 0.004))
            }
            last = v.translation
          }.onEnded { _ in last = .zero }
        ).simultaneousGesture(
          SpatialTapGesture().onEnded { v in
            c.pick(v.location, geo.size)
            g.cityQuestion = "What is this building and what surrounds it?"
            g.cityAsk(c)
          })
      }
      LinearGradient(
        colors: [.black.opacity(0.67), .clear, .clear, .black.opacity(0.83)], startPoint: .top,
        endPoint: .bottom
      ).allowsHitTesting(false)
      if c.walk.x == 43 && c.range < 60 && show {
        Canvas { ctx, size in
          let (eye, look) = c.pose()
          let forward = normalize(look - eye)
          let right = normalize(cross(forward, P3(0, 1, 0)))
          let up = cross(right, forward)
          let results = g.cityState["results"] as? Object
          let options = results?["alternatives"] as? Object
          let line = options?[c.scenario] as? Object
          var path = Path()
          let h = Float(max(size.height, size.width * 9 / 16))
          for pair in line?["route"] as? [[Double]] ?? [] {
            guard pair.count == 2 else { return }
            let d = P3(Float(pair[0]), 0.12, Float(pair[1])) - eye
            let depth = dot(d, forward)
            guard depth > 0.2 else { return }
            let pt = CGPoint(
              x: size.width / 2 + CGFloat(h * dot(d, right) / (0.876 * depth)),
              y: size.height / 2 - CGFloat(h * dot(d, up) / (0.876 * depth)))
            if path.isEmpty { path.move(to: pt) } else { path.addLine(to: pt) }
            ctx.fill(
              Path(ellipseIn: CGRect(x: pt.x - 5, y: pt.y - 5, width: 10, height: 10)),
              with: .color(.white))
          }
          ctx.stroke(path, with: .color(ink.opacity(0.72)), lineWidth: 6)
          ctx.stroke(
            path, with: .color(sea),
            style: StrokeStyle(lineWidth: 3, lineCap: .round, dash: [6, 5]))
        }.allowsHitTesting(false)
      }
      VStack(spacing: 12) {
        HStack {
          Button("‹  Montréal") { c.leave() }
          Button("NOESIS  ·  Pavilion path"){g.resetStudy(c)}.disabled(g.busy).buttonStyle(.borderedProminent).tint(sea).foregroundStyle(.black)
          Text("AETHER    /    JARDIN DE CHINE").tracking(1.8).bold()
          Spacer()
          Text(
            g.pendingCity.isEmpty
              ? "Private  ·  " + active.capitalized : "Preview  ·  " + c.scenario.capitalized)
          Button(show ? "Hide study" : "Show study") { g.studyOpen.toggle() }
        }
        Spacer()
        HStack(alignment: .bottom) {
          VStack(alignment: .leading, spacing: 6) {
            Text("RECONSTRUCTION    /    MONTRÉAL").foregroundStyle(sea).tracking(1.7).font(
              .caption.bold())
            Text("Lac de rêve").font(.system(size: 39, weight: .medium, design: .serif))
            Text("Select a pavilion to inspect  ·  " + String(c.selected.suffix(6))).font(.caption)
          }.shadow(radius: 3)
          Spacer()
          if show { panel }
        }
        VStack(alignment: .leading, spacing: 10) {
          if !g.cityAnswer.isEmpty && show {
            Text(g.cityAnswer).fixedSize(horizontal: false, vertical: true).foregroundStyle(sea)
          }
          if g.progress == "urbanAsk" { Button("Stop INFINITY") { g.cancel() } }
          if !g.error.isEmpty { Text(g.error).foregroundStyle(.orange) }
          if show {
            HStack {
              Text("INFINITY").font(.caption.bold()).tracking(1.5).foregroundStyle(sea)
              TextField("Inspect this building", text: $g.cityQuestion).textFieldStyle(.plain)
                .onSubmit { g.cityAsk(c) }
              if g.busy { ProgressView().controlSize(.small) }
              Button("Ask") { g.cityAsk(c) }
              Button("Compare shade") {
                g.cityQuestion = "Compare shade and walking routes for a greener garden."
                g.cityAsk(c)
                c.viewpoint(4)
              }
            }.disabled(g.busy)
            Divider()
          }
          HStack {
            ForEach(0..<6, id: \.self) { i in
              Button(["Aerial", "Pavilion", "Waterline", "Porch", "Paths", "Walk"][i]) {
                c.viewpoint(i)
              }
            }
            Divider().frame(height: 14)
            Button(pan ? "Drag to move" : "Drag to orbit") { pan.toggle() }
            Slider(
              value: Binding(
                get: { log(min(190, max(12, c.range))) },
                set: {
                  c.duration = 0
                  c.range = exp($0)
                }), in: log(12.0)...log(190.0)
            ).tint(sea)
            Text(String(format: "%.1f m", c.range)).monospacedDigit().frame(width: 73)
          }
        }.padding(14).background(ink.opacity(0.92), in: RoundedRectangle(cornerRadius: 15))
        Text(
          "OpenFreeMap  ·  © OpenMapTiles  ·  © OpenStreetMap contributors    /    Generated architecture and vegetation    /    Illustrative study"
        ).font(.caption2)
      }.padding(25)
    }.onAppear { if !g.busy { g.timeline(c) } }
      .alert("Apply " + c.scenario.capitalized + " to this private world?", isPresented: $confirm) {
        Button("Keep preview", role: .cancel) {}
        Button("Approve private change") { g.decideCity(c, true) }
      } message: {
        Text(
          "Revision \(revision)   ·   Plan " + String(g.pendingCity.prefix(16))
            + "\nOnly the private AETHER scenario changes. The source map and Reading Garden are preserved."
        )
      }
  }
}
