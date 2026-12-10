import SwiftUI
import AppKit

// HORIZON phase 8: Ask INFINITY inside the Viewer.
// A request goes to the bundled assistant (infinity/tools/infinity/assist.py under /usr/bin/python3), which plans with
// the local gemma4:e4b, validates every typed operation against this pack and the current candidate state, and answers.
// Operations that would change the candidate are shown with their engine commands; only the person applies them.
// Inference runs in a separate process, never on the frame loop.
private let askAccent = Color(red:0.60,green:0.87,blue:0.84)

struct AskStep: Identifiable {
    let id = UUID()
    let type: String, target: String, params: String, status: String, detail: String
    let commands: [String]
}

final class InfinityAsk: ObservableObject {
    @Published var running = false
    @Published var answer: String?
    @Published var steps: [AskStep] = []
    @Published var meta: String?
    @Published var error: String?
    @Published var applied = Set<UUID>()
    @Published var request = ""
    private var task: Process?

    static var assistant: URL? {
        let u = Bundle.main.resourceURL?.appendingPathComponent("infinity/tools/infinity/assist.py")
        return u.flatMap { FileManager.default.fileExists(atPath: $0.path) ? $0 : nil }
    }

    func ask(_ request: String, model: Library) {
        guard !running, let script = InfinityAsk.assistant, let scene = model.scenePath else { return }
        running = true; answer = nil; steps = []; meta = nil; error = nil; applied = []
        let entities = model.nebulaEntities(), log = model.editLog
        let bodies = (model.nebulaStatus["bodies"] as? [Any]) ?? []
        DispatchQueue.global(qos: .utility).async {
            let out: Object
            do {
                let dir = FileManager.default.temporaryDirectory.appendingPathComponent("fv-infinity-" + UUID().uuidString)
                try FileManager.default.createDirectory(at: dir, withIntermediateDirectories: true, attributes: [.posixPermissions: 0o700])
                let state = dir.appendingPathComponent("state.json")
                try JSONSerialization.data(withJSONObject: ["entities": entities, "commands": log, "bodies": bodies]).write(to: state)
                let p = Process(), pipe = Pipe(), errPipe = Pipe()
                p.executableURL = URL(fileURLWithPath: "/usr/bin/python3")
                var args = [script.path, "--scene", scene, "--state", state.path, "--request", request, "--log", dir.path]
                let res = Bundle.main.resourceURL!, exe = Bundle.main.executableURL!.deletingLastPathComponent()
                if FileManager.default.fileExists(atPath: exe.appendingPathComponent("nebula-bench").path) {
                    args += ["--bench", exe.appendingPathComponent("nebula-bench").path, "--shader", res.appendingPathComponent("nebula.metal").path]
                }
                p.arguments = args; p.standardOutput = pipe; p.standardError = errPipe
                DispatchQueue.main.sync { self.task = p }
                try p.run()
                let data = pipe.fileHandleForReading.readDataToEndOfFile()
                p.waitUntilExit()
                try? FileManager.default.removeItem(at: dir)
                guard p.terminationStatus == 0, let o = try JSONSerialization.jsonObject(with: data) as? Object else {
                    let e = String(decoding: errPipe.fileHandleForReading.readDataToEndOfFile(), as: UTF8.self)
                    throw NSError(domain: "INFINITY", code: Int(p.terminationStatus), userInfo: [NSLocalizedDescriptionKey: p.terminationReason == .uncaughtSignal ? "Stopped" : String(e.suffix(400))])
                }
                out = o
            } catch {
                DispatchQueue.main.async { self.running = false; self.task = nil; self.error = error.localizedDescription }
                return
            }
            DispatchQueue.main.async { self.running = false; self.task = nil; self.show(out) }
        }
    }

    func cancel() { task?.terminate() }

    private func show(_ o: Object) {
        if let e = o["error"] as? String { error = e; return }
        answer = o["answer"] as? String
        steps = ((o["operations"] as? [Object]) ?? []).map { r in
            let op = (r["operation"] as? Object) ?? [:]
            let params = ((op["params"] as? Object) ?? [:]).sorted { $0.key < $1.key }.map { "\($0.key) \($0.value)" }.joined(separator: " · ")
            let status = (r["status"] as? String) ?? ""
            var detail = (r["refused"] as? String) ?? ""
            if status == "answered", let res = r["result"], let d = try? JSONSerialization.data(withJSONObject: res, options: [.sortedKeys]) {
                detail = String(String(decoding: d, as: UTF8.self).prefix(220))
            }
            return AskStep(type: (op["type"] as? String) ?? "?", target: (r["target_name"] as? String) ?? ((op["target"] as? String) ?? ""),
                           params: params, status: status, detail: detail, commands: (r["engine_commands"] as? [String]) ?? [])
        }
        let rounds = (o["rounds"] as? [Object]) ?? []
        let secs = rounds.compactMap { (($0["telemetry"] as? Object)?["wall_s"] as? NSNumber)?.doubleValue }.reduce(0, +)
            + ((((o["answer_telemetry"] as? Object)?["wall_s"]) as? NSNumber)?.doubleValue ?? 0)
        let grounded = (o["grounded"] as? Bool) == true
        meta = String(format: "%@ · %d planning round%@ · %.0f s · %@", (o["model"] as? String) ?? "local model", rounds.count, rounds.count == 1 ? "" : "s", secs,
                      grounded ? "answer checked against results" : "answer not fully grounded: read the steps")
    }
}

struct AskPanel: View {
    @ObservedObject var model: Library
    @ObservedObject var ask: InfinityAsk
    @Binding var open: Bool
    var body: some View {
        VStack(alignment: .leading, spacing: 9) {
            HStack {
                Label("Ask INFINITY", systemImage: "sparkles").font(.system(size: 13.5, weight: .semibold)).foregroundStyle(askAccent)
                Spacer()
                Button { open = false } label: { Image(systemName: "xmark").font(.system(size: 11, weight: .bold)) }.buttonStyle(.plain).foregroundStyle(.secondary)
            }
            HStack(spacing: 6) {
                TextField("Ask about this room or request an edit", text: $ask.request).textFieldStyle(.roundedBorder)
                    .onSubmit { if !ask.request.isEmpty { ask.ask(ask.request, model: model) } }.disabled(ask.running)
                if ask.running { Button("Stop") { ask.cancel() } }
                else { Button("Ask") { ask.ask(ask.request, model: model) }.disabled(ask.request.isEmpty).keyboardShortcut(.return, modifiers: .command) }
            }
            if ask.running {
                HStack(spacing: 8) { ProgressView().controlSize(.small); Text("Planning with the local model and checking against the room… usually under a minute, longer when it measures the floor first").font(.system(size: 11)).foregroundStyle(.secondary) }
            }
            if let e = ask.error { Text(e).font(.system(size: 11.5)).foregroundStyle(.orange).lineLimit(4) }
            if let a = ask.answer { Text(a).font(.system(size: 12.5)).fixedSize(horizontal: false, vertical: true) }
            if !ask.steps.isEmpty {
                ScrollView {
                    VStack(alignment: .leading, spacing: 6) {
                        ForEach(ask.steps) { s in step(s) }
                    }
                }.frame(height: min(230, CGFloat(ask.steps.count) * 64))
            }
            if let m = ask.meta { Text(m).font(.system(size: 10.5)).foregroundStyle(.tertiary) }
            Text("Edits it proposes stay unapplied until you apply them, and remain candidate edits you can undo.").font(.system(size: 10.5)).foregroundStyle(.tertiary)
        }
        .padding(13).frame(width: 400, alignment: .leading)
        .background(.regularMaterial, in: RoundedRectangle(cornerRadius: 14))
    }
    @ViewBuilder private func step(_ s: AskStep) -> some View {
        VStack(alignment: .leading, spacing: 2) {
            HStack(spacing: 6) {
                Image(systemName: icon(s.status)).foregroundStyle(colour(s.status)).font(.system(size: 11))
                Text(s.type).font(.system(size: 11.5, weight: .semibold, design: .monospaced))
                Text(s.target).font(.system(size: 11.5)).foregroundStyle(.secondary).lineLimit(1)
                Spacer()
                if !s.commands.isEmpty {
                    if isApplied(s) { Text("Applied").font(.system(size: 11, weight: .medium)).foregroundStyle(askAccent) }
                    else {
                        Button("Apply") { s.commands.forEach { model.nebulaAction($0) }; ask.applied.insert(s.id) }
                            .font(.system(size: 11.5, weight: .medium)).help(s.commands.joined(separator: "  "))
                    }
                }
            }
            if !s.params.isEmpty { Text(s.params).font(.system(size: 10.5).monospacedDigit()).foregroundStyle(.secondary).lineLimit(2) }
            if !s.detail.isEmpty { Text(s.detail).font(.system(size: 10.5)).foregroundStyle(s.status == "answered" ? Color.secondary : Color.orange).lineLimit(3) }
        }
        .padding(7).frame(maxWidth: .infinity, alignment: .leading).background(.white.opacity(0.05), in: RoundedRectangle(cornerRadius: 8))
    }
    // applied and still in the candidate (an undo or reset takes it out again)
    private func isApplied(_ s: AskStep) -> Bool {
        ask.applied.contains(s.id) && s.commands.allSatisfy { !$0.hasPrefix("edit:") || model.editLog.contains(String($0.dropFirst(5))) }
    }
    private func icon(_ s: String) -> String { ["answered": "text.magnifyingglass", "ready to apply": "wand.and.stars", "refused": "nosign", "escalated": "person.crop.circle.badge.questionmark"][s] ?? "circle" }
    private func colour(_ s: String) -> Color { s == "ready to apply" ? askAccent : s == "answered" ? .secondary : .orange }
}

// What the person is looking at: immutable observed reality, a local candidate, a simulation, or a review.
struct RealityStateBanner: View {
    @ObservedObject var model: Library
    var body: some View {
        let edited = ((model.nebulaStatus["edited"] as? NSNumber)?.intValue ?? 0)
        let comparing = (model.nebulaStatus["compare"] as? Bool) == true
        let state = (model.nebulaStatus["candidate"] as? String) ?? "original"
        let bodies = (model.nebulaStatus["bodies"] as? [[String: Any]]) ?? []
        let moving = bodies.contains { (($0["speed"] as? NSNumber)?.doubleValue ?? 0) > 0.05 }
        let unknown = (model.nebulaStatus["unknown_view"] as? Bool) == true
        let (title, symbol, detail): (String, String, String) =
            comparing ? ("Observed reality", "camera.aperture", "Showing the capture while comparing; your candidate is kept")
            : state == "approved" ? ("Candidate approved", "checkmark.seal", "Approved for this session; publishing goes through INFINITY review")
            : edited > 0 ? ("Editing a local candidate", "pencil.and.outline", "\(edited) change\(edited == 1 ? "" : "s") · nothing is written to the pack")
            : ("Observed reality", "camera.aperture", "The reconstruction as photographed")
        HStack(spacing: 7) {
            Image(systemName: symbol).foregroundStyle(edited > 0 && !comparing ? Color.orange : askAccent)
            Text(title).font(.system(size: 12, weight: .semibold))
            Text(detail).font(.system(size: 11)).foregroundStyle(.secondary)
            if !bodies.isEmpty { Divider().frame(height: 12); Label("\(bodies.count) authored object\(bodies.count == 1 ? "" : "s")", systemImage: "shippingbox").font(.system(size: 11, weight: .medium)).foregroundStyle(.secondary) }
            if moving { Divider().frame(height: 12); Label("Simulating", systemImage: "atom").font(.system(size: 11, weight: .medium)).foregroundStyle(askAccent) }
            if unknown { Divider().frame(height: 12); Label("Unseen tinted", systemImage: "questionmark.square.dashed").font(.system(size: 11, weight: .medium)).foregroundStyle(.orange) }
        }
        .padding(.horizontal, 12).padding(.vertical, 6).background(.ultraThinMaterial, in: Capsule())
        .help("Observed reality is never changed by edits. Candidate edits are local and reversible; persistent changes need an approved INFINITY proposal.")
    }
}
