import MetalKit
import SwiftUI

final class CaptureStudy: ObservableObject {
  static let shared = CaptureStudy()
  @Published var settings = CaptureSettings()
  @Published var renderer: CaptureRenderer?
  @Published var failure = false
  private var loading = false
  func load() {
    guard !loading, renderer == nil else { return }
    loading = true
    failure = false
    DispatchQueue.global(qos: .userInitiated).async {
      let root = FileManager.default.homeDirectoryForCurrentUser.appendingPathComponent(
        CommandLine.arguments.contains("--praxis") ? "FinalProjects/_workspace/praxis/lab" : "FinalProjects/_workspace/aletheia/pack")
      let r = Bundle.main.url(forResource: "Capture", withExtension: "metal").flatMap {
        try? CaptureRenderer(root: root, shader: $0)
      }
      DispatchQueue.main.async {
        self.renderer = r
        self.failure = r == nil
        self.loading = false
      }
    }
  }
}
struct LabSurface: NSViewRepresentable {
  let renderer: CaptureRenderer, settings: CaptureSettings, scale: Int
  final class Delegate: NSObject, MTKViewDelegate {
    let renderer: CaptureRenderer
    let route = PraxisRoute()
    var settings = CaptureSettings()
    init(_ r: CaptureRenderer) { renderer = r }
    func mtkView(_ view: MTKView, drawableSizeWillChange size: CGSize) {}
    func draw(in view: MTKView) {
      let tick = CACurrentMediaTime()
      guard let frame = view.currentDrawable, let z = view.depthStencilTexture,
        let c = renderer.queue.makeCommandBuffer()
      else { return }
      do {
        let acquired=CACurrentMediaTime()
        let state=route?.state(tick) ?? settings
        try renderer.encode(c, frame.texture, z, state)
        route?.trace(frame,c,state,tick,acquired,view)
        c.present(frame)
        c.commit()
      } catch { NSLog("Capture encoding failed") }
    }
  }
  func makeCoordinator() -> Delegate { Delegate(renderer) }
  func makeNSView(context: Context) -> MTKView {
    let v = MTKView(frame: .zero, device: renderer.device)
    v.depthStencilPixelFormat = .depth32Float
    v.isPaused = !PraxisRoute.enabled
    v.enableSetNeedsDisplay = !PraxisRoute.enabled
    v.preferredFramesPerSecond = PraxisRoute.enabled ? (NSScreen.main?.maximumFramesPerSecond ?? 60) : 60
    v.autoResizeDrawable = false
    v.drawableSize = CGSize(width: (PraxisRoute.enabled ? 1920 : 1440) * scale, height: 1080 * scale)
    v.delegate = context.coordinator
    return v
  }
  func updateNSView(_ v: MTKView, context: Context) {
    context.coordinator.settings = settings
    v.needsDisplay = true
  }
}
struct CaptureLab: View {
  @ObservedObject var study = CaptureStudy.shared
  @ObservedObject var camera: AtlasCamera
  @State var start: CaptureSettings?
  @State var sample: String?
  let jade = Color(red: 0.57, green: 0.90, blue: 0.77)
  let modes = ["Mesh", "Points", "Hybrid", "Photo", "Errors", "Support"]
  var body: some View {
    VStack(spacing: 12) {
      HStack {
        Button("‹  Atlas") { camera.lab = false }
        Text("ALETHEIA").bold().tracking(3).foregroundStyle(jade)
        Text(" /   Indoor study").foregroundStyle(.secondary)
        Spacer()
        Text("LOCAL    •    PREVIEW ONLY").tracking(1.4).font(.caption)
      }
      Divider()
      if let r = study.renderer {
        content(r)
      } else if study.failure {
        Spacer()
        Text("The local capture or Metal pipeline could not be verified.")
        Button("Retry") { study.load() }
        Spacer()
      } else {
        Spacer()
        ProgressView("Verifying the capture…")
        Spacer()
      }
    }.padding(18).tint(jade).preferredColorScheme(.dark)
      .background(Color(red: 0.039, green: 0.067, blue: 0.078)).onAppear { study.load() }
  }
  func content(_ r: CaptureRenderer) -> some View {
    let s = study.settings
    let o = r.pack.views[s.shot]
    return HStack(spacing: 18) {
      VStack(spacing: 10) {
        Picker("Display", selection: $study.settings.mode) {
          ForEach(modes.indices, id: \.self) { i in Text(modes[i]).tag(i) }
        }.labelsHidden().pickerStyle(.segmented)
        Spacer(minLength: 0)
        Color.black.aspectRatio(4 / 3, contentMode: .fit).overlay {
          GeometryReader { geo in
            LabSurface(renderer: r, settings: s, scale: Int(camera.renderScale))
              .contentShape(Rectangle()).gesture(
                DragGesture().onChanged { v in
                  guard s.mode < 3 else { return }
                  let a = start ?? s
                  start = a
                  study.settings.x = max(
                    -0.06, min(0.06, a.x - Float(v.translation.width) * 0.00028))
                  study.settings.y = max(
                    -0.04, min(0.04, a.y - Float(v.translation.height) * 0.00028))
                }.onEnded { _ in start = nil }
              )
              .onTapGesture(coordinateSpace: .local) { pt in
                guard s.mode >= 3 || (s.x == 0 && s.y == 0 && s.zoom == 1 && s.lamp < 0) else {
                  sample = "Use the reset view and switch off the lamp to inspect a measured ray."
                  return
                }
                let x = min(639, max(0, Int(pt.x * 640 / max(geo.size.width, 1))))
                let y = min(479, max(0, Int(pt.y * 480 / max(geo.size.height, 1))))
                let data = r.pages[s.shot].points.contents().advanced(by: 16 * (y * 640 + x))
                let depth = data.load(as: Float.self)
                let n = data.load(fromByteOffset: 7, as: UInt8.self)
                let label = Int(data.load(fromByteOffset: 11, as: UInt8.self))
                let status = [
                  "No reference depth", "Within 5 cm", "Unsupported", "In front", "Behind",
                ][label]
                let distance = depth > 0 ? String(format: "%.3f m", depth) : "No estimate"
                sample = "Ray \(x), \(y)   /   \(distance)\n\(n) frames   •   \(status)"
              }
          }
        }.clipShape(RoundedRectangle(cornerRadius: 7))
        Spacer(minLength: 0)
        if s.mode < 3 {
          HStack {
            Text("Drag to move").foregroundStyle(.secondary)
            Slider(value: $study.settings.zoom, in: 1...2.4)
            Button("Reset view") {
              study.settings.x = 0
              study.settings.y = 0
              study.settings.zoom = 1
            }
          }
        } else if s.mode == 4 {
          HStack {
            Text("Match").foregroundStyle(jade)
            Text("Missing").foregroundStyle(.orange)
            Text("Near").foregroundStyle(.red)
            Text("Far").foregroundStyle(.purple)
            Text("No depth").foregroundStyle(.secondary)
          }
        } else {
          Text(
            s.mode == 3
              ? "Held-out photograph  ·  fixed camera"
              : "Distinct contributing frames  ·  dark 0 to mint 20")
        }
      }
      Divider()
      ScrollView {
        VStack(alignment: .leading, spacing: 13) {
          Text("FREIBURG   /   01").font(.caption).tracking(2).foregroundStyle(jade)
          Text(o.name).font(.system(size: 28, weight: .medium, design: .serif))
          Picker(
            "Scene",
            selection: Binding(get: { s.shot }, set: { study.settings = CaptureSettings(shot: $0) })
          ) {
            ForEach(r.pack.views.indices, id: \.self) { i in Text(r.pack.views[i].name).tag(i) }
          }.labelsHidden().frame(maxWidth: .infinity)
          Text(o.domain + "   •   FRAME \(o.index)    /    640 × 480").font(.caption.monospaced())
          Divider()
          Text("Projected surface").bold()
          Text(sample ?? "Click a pixel for depth and support.").font(.callout).foregroundStyle(
            jade)
          LabeledContent(
            "Coverage", value: o.coverage.formatted(.percent.precision(.fractionLength(2))))
          LabeledContent(
            "Precision", value: o.precision.formatted(.percent.precision(.fractionLength(2))))
          Text("Within 5 cm on valid depth rays. Unknown areas stay dark.").foregroundStyle(
            .secondary)
          if o.domain == "D0" {
            Text("Original image test failed in all 24 views. Surface scores are supplemental.")
              .foregroundStyle(.orange)
          }
          if !o.designs.isEmpty {
            Divider()
            Text("Lamp study").bold()
            Picker("Proposal", selection: $study.settings.lamp) {
              Text("Off").tag(-1)
              Text("Edge").tag(0)
              Text("Inboard").tag(1)
            }.labelsHidden().pickerStyle(.segmented).disabled(s.mode >= 3)
            if s.lamp >= 0 {
              let plan = o.designs[s.lamp]
              Text(
                "\(plan.valid) / \(plan.samples)  •  "
                  + (plan.admissible ? "Base supported" : "Rejected at edge")
              ).foregroundStyle(plan.admissible ? jade : .orange)
              HStack {
                Text("Power")
                Slider(value: $study.settings.power, in: 0...1)
                Text(s.power.formatted(.percent.precision(.fractionLength(0)))).monospacedDigit()
              }.disabled(s.mode >= 3)
            }
            Text("Generated preview. The room keeps its captured light. Diagnostics hide the lamp.")
              .font(.callout).foregroundStyle(.secondary)
          }
          Divider()
          Text("TUM RGB-D  •  Sturm et al.\nCC BY 4.0  /  Derived geometry").font(.caption)
            .foregroundStyle(.secondary)
          Text(o.entity).font(.system(size: 10, design: .monospaced)).textSelection(.enabled)
        }.padding(.trailing, 5)
      }.frame(width: 245).onChange(of: s) { _ in sample = nil }
    }
  }
}
