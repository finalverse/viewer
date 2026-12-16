import AppKit
import SwiftUI

// Private design proposals do not confer publication authority. A compiler run
// can replace its draft; it never passes commands to the INFINITY review gate.
final class Worldseed: ObservableObject {
    struct Plan: Decodable {
        let id, style, model: String
        let parcels, budget: Int
    }
    static let projects = FileManager.default.homeDirectoryForCurrentUser.appendingPathComponent("FinalProjects")
    static let evidence = projects.appendingPathComponent("_evidence/worldseed")
    static let auroraOptions = ["aurora-botanical", "aurora-grove"]
    static let options = ["grove", "court", "tide"] + auroraOptions + ["promethean-grove", "promethean-soffit", "veritas-grove", "sylvan-dusk","trial","meadow","herbarium"]
    static func reviewFolder(_ id: String) -> URL {
        if ["trial","meadow","herbarium"].contains(id) {return projects.appendingPathComponent("_workspace/worldgenesis/library/"+id+".fixture")}
        if id == "sylvan-dusk" {return projects.appendingPathComponent("_evidence/photon2/folio/grove")}
        if id == "veritas-grove" {
            return projects.appendingPathComponent("_evidence/veritas/viewer").appendingPathComponent(id)
        }
        if ["promethean-grove", "promethean-soffit"].contains(id) {
            return projects.appendingPathComponent("_evidence/promethean/viewer").appendingPathComponent(id)
        }
        if auroraOptions.contains(id) {
            return projects.appendingPathComponent("_evidence/aurora/viewer").appendingPathComponent(id)
        }
        return evidence.appendingPathComponent(id)
    }
    static let comparisonOptions = options + ["garden-review"]
    static let launcher = projects.appendingPathComponent("_workspace/scripts/fv-worldseed")
    var generationAvailable: Bool { FileManager.default.isExecutableFile(atPath: Self.launcher.path) }
    static let draftRoot = evidence.appendingPathComponent("draft")
    static let draftCatalog = draftRoot.appendingPathComponent("preview/catalog.json")
    @Published var prompt = "" {
        didSet { if prompt != oldValue { pendingPlan = nil } }
    }
    @Published private(set) var pendingPlan: Plan?
    private var candidatePlan: Plan?
    @Published private(set) var progress = ""
    @Published private(set) var running = false
    @Published private(set) var stopping = false
    @Published private(set) var image: NSImage?
    @Published private(set) var draft: Destination?
    private var job: Process?
    private var timeout: DispatchWorkItem?

    init() {
        loadDraft()
    }
    private func loadDraft() {
        let file = Self.draftRoot.appendingPathComponent("storm.png")
        image = NSImage(contentsOf: file)
        if let data = try? Data(contentsOf: Self.draftCatalog) {
            draft = (try? JSONDecoder().decode([Destination].self, from: data))?.first
        } else {
            draft = nil
        }
    }
    var canGenerate: Bool {
        generationAvailable && !running && !prompt.trimmingCharacters(in: .whitespacesAndNewlines).isEmpty &&
            prompt.utf8.count <= 4096 && !prompt.contains("\0")
    }
    func plan() {
        guard canGenerate else { return }
        pendingPlan = nil
        candidatePlan = nil
        run(planning: true, input: prompt.trimmingCharacters(in: .whitespacesAndNewlines))
    }
    func generate() {
        guard canGenerate, let proposal = pendingPlan else { return }
        run(planning: false, input: proposal.id)
    }
    private func run(planning: Bool, input: String) {
        let process = Process(), pipe = Pipe()
        process.executableURL = Self.launcher
        process.arguments = [planning ? "plan" : "generate", input]
        process.standardOutput = pipe
        process.standardInput = FileHandle.nullDevice
        do { try process.run() } catch {
            progress = error.localizedDescription
            return
        }
        job = process
        running = true
        progress = planning ? "Interpreting your request…" : "Preparing a private draft…"
        let limit = DispatchWorkItem { [weak self] in self?.cancel() }
        timeout = limit
        DispatchQueue.main.asyncAfter(deadline:.now()+600, execute:limit)
        DispatchQueue.global(qos: .utility).async {
            let stream = pipe.fileHandleForReading
            var remainder = Data()
            while true {
                let bytes = stream.availableData
                guard !bytes.isEmpty else {break}
                remainder.append(bytes)
                while let i = remainder.firstIndex(of: 10) {
                    let line = String(decoding: remainder[..<i].prefix(1024), as: UTF8.self)
                    remainder.removeSubrange(...i)
                    guard !line.isEmpty else { continue }
                    DispatchQueue.main.async {
                        guard self.job === process, !self.stopping else {return}
                        if planning, line.hasPrefix("PLAN ") {
                            let payload = Data(line.dropFirst(5).utf8)
                            self.candidatePlan = try? JSONDecoder().decode(Plan.self, from: payload)
                        } else {
                            self.progress = line
                        }
                    }
                }
                if remainder.count > 8192 {remainder.removeAll()}
            }
            process.waitUntilExit()
            DispatchQueue.main.async {
                guard self.job === process else {return}
                self.timeout?.cancel()
                self.timeout = nil
                self.job = nil
                self.running = false
                if self.stopping {
                    self.progress = "Generation stopped."
                } else if process.terminationStatus == 0 {
                    if planning {
                        self.pendingPlan = self.candidatePlan
                        self.candidatePlan = nil
                        self.progress = self.pendingPlan == nil ? "No validated plan returned." : "Review the plan before generating."
                    } else {
                        self.loadDraft()
                        self.pendingPlan = nil
                        self.progress = self.image == nil ? "No preview image returned." : "Draft ready for review."
                    }
                } else {
                    if !self.progress.hasPrefix("Could not") {
                        self.progress = "Draft runner stopped (\(process.terminationStatus))."
                    }
                }
                self.stopping = false
            }
        }
    }
    func cancel() {
        guard let task = job, task.isRunning, !stopping else {return}
        stopping = true
        progress = "Stopping generation…"
        task.terminate()
    }
}

private let sea = Color(red:0.63,green:0.89,blue:0.82)

struct DistrictReview: View {
    @ObservedObject var library: Library
    @ObservedObject var seed: Worldseed
    @Environment(\.dismiss) private var dismiss
    @State private var choice:String = "grove"
    private var options: [Destination] {
        Worldseed.comparisonOptions.compactMap { key in library.entries.first { $0.id == key } }
    }
    private var reviewingDraft: Bool {choice == "_draft"}
    private var selected: Destination? {
        reviewingDraft ? seed.draft : options.first { $0.id == choice }
    }

    private func tile(_ key: String, _ title: String, _ image:NSImage? = nil) -> some View {
        Button {choice = key} label:{
            ZStack(alignment:.bottomLeading) {
                if let image {
                    GeometryReader { frame in
                        Image(nsImage:image).resizable().scaledToFill()
                            .frame(width:frame.size.width,height:frame.size.height).clipped()
                    }
                } else { Cover(slug:key) }
                LinearGradient(colors:[.clear,.black.opacity(0.84)],startPoint:.top,endPoint:.bottom)
                Text(title).font(.system(size:14,weight:.semibold)).lineLimit(1).padding(12)
            }
            .frame(height:96)
            .clipShape(RoundedRectangle(cornerRadius:10))
            .overlay(RoundedRectangle(cornerRadius:10).stroke(choice == key ? sea : .white.opacity(0.12), lineWidth:choice == key ? 2:1))
        }
        .buttonStyle(.plain)
        .accessibilityLabel("Preview " + title)
        .accessibilityAddTraits(choice == key ? .isSelected : [])
    }

    private func preview(_ id: String) -> NSImage? {
        guard Worldseed.options.contains(id) else { return nil }
        return NSImage(contentsOf: Worldseed.reviewFolder(id).appendingPathComponent("storm.png"))
    }
    private var composer: some View {
        VStack(alignment:.leading,spacing:8) {
            HStack {
                Image(systemName:"sparkles").foregroundStyle(sea)
                TextField("Describe a district to generate  ·  描述你想创建的街区",text:$seed.prompt)
                    .textFieldStyle(.plain).disabled(seed.running)
                    .accessibilityLabel("World description")
                    .onSubmit { if seed.pendingPlan == nil { seed.plan() } }
                if seed.running {
                    ProgressView().controlSize(.small)
                    Button("Cancel"){seed.cancel()}.disabled(seed.stopping)
                } else if seed.pendingPlan != nil {
                    Button("Generate private draft"){seed.generate()}.disabled(!seed.canGenerate)
                } else {
                    Button("Plan draft"){seed.plan()}.disabled(!seed.canGenerate)
                }
            }
            if let plan = seed.pendingPlan {
                Text("Proposed: \(plan.style.capitalized) · \(plan.parcels) parcels · at most \(plan.budget) new triangles")
                    .font(.caption.bold())
                Text("Local model: \(plan.model). This draft cannot publish or change the Reading Garden.")
                    .font(.caption).foregroundStyle(.secondary)
            }
            if !seed.generationAvailable {
                Text("Local generation is not installed in this build. You can still open existing review worlds.")
                    .font(.caption).foregroundStyle(.secondary)
            } else if !seed.progress.isEmpty {
                Text(seed.progress).font(.caption).foregroundStyle(.secondary).lineLimit(2)
            }
        }
        .padding(12)
        .background(.white.opacity(0.065),in: RoundedRectangle(cornerRadius:10))
    }

    var body: some View {
        VStack(spacing:14) {
            HStack(spacing:12) {
                Image(systemName:"leaf").foregroundStyle(sea)
                Text("WORLDSEED").tracking(1.8).font(.caption.bold()).foregroundStyle(sea)
                Text("Knowledge District").font(.system(size:22,weight:.medium,design:.serif))
                Spacer()
                Text("Private proposals").foregroundStyle(.secondary)
                Button("Done"){dismiss()}.keyboardShortcut(.cancelAction)
            }
            ScrollView(.horizontal) {
                HStack(spacing:10) {
                    ForEach(options) { item in tile(item.id,item.title,preview(item.id)).frame(width:160) }
                    if let image=seed.image { tile("_draft","Your draft",image).frame(width:160) }
                }
            }
            ZStack {
                Color.black
                if reviewingDraft, let image=seed.image {
                    Image(nsImage:image).resizable().scaledToFit().accessibilityLabel("Draft render")
                } else if let image = preview(choice) {
                    Image(nsImage:image).resizable().scaledToFit().accessibilityLabel("Generated view of " + choice)
                } else {
                    Text(choice == "garden-review" ? "Approved Reading Garden · open read-only" : "Preview unavailable")
                }
            }.clipShape(RoundedRectangle(cornerRadius:12))
            HStack {
                VStack(alignment:.leading,spacing:4) {
                    Text(selected?.title ?? "Draft study").font(.title2.bold())
                    Text(selected?.summary ?? "Generated preview only").foregroundStyle(.secondary).lineLimit(2)
                }
                Spacer()
                Button {
                    guard let selected else {return}
                    dismiss()
                    library.open(selected, draft:reviewingDraft)
                } label: {
                    Label("Walk through",systemImage:"figure.walk")
                        .font(.headline).foregroundStyle(.black).padding(.vertical,10).padding(.horizontal,16)
                        .background(sea,in:Capsule())
                }.buttonStyle(.plain).disabled(selected == nil || (reviewingDraft && seed.running))
            }
            composer
        }
        .padding(20)
        .frame(width:min(948,(NSScreen.main?.visibleFrame.width ?? 1100)-70),
               height:min(770,(NSScreen.main?.visibleFrame.height ?? 900)-110))
        .background(Color(red:0.055,green:0.078,blue:0.085))
        .onAppear {if let id = library.active?.id, Worldseed.comparisonOptions.contains(id) {choice=id}}
    }
}
