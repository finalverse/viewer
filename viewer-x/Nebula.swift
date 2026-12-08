import SwiftUI
import AppKit

// NEBULA neural-physical reality: minimal exploration chrome, technical detail on request.
private let nebulaAccent = Color(red:0.60,green:0.87,blue:0.84)
private let nebulaInk = Color(red:0.048,green:0.068,blue:0.085)

enum NebulaMode: Int, CaseIterable {
    case photographic, streaming, physical, understand
    var title: String { ["Photographic","Streaming","Physical","Understand"][rawValue] }
    var symbol: String { ["camera.aperture","square.stack.3d.up","cube.transparent","sparkle.magnifyingglass"][rawValue] }
    var help: String {
        ["The reconstruction as photographed, with editable objects",
         "Gaussian pages tinted by detail level as they stream in and out of the GPU budget",
         "The collision proxy derived from the reconstruction, used by walking and the ball",
         "Entities proposed by the local vision model, with their evidence"][rawValue]
    }
}

struct NebulaDock: View {
    @ObservedObject var model: Library
    var body: some View {
        HStack(spacing: 6) {
            ForEach(Array(model.stops.enumerated()), id: \.offset) { idx, name in
                Button { model.go(idx, duration: 2.2) } label: {
                    Text(name).font(.system(size: 12.5, weight: .medium)).padding(.horizontal, 11).padding(.vertical, 7)
                        .foregroundStyle(model.station == idx ? nebulaInk : .white)
                        .background(model.station == idx ? nebulaAccent : Color.white.opacity(0.001), in: Capsule())
                }.buttonStyle(.plain).keyboardShortcut(KeyEquivalent(Character(String(idx+1))), modifiers: [])
            }
            Divider().frame(height: 20).padding(.horizontal, 3)
            HStack(spacing: 2) {
                ForEach(NebulaMode.allCases, id: \.rawValue) { mode in
                    Button { model.nebulaAction("mode:\(mode.rawValue)") } label: {
                        Image(systemName: mode.symbol).font(.system(size: 14, weight: .medium)).frame(width: 34, height: 28)
                            .foregroundStyle(model.nebulaMode == mode.rawValue ? nebulaInk : .white.opacity(0.85))
                            .background(model.nebulaMode == mode.rawValue ? nebulaAccent : .clear, in: RoundedRectangle(cornerRadius: 8))
                    }.buttonStyle(.plain).help(mode.title + " · " + mode.help).accessibilityLabel(mode.title)
                }
            }.padding(2).background(.white.opacity(0.06), in: RoundedRectangle(cornerRadius: 10))
            Divider().frame(height: 20).padding(.horizontal, 3)
            Button { model.nebulaAction("throw") } label: {
                Label("Ball", systemImage: "circle.circle.fill").font(.system(size: 12.5, weight: .semibold))
                    .padding(.horizontal, 10).padding(.vertical, 6).background(.white.opacity(0.08), in: Capsule())
            }.buttonStyle(.plain).help("Throw an editable physical ball into the room · B")
            Button { model.diagnostics.toggle() } label: { Image(systemName: "waveform.path.ecg").font(.system(size: 13)) }
                .buttonStyle(.plain).foregroundStyle(model.diagnostics ? nebulaAccent : .white.opacity(0.7)).padding(.leading, 4)
                .help("Engine diagnostics").keyboardShortcut("i", modifiers: .command)
        }
        .padding(.vertical, 7).padding(.horizontal, 10)
        .background(.ultraThickMaterial, in: Capsule())
        .overlay(Capsule().stroke(.white.opacity(0.08), lineWidth: 1))
        .shadow(color: .black.opacity(0.35), radius: 18, y: 6)
    }
}

struct NebulaOverlay: View {
    @ObservedObject var model: Library
    @State private var hint = true
    private func number(_ key: String) -> Double { (model.nebulaStatus[key] as? NSNumber)?.doubleValue ?? 0 }
    private func mib(_ key: String) -> String { String(format: "%.0f MB", number(key) / 1_000_000) }
    var body: some View {
        GeometryReader { box in
            ZStack(alignment: .topLeading) {
                if model.nebulaMode == 3 {
                    ForEach(Array(model.annotations.enumerated()), id: \.offset) { _, a in
                        let x = ((a["x"] as? NSNumber)?.doubleValue ?? 0) * box.size.width
                        let y = ((a["y"] as? NSNumber)?.doubleValue ?? 0) * box.size.height
                        let conf = (a["confidence"] as? NSNumber)?.doubleValue ?? 0
                        VStack(spacing: 3) {
                            HStack(spacing: 6) {
                                Circle().fill(conf >= 0.75 ? nebulaAccent : Color.orange).frame(width: 7, height: 7)
                                Text(((a["label"] as? String) ?? "entity").capitalized).font(.system(size: 12.5, weight: .semibold))
                                Text(String(format: "%.0f%%", conf * 100)).font(.system(size: 11, weight: .medium).monospacedDigit()).foregroundStyle(.secondary)
                            }.padding(.horizontal, 10).padding(.vertical, 5).background(.ultraThinMaterial, in: Capsule())
                            Rectangle().fill(nebulaAccent.opacity(0.7)).frame(width: 1, height: 14)
                        }
                        .help((a["evidence"] as? String) ?? "")
                        .position(x: x, y: y - 14)
                    }
                }
                VStack(alignment: .trailing, spacing: 10) {
                    if model.nebulaMode != 0, let mode = NebulaMode(rawValue: model.nebulaMode) {
                        VStack(alignment: .leading, spacing: 6) {
                            Label(mode.title, systemImage: mode.symbol).font(.system(size: 13, weight: .semibold)).foregroundStyle(nebulaAccent)
                            Text(mode.help).font(.system(size: 12)).foregroundStyle(.secondary).fixedSize(horizontal: false, vertical: true)
                            Divider().padding(.vertical, 2)
                            switch mode {
                            case .streaming:
                                row("Drawn", "\(Int(number("pages_hot"))) pages · \(Int(number("drawn_splats")).formatted()) Gaussians")
                                row("Resident", "\(Int(number("pages_ready"))) of \(Int(number("pages_total"))) · \(mib("resident_bytes")) of \(mib("budget_bytes"))")
                                row("Detail", String(format: "%.1f px error threshold", number("tau")))
                                HStack(spacing: 8) {
                                    ForEach(0..<4) { level in
                                        HStack(spacing: 4) {
                                            Circle().fill([Color(red:0.95,green:0.36,blue:0.30), Color(red:0.98,green:0.70,blue:0.25), Color(red:0.40,green:0.85,blue:0.55), Color(red:0.35,green:0.70,blue:0.98)][level]).frame(width: 7, height: 7)
                                            Text(["Root","Core","Halo","Frontier"][level]).font(.system(size: 11)).foregroundStyle(.secondary)
                                        }
                                    }
                                }.padding(.top, 2)
                            case .physical:
                                row("Proxy", "5 cm voxels from opaque Gaussians")
                                row("Accuracy", "Derived, not a measured surface")
                                row("Ball", (model.nebulaStatus["ball"] as? Bool) == true ? "Simulating" : "Press B to throw")
                            case .understand:
                                row("Entities", "\(model.annotations.count) in view · proposals")
                                row("Source", "gemma4:e4b boxes + SfM points")
                                row("State", "Awaiting human review")
                            default: EmptyView()
                            }
                        }
                        .padding(14).frame(width: 290, alignment: .leading)
                        .background(.regularMaterial, in: RoundedRectangle(cornerRadius: 14))
                        .transition(.opacity.combined(with: .move(edge: .trailing)))
                    }
                    if model.diagnostics {
                        VStack(alignment: .leading, spacing: 3) {
                            let gpu = number("gpu_ms")
                            Text(String(format: "GPU %.1f ms  ·  %.0f fps budget", gpu, gpu > 0 ? min(120, 1000 / gpu) : 0))
                            Text("Visible \(Int(number("visible")).formatted())  ·  drawn \(Int(number("drawn_splats")).formatted())")
                            Text("Pages hot \(Int(number("pages_hot")))  ready \(Int(number("pages_ready")))  warm \(Int(number("pages_warm")))  cold \(Int(number("pages_cold")))")
                            Text("Admitted \(Int(number("admissions")))  evicted \(Int(number("evictions")))  τ \(String(format: "%.1f", number("tau")))")
                        }
                        .font(.system(size: 11, design: .monospaced)).foregroundStyle(.white.opacity(0.85))
                        .padding(10).background(.black.opacity(0.45), in: RoundedRectangle(cornerRadius: 10))
                    }
                }
                .padding(.top, 64).padding(.trailing, 18)
                .frame(maxWidth: .infinity, alignment: .topTrailing)
                if hint {
                    HStack(spacing: 14) {
                        key("W A S D", "walk"); key("Q E", "height"); key("Drag", "look"); key("⇧", "run"); key("B", "ball")
                    }
                    .padding(.horizontal, 14).padding(.vertical, 9)
                    .background(.ultraThinMaterial, in: Capsule())
                    .frame(maxWidth: .infinity, maxHeight: .infinity, alignment: .bottom)
                    .padding(.bottom, 86)
                    .transition(.opacity)
                    .allowsHitTesting(false)
                }
            }
            .animation(.easeInOut(duration: 0.25), value: model.nebulaMode)
        }
        .allowsHitTesting(model.diagnostics || model.nebulaMode != 0)
        .onAppear { DispatchQueue.main.asyncAfter(deadline: .now() + 7) { withAnimation(.easeOut(duration: 0.8)) { hint = false } } }
    }
    private func row(_ k: String, _ v: String) -> some View {
        HStack(alignment: .firstTextBaseline) {
            Text(k).font(.system(size: 11.5)).foregroundStyle(.secondary).frame(width: 64, alignment: .leading)
            Text(v).font(.system(size: 12, weight: .medium).monospacedDigit())
        }
    }
    private func key(_ k: String, _ v: String) -> some View {
        HStack(spacing: 5) {
            Text(k).font(.system(size: 11, weight: .semibold, design: .rounded)).padding(.horizontal, 6).padding(.vertical, 2)
                .background(.white.opacity(0.14), in: RoundedRectangle(cornerRadius: 5))
            Text(v).font(.system(size: 11.5)).foregroundStyle(.secondary)
        }
    }
}
