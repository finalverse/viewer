import SwiftUI
import AppKit
import CryptoKit

// INFINITY review: list publication proposals written by the reality evolution loop (finalverse tools/infinity),
// show each accepted change with its measured effect and the baseline / candidate renders, and record a person's
// decision next to the proposal. The Viewer never edits a proposal, a pack or a world; it only writes decision.json.
struct InfinityChange: Identifiable {
    let id: String, type: String, params: String, metric: String, diagnosis: String
}

struct InfinityProposal: Identifiable {
    let id: String              // folder path
    let folder: URL
    let name: String
    let world: String
    let view: String
    let status: String
    let candidate: String
    let proposalSHA: String
    let changes: [InfinityChange]
    let baseline: URL?
    let candidateImage: URL?
    var decision: [String: Any]?
}

final class InfinityReview: ObservableObject {
    @Published var root: URL
    @Published var proposals: [InfinityProposal] = []
    @Published var selection: String?
    @Published var error: String?

    init() {
        let env = ProcessInfo.processInfo.environment["FINALVERSE_INFINITY_PROPOSALS"]
        root = env.map { URL(fileURLWithPath: $0) } ??
            FileManager.default.homeDirectoryForCurrentUser.appendingPathComponent("FinalProjects/_workspace/sentience/review")
    }

    func choose() {
        let panel = NSOpenPanel()
        panel.canChooseDirectories = true; panel.canChooseFiles = false; panel.directoryURL = root
        panel.prompt = "Review"
        if panel.runModal() == .OK, let url = panel.url { root = url; load() }
    }

    func load() {
        error = nil
        var found: [InfinityProposal] = []
        let fm = FileManager.default
        // A proposal folder holds publication-proposal.json; accept the chosen folder itself or up to two levels below.
        var folders: [URL] = [root]
        for level in 0..<2 {
            let parents = level == 0 ? [root] : folders.filter { $0 != root }
            for parent in parents {
                let kids = (try? fm.contentsOfDirectory(at: parent, includingPropertiesForKeys: [.isDirectoryKey], options: [.skipsHiddenFiles])) ?? []
                folders += kids.filter { (try? $0.resourceValues(forKeys: [.isDirectoryKey]).isDirectory) == true }
            }
        }
        for folder in Set(folders) {
            let file = folder.appendingPathComponent("publication-proposal.json")
            guard let data = try? Data(contentsOf: file),
                  let p = try? JSONSerialization.jsonObject(with: data) as? [String: Any] else { continue }
            let world = (p["world"] as? [String: Any])?["title"] as? String ?? "Unknown world"
            let view = (p["view"] as? [String: Any])?["name"] as? String ?? "—"
            let changes = (p["changes"] as? [[String: Any]] ?? []).map { c -> InfinityChange in
                let params = (c["params"] as? [String: Any] ?? [:]).map { "\($0.key)=\($0.value)" }.sorted().joined(separator: ", ")
                return InfinityChange(id: c["id"] as? String ?? "?", type: c["type"] as? String ?? "?", params: params,
                                      metric: c["metric"] as? String ?? "", diagnosis: c["diagnosis"] as? String ?? "")
            }
            let images = p["images"] as? [String: String] ?? [:]
            let decisionURL = folder.appendingPathComponent("decision.json")
            let decision = (try? Data(contentsOf: decisionURL)).flatMap { try? JSONSerialization.jsonObject(with: $0) as? [String: Any] }
            found.append(InfinityProposal(
                id: folder.path, folder: folder, name: folder.lastPathComponent, world: world, view: view,
                status: p["status"] as? String ?? "unknown", candidate: p["candidate_sha256"] as? String ?? "",
                proposalSHA: SHA256.hash(data: data).map { String(format: "%02x", $0) }.joined(),
                changes: changes,
                baseline: images["baseline"].map { folder.appendingPathComponent($0) },
                candidateImage: images["candidate"].map { folder.appendingPathComponent($0) },
                decision: decision))
        }
        proposals = found.sorted { $0.name < $1.name }
        if proposals.isEmpty { error = "No publication proposals in \(root.path)" }
        if selection == nil || !proposals.contains(where: { $0.id == selection }) { selection = proposals.first?.id }
    }

    /// Record the decision. Writes only decision.json; publication itself stays a separate, deliberate step.
    func decide(_ p: InfinityProposal, approve: Bool, note: String) {
        guard p.decision == nil, p.status == "awaiting-authorization", !p.changes.isEmpty else { return }
        let record: [String: Any] = [
            "schema": "finalverse.infinity-decision/1",
            "decision": approve ? "approved" : "rejected",
            "proposal_sha256": p.proposalSHA,
            "candidate_sha256": p.candidate,
            "changes": p.changes.map { $0.id },
            "decided_by": NSUserName(),
            "decided_at": ISO8601DateFormatter().string(from: Date()),
            "surface": "Finalverse Viewer X",
            "note": note,
            "effect": "decision recorded; nothing is written to the pack or world by the Viewer"]
        do {
            let data = try JSONSerialization.data(withJSONObject: record, options: [.prettyPrinted, .sortedKeys])
            try data.write(to: p.folder.appendingPathComponent("decision.json"), options: [.withoutOverwriting])
            load()
        } catch { self.error = "Could not record the decision: \(error.localizedDescription)" }
    }
}

struct InfinityReviewView: View {
    @ObservedObject var review: InfinityReview
    @Environment(\.dismiss) var dismiss
    @State private var note = ""

    var body: some View {
        VStack(alignment: .leading, spacing: 12) {
            HStack {
                Text("INFINITY proposals").font(.title.bold())
                Spacer()
                Button("Folder…") { review.choose() }
                Button("Reload") { review.load() }.keyboardShortcut("r", modifiers: .command)
                Button("Done") { dismiss() }.keyboardShortcut(.defaultAction)
            }
            Text(review.root.path).font(.caption).foregroundStyle(.secondary).lineLimit(1).truncationMode(.middle)
            if let e = review.error { Text(e).foregroundStyle(.orange) }
            HStack(alignment: .top, spacing: 16) {
                List(review.proposals, selection: $review.selection) { p in
                    VStack(alignment: .leading, spacing: 2) {
                        Text(p.name).font(.headline)
                        Text("\(p.view) · \(p.changes.count) change\(p.changes.count == 1 ? "" : "s")").font(.caption).foregroundStyle(.secondary)
                        Text(label(p)).font(.caption2).foregroundStyle(colour(p))
                    }.tag(p.id)
                }.frame(width: 220)
                if let p = review.proposals.first(where: { $0.id == review.selection }) { detail(p) } else { Spacer() }
            }
        }.padding(22).frame(width: 1040, height: 640).onAppear { review.load() }
    }

    func label(_ p: InfinityProposal) -> String {
        if let d = p.decision?["decision"] as? String { return d.capitalized }
        return p.changes.isEmpty ? "No accepted change" : "Awaiting decision"
    }
    func colour(_ p: InfinityProposal) -> Color {
        switch p.decision?["decision"] as? String { case "approved": return .green; case "rejected": return .red; default: return .secondary }
    }

    @ViewBuilder func detail(_ p: InfinityProposal) -> some View {
        VStack(alignment: .leading, spacing: 10) {
            Text("\(p.world) · \(p.view)").font(.title3.bold())
            if p.changes.isEmpty {
                Text("The loop accepted no change for this case. Nothing to authorise; escalations are in the run folder.").foregroundStyle(.secondary)
            }
            ForEach(p.changes) { c in
                VStack(alignment: .leading, spacing: 1) {
                    Text("\(c.id)  \(c.type)").font(.body.monospaced())
                    Text("\(c.params)  ·  \(c.metric)").font(.caption).foregroundStyle(.secondary)
                }
            }
            HStack(spacing: 10) {
                image(p.baseline, "Baseline")
                image(p.candidateImage, "Candidate")
            }
            if let d = p.decision {
                Text("\((d["decision"] as? String ?? "").capitalized) by \(d["decided_by"] as? String ?? "?") at \(d["decided_at"] as? String ?? "?")")
                    .foregroundStyle(colour(p))
            } else if !p.changes.isEmpty && p.status == "awaiting-authorization" {
                HStack {
                    TextField("Note (optional)", text: $note).textFieldStyle(.roundedBorder)
                    Button("Reject") { review.decide(p, approve: false, note: note); note = "" }
                    Button("Approve") { review.decide(p, approve: true, note: note); note = "" }.buttonStyle(.borderedProminent)
                }
                Text("Approving records your decision next to the proposal. It does not change the pack or world.")
                    .font(.caption).foregroundStyle(.secondary)
            }
            HStack {
                Button("Show in Finder") { NSWorkspace.shared.activateFileViewerSelecting([p.folder.appendingPathComponent("publication-proposal.json")]) }
                Spacer()
                Text("proposal \(String(p.proposalSHA.prefix(12)))").font(.caption2.monospaced()).foregroundStyle(.secondary)
            }
        }
    }

    @ViewBuilder func image(_ url: URL?, _ title: String) -> some View {
        VStack(alignment: .leading, spacing: 4) {
            Text(title).font(.caption).foregroundStyle(.secondary)
            if let url, let img = NSImage(contentsOf: url) {
                Image(nsImage: img).resizable().aspectRatio(contentMode: .fit).frame(maxWidth: 380).cornerRadius(4)
            } else {
                Rectangle().fill(.quaternary).frame(width: 380, height: 214).overlay(Text("No render").foregroundStyle(.secondary))
            }
        }
    }
}
