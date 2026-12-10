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
            Menu {   // HORIZON FUSION: authored physical objects with their own material and physics
                Button("Glazed ceramic sphere") { model.nebulaAction("spawn:ceramic") }
                Button("Steel ball") { model.nebulaAction("spawn:steel") }
                Button("Knitted pouf") { model.nebulaAction("spawn:pouf") }
                Button("Wooden crate") { model.nebulaAction("spawn:crate") }
                Divider()
                Button("Remove all objects") { model.nebulaAction("clear") }
            } label: {
                Label("Objects", systemImage: "shippingbox.and.arrow.backward").font(.system(size: 12.5, weight: .semibold))
            }.menuStyle(.borderlessButton).fixedSize().padding(.horizontal, 8).padding(.vertical, 4)
                .background(.white.opacity(0.08), in: Capsule()).help("Drop an authored physical object in front of you")
            if InfinityAsk.assistant != nil {
                Button { model.askOpen.toggle() } label: {
                    Label("Ask", systemImage: "sparkles").font(.system(size: 12.5, weight: .semibold))
                        .padding(.horizontal, 10).padding(.vertical, 6)
                        .foregroundStyle(model.askOpen ? nebulaInk : .white)
                        .background(model.askOpen ? nebulaAccent : Color.white.opacity(0.08), in: Capsule())
                }.buttonStyle(.plain).help("Ask INFINITY about the room or request an edit · uses the local model").keyboardShortcut("k", modifiers: .command)
            }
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
                .padding(.top, 98).padding(.trailing, 18)
                .frame(maxWidth: .infinity, alignment: .topTrailing)
                if let sel = model.nebulaStatus["selected"] as? [String: Any] {
                    if (sel["kind"] as? String) == "physical" { BodyCard(model: model, sel: sel)
                        .frame(maxWidth: .infinity, maxHeight: .infinity, alignment: .topLeading)
                        .padding(.leading, 18).padding(.top, 98) } else {
                    SelectionCard(model: model, sel: sel)
                        .frame(maxWidth: .infinity, maxHeight: .infinity, alignment: .topLeading)
                        .padding(.leading, 18).padding(.top, 98)
                        .transition(.opacity.combined(with: .move(edge: .leading))) }
                } else if ((model.nebulaStatus["edited"] as? NSNumber)?.intValue ?? 0) > 0 || ["approved", "rejected"].contains((model.nebulaStatus["candidate"] as? String) ?? "") {
                    HStack(spacing: 10) {
                        CandidateBar(model: model)
                        Button { model.nebulaAction("edit:undo") } label: { Image(systemName: "arrow.uturn.backward") }.buttonStyle(.plain)
                            .disabled((model.nebulaStatus["can_undo"] as? Bool) != true).keyboardShortcut("z", modifiers: .command).help("Undo · ⌘Z")
                        Button { model.nebulaAction("edit:reset-all") } label: { Image(systemName: "arrow.counterclockwise") }.buttonStyle(.plain).help("Reset every edit")
                    }
                    .padding(.horizontal, 12).padding(.vertical, 8).background(.regularMaterial, in: Capsule())
                    .frame(maxWidth: .infinity, maxHeight: .infinity, alignment: .bottomLeading)
                    .padding(.leading, 18).padding(.bottom, 86)
                }
                RealityStateBanner(model: model)
                    .frame(maxWidth: .infinity, alignment: .top).padding(.top, 60).allowsHitTesting(true)
                if model.askOpen {
                    AskPanel(model: model, ask: model.infinityAsk, open: $model.askOpen)
                        .frame(maxWidth: .infinity, maxHeight: .infinity, alignment: .bottomTrailing)
                        .padding(.trailing, 18).padding(.bottom, 86)
                        .transition(.opacity.combined(with: .move(edge: .trailing)))
                }
                if hint {
                    HStack(spacing: 14) {
                        key("W A S D", "walk"); key("Q E", "height"); key("Drag", "look"); key("Click", "select"); key("⇧", "run"); key("B", "ball")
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
        .animation(.easeInOut(duration: 0.2), value: (model.nebulaStatus["selected"] as? [String: Any])?["index"] as? Int)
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


// HORIZON: the selected entity, what is known about it and how it was learned, and candidate-local edits.
// Edits change only this session's view of the reconstruction: nothing is written back, and Reset restores it exactly.
// HORIZON FUSION: an authored physical object (not captured): its material and simulation parameters.
struct BodyCard: View {
    @ObservedObject var model: Library
    let sel: [String: Any]
    private func num(_ k: String) -> Double { (sel[k] as? NSNumber)?.doubleValue ?? 0 }
    var body: some View {
        let size = (sel["size_m"] as? [NSNumber])?.map { $0.doubleValue } ?? []
        VStack(alignment: .leading, spacing: 7) {
            HStack(spacing: 8) {
                Image(systemName: "shippingbox").foregroundStyle(nebulaAccent)
                Text((sel["name"] as? String) ?? "Object").font(.system(size: 14, weight: .semibold))
                Spacer()
                Button { model.nebulaAction("edit:select:-1") } label: { Image(systemName: "xmark").font(.system(size: 11, weight: .bold)) }
                    .buttonStyle(.plain).foregroundStyle(.secondary).keyboardShortcut(.escape, modifiers: [])
            }
            row("Material", (sel["material"] as? String) ?? "")
            row("Physics", String(format: "%.2f kg · bounce %.2f%@", num("mass_kg"), num("restitution"),
                                  num("friction") > 0 ? String(format: " · friction %.2f", num("friction")) : String(format: " · rolling %.2f", num("rolling_resistance"))))
            if size.count == 3 { row("Size", String(format: "%.2f × %.2f × %.2f m", size[0], size[1], size[2])) }
            row("State", (sel["resting"] as? Bool) == true ? "At rest" : String(format: "Moving %.2f m/s", num("speed")))
            row("Origin", "Authored, not captured")
            Divider().padding(.vertical, 1)
            HStack(spacing: 6) {
                pill("Nudge", "hand.point.right") { model.nebulaAction("edit:body:nudge") }
                pill("Lift", "arrow.up") { model.nebulaAction("edit:body:lift") }
                pill("Remove", "trash") { model.nebulaAction("edit:body:remove") }
            }
            Text("Simulated at 240 Hz against the captured room. Plausible, not measured.").font(.system(size: 10.5)).foregroundStyle(.tertiary)
        }
        .padding(12).frame(width: 340, alignment: .leading)
        .background(.regularMaterial, in: RoundedRectangle(cornerRadius: 14))
    }
    private func row(_ k: String, _ v: String) -> some View {
        HStack(alignment: .firstTextBaseline) {
            Text(k).font(.system(size: 11.5)).foregroundStyle(.secondary).frame(width: 62, alignment: .leading)
            Text(v).font(.system(size: 12, weight: .medium).monospacedDigit()).lineLimit(2)
        }
    }
    private func pill(_ title: String, _ symbol: String, _ act: @escaping () -> Void) -> some View {
        Button(action: act) {
            Label(title, systemImage: symbol).font(.system(size: 11.5, weight: .medium)).labelStyle(.titleAndIcon)
                .lineLimit(1).fixedSize().padding(.horizontal, 7).padding(.vertical, 5)
                .background(.white.opacity(0.08), in: RoundedRectangle(cornerRadius: 7))
        }.buttonStyle(.plain)
    }
}

struct SelectionCard: View {
    @ObservedObject var model: Library
    let sel: [String: Any]
    private func num(_ k: String) -> Double? { (sel[k] as? NSNumber)?.doubleValue }
    var body: some View {
        let index = (sel["index"] as? NSNumber)?.intValue ?? -1
        let hidden = (sel["hidden"] as? Bool) == true
        let structural = (sel["kind"] as? String) == "structure"
        let size = (sel["size_m"] as? [NSNumber])?.map { $0.doubleValue } ?? []
        VStack(alignment: .leading, spacing: 7) {
            HStack(spacing: 8) {
                Image(systemName: structural ? "square.split.bottomrightquarter" : "cube").foregroundStyle(nebulaAccent)
                Text(((sel["name"] as? String) ?? "Entity").capitalized).font(.system(size: 14, weight: .semibold))
                Spacer()
                Button { model.nebulaAction("edit:select:-1") } label: { Image(systemName: "xmark").font(.system(size: 11, weight: .bold)) }
                    .buttonStyle(.plain).foregroundStyle(.secondary).keyboardShortcut(.escape, modifiers: []).help("Clear the selection · Esc")
            }
            if structural {
                info("Kind", "Room structure · plane fit")
            } else {
                info("Label", String(format: "%@ · %.0f%% · proposed", (sel["category"] as? String) ?? "object", (num("confidence") ?? 0) * 100))
                info("Source", (sel["label_source"] as? String) ?? "none")
            }
            info("Evidence", "\(Int(num("gaussians") ?? 0).formatted()) Gaussians · seen in \(Int(num("observed_in") ?? 0)) photos")
            if size.count == 3 { info("Size", String(format: "%.2f × %.2f × %.2f m (approx.)", size[0], size[1], size[2])) }
            Divider().padding(.vertical, 1)
            HStack(spacing: 6) {
                pill(hidden ? "Show" : "Hide", hidden ? "eye" : "eye.slash") { model.nebulaAction("edit:\(hidden ? "show" : "hide"):\(index)") }.keyboardShortcut("h", modifiers: [])
                pill("Isolate", "scope") { model.nebulaAction("edit:isolate:\(index)") }
                pill("Lift", "arrow.up") { model.nebulaAction("edit:move:\(index):0,0.1,0") }
                pill("Turn", "rotate.right") { model.nebulaAction("edit:rotate:\(index):30") }
            }
            if !structural {
                HStack(spacing: 6) {
                    pill("Push", "arrow.right") { model.nebulaAction("edit:move:\(index):0.15,0,0") }
                    pill("Pull", "arrow.left") { model.nebulaAction("edit:move:\(index):-0.15,0,0") }
                    pill("Replace with box", "shippingbox", enabled: (sel["replaced"] as? Bool) != true) { model.nebulaAction("edit:replace:\(index)") }
                        .help("Hide the captured object and place an authored box, which the ball collides with")
                }
            }
            HStack(spacing: 6) {
                pill("Undo", "arrow.uturn.backward", enabled: (model.nebulaStatus["can_undo"] as? Bool) == true) { model.nebulaAction("edit:undo") }.keyboardShortcut("z", modifiers: .command)
                pill("Redo", "arrow.uturn.forward", enabled: (model.nebulaStatus["can_redo"] as? Bool) == true) { model.nebulaAction("edit:redo") }.keyboardShortcut("z", modifiers: [.command, .shift])
                pill("Reset all", "arrow.counterclockwise", enabled: ((model.nebulaStatus["edited"] as? NSNumber)?.intValue ?? 0) > 0) { model.nebulaAction("edit:reset-all") }
                pill("Unseen", "questionmark.square.dashed", on: (model.nebulaStatus["unknown_view"] as? Bool) == true) {
                    model.nebulaAction("edit:unknown:\((model.nebulaStatus["unknown_view"] as? Bool) == true ? "off" : "on")")
                }.help("Tint Gaussians that no photograph observed")
            }
            CandidateBar(model: model)
            Text("Edits are local to this view and fully reversible.").font(.system(size: 10.5)).foregroundStyle(.tertiary)
        }
        .padding(12).frame(width: 392, alignment: .leading)
        .background(.regularMaterial, in: RoundedRectangle(cornerRadius: 14))
    }
    private func info(_ k: String, _ v: String) -> some View {
        HStack(alignment: .firstTextBaseline) {
            Text(k).font(.system(size: 11.5)).foregroundStyle(.secondary).frame(width: 62, alignment: .leading)
            Text(v).font(.system(size: 12, weight: .medium).monospacedDigit()).lineLimit(2)
        }
    }
    private func pill(_ title: String, _ symbol: String, enabled: Bool = true, on: Bool = false, _ act: @escaping () -> Void) -> some View {
        Button(action: act) {
            Label(title, systemImage: symbol).font(.system(size: 11.5, weight: .medium)).labelStyle(.titleAndIcon)
                .lineLimit(1).fixedSize().padding(.horizontal, 7).padding(.vertical, 5)
                .foregroundStyle(on ? nebulaInk : .primary)
                .background(on ? nebulaAccent : Color.white.opacity(0.08), in: Capsule())
        }.buttonStyle(.plain).disabled(!enabled).opacity(enabled ? 1 : 0.4)
    }
}


// The candidate scene: compare it with the capture, approve it or reject it (reject is undoable).
struct CandidateBar: View {
    @ObservedObject var model: Library
    var body: some View {
        let state = (model.nebulaStatus["candidate"] as? String) ?? "original"
        let comparing = (model.nebulaStatus["compare"] as? Bool) == true
        let edited = ((model.nebulaStatus["edited"] as? NSNumber)?.intValue ?? 0) > 0
        HStack(spacing: 6) {
            Text(state == "approved" ? "Approved" : state == "rejected" ? "Rejected" : edited ? "Candidate" : "Original")
                .font(.system(size: 11, weight: .semibold)).foregroundStyle(state == "approved" ? nebulaAccent : .secondary).frame(width: 62, alignment: .leading)
            Button { model.nebulaAction("edit:compare:\(comparing ? "off" : "on")") } label: {
                Label(comparing ? "Showing original" : "Compare", systemImage: "rectangle.split.2x1").font(.system(size: 11.5, weight: .medium))
                    .padding(.horizontal, 8).padding(.vertical, 5)
                    .foregroundStyle(comparing ? nebulaInk : .primary).background(comparing ? nebulaAccent : Color.white.opacity(0.08), in: Capsule())
            }.buttonStyle(.plain).disabled(!edited && !comparing).keyboardShortcut("c", modifiers: []).help("Show the original capture · C")
            Button { model.nebulaAction("edit:approve") } label: { Label("Approve", systemImage: "checkmark.seal").font(.system(size: 11.5, weight: .medium)) }
                .buttonStyle(.plain).disabled(state != "editing").opacity(state == "editing" ? 1 : 0.4)
            Button { model.nebulaAction("edit:reject") } label: { Label("Reject", systemImage: "xmark.seal").font(.system(size: 11.5, weight: .medium)) }
                .buttonStyle(.plain).disabled(!edited).opacity(edited ? 1 : 0.4)
        }
    }
}
