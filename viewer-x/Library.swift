import AppKit
import UniformTypeIdentifiers
import SwiftUI

struct Destination: Decodable, Identifiable {
    let id, edition, title, area, summary, artwork: String
    let payload: String?
    let bytes: Int
    let zones: [String:String]
}
typealias Object = [String:Any]

struct Configuration: Decodable {
    let defaultRenderSize: String?
    let renderer, media, catalog: String
    static func read() throws -> Configuration {
        let url = Bundle.main.resourceURL!.appendingPathComponent("runtime.json")
        return try JSONDecoder().decode(Self.self, from: Data(contentsOf: url))
    }
}

enum LibraryError: LocalizedError {
    case message(String)
    var errorDescription: String? { if case let .message(text) = self { return text }; return nil }
}
func readObject(_ file: URL) throws -> Object {
    guard let object = try JSONSerialization.jsonObject(with: Data(contentsOf:file)) as? Object else {
        throw LibraryError.message("The scene description could not be read.")
    }
    return object
}
enum RenderSize: String, CaseIterable {
    case hd = "1280x720"
    case fullHD = "1920x1080"
    case ultraHD = "3840x2160"

    var label: String {
        switch self {
        case .hd: return "HD · 720p"
        case .fullHD: return "Full HD · 1080p"
        case .ultraHD: return "4K UHD · 2160p"
        }
    }
}
final class Library: ObservableObject {
    @Published var renderSize: RenderSize = .hd
    func chooseRenderSize(_ size: RenderSize) {
        renderSize = size
        UserDefaults.standard.set(size.rawValue, forKey: "stormRenderSize")
    }
    @Published var districtOpen = false
    var hasDistrict: Bool { entries.contains { Worldseed.options.contains($0.id) } }
    private var isDraft = false
    private var districtNavigation: WorldseedNavigation?
    private var districtWalkTimer: Timer?
    private var switchProbeIndex = 0
    var district: Bool { isDraft || Worldseed.options.contains(active?.id ?? "") }
    @Published var entries = [Destination]()
    @Published var active: Destination?
    @Published var ready = false
    @Published var busy = false
    @Published var message: String?
    @Published var directory: URL?
    @Published var arrival: UInt64 = 0
    @Published var station = 0
    @Published var storage: Object = [:]
    @Published var sourceOpen = false
    private let worker = DispatchQueue(label:"org.finalverse.pack-worker", qos:.userInitiated)
    private var config: Configuration?
    var radianceEngine: AnyObject?
    // NEBULA: in-process neural-physical engine (Gaussian reconstruction + editable physical objects)
    @Published var nebula = false
    @Published var nebulaMode = 0
    @Published var nebulaStatus: Object = [:]
    @Published var annotations: [Object] = []
    @Published var diagnostics = ProcessInfo.processInfo.environment["NEBULA_DIAGNOSTICS"] == "1"
    private var statusTimer: Timer?
    // HORIZON: the candidate-edit commands applied so far, so INFINITY validates against the same candidate state
    private(set) var editLog: [String] = []
    private var redoLog: [String] = []
    let infinityAsk = InfinityAsk()
    @Published var askOpen = false
    var scenePath: String? { scene?.path }
    func nebulaEntities() -> [Object] { radianceEngine.flatMap { FVSurface.entities(of: $0) as? [Object] } ?? [] }
    private var editGroups:[Int] = []
    private var redoGroups:[Int] = []
    func applyProposal(_ names:[String], expected:[String]) -> Bool {
        guard let engine = radianceEngine, !names.isEmpty else {return false}
        if names.count == 1, let cmd = names.first,
           cmd.hasPrefix("spawn:") || cmd.hasPrefix("edit:select:") || ["edit:undo","edit:reject"].contains(cmd) {
            nebulaAction(cmd); return true
        }
        guard names.allSatisfy({$0.hasPrefix("edit:")}) else {return false}
        let commands = names.map{String($0.dropFirst(5))}
        guard FVSurface.applyBatch(commands,engine:engine,identities:expected) else {return false}
        editEpoch += 1;editGroups.append(commands.count);redoGroups.removeAll()
        editLog.append(contentsOf:commands);redoLog.removeAll();refreshNebula()
        return true
    }
    func nebulaAction(_ name: String) {
        guard let engine = radianceEngine else { return }
        editEpoch += 1
        FVSurface.engine(engine, action: name)
        if name.hasPrefix("edit:") {
            let c = String(name.dropFirst(5)), verb = c.split(separator: ":").first.map(String.init) ?? ""
            if ["hide", "show", "move", "rotate", "replace", "isolate", "reset"].contains(verb) { editLog.append(c); editGroups.append(1); redoGroups.removeAll(); redoLog.removeAll() }
            else if verb == "undo", let count = editGroups.popLast() { redoGroups.append(count); for _ in 0..<count { if let last=editLog.popLast(){redoLog.append(last)} } }
            else if verb == "redo", let count = redoGroups.popLast() { editGroups.append(count); for _ in 0..<count { if let next=redoLog.popLast(){editLog.append(next)} } }
            else if verb == "reset-all" || verb == "reject" { editLog.removeAll(); redoLog.removeAll(); editGroups=[];redoGroups=[] }
        }
        if name.hasPrefix("mode:"), let m = Int(name.dropFirst(5)) { nebulaMode = m }
        refreshNebula()
    }
    func nebulaKey(_ key: String, down: Bool) { if let engine = radianceEngine { FVSurface.engine(engine, key: key, down: down) } }
    private func refreshNebula() {
        guard nebula, let engine = radianceEngine else { return }
        nebulaStatus = (FVSurface.status(of: engine) as? Object) ?? [:]
        annotations = nebulaMode == 3 ? ((FVSurface.annotations(of: engine) as? [Object]) ?? []) : []
    }
    private func startNebulaStatus() {
        statusTimer?.invalidate()
        statusTimer = Timer.scheduledTimer(withTimeInterval: 1.0/15.0, repeats: true) { [weak self] _ in self?.refreshNebula() }
    }
    var nebulaSource: Object? { (recipe["representations"] as? [Object])?.first { $0["type"] as? String == "gaussian-splat-hierarchy" } }
    private(set) var camera = Object()
    @Published private(set) var cameraSequence = 0
    @Published private(set) var sunStrength = 1.0
    @Published var photonState=1
    @Published var partitionClosed=false
    @Published var lampOffset=0.0
    @Published var refine=false
    func lighting(_ state:Int){photonState=state;send(flight:0)}
    // LUCID presentation: scene-linear exposure and display transform (Radiance engine).
    @Published var exposureAuto=true
    @Published var exposureLocked=false
    @Published var exposureCompensation=0.0
    @Published var displayTransform="agx"
    func setExposure(auto:Bool?=nil,locked:Bool?=nil,compensation:Double?=nil,transform:String?=nil) {
        if let auto { exposureAuto=auto; if auto { exposureLocked=false } }
        if let locked { exposureLocked=locked }
        if let compensation { exposureCompensation=min(3,max(-3,compensation)) }
        if let transform { displayTransform=transform }
        send(flight:0)
    }
    @Published var blueWall=false
    @Published var component=0
    @Published var lampPower=1.0
    @Published var previousPower:Double?
    var dusk:Bool {["sylvan-dusk","trial","meadow","herbarium"].contains(active?.id ?? "") && recipe["sylvan_entity"] as? String=="reading:west:-1"}
    func reading(_ power:Double) {
        guard dusk, ready, power.isFinite, (0...1).contains(power), power != lampPower else{return}
        previousPower=lampPower;lampPower=power;editEpoch+=1;send(flight:0)
        NSLog("SYLVAN applied %.2f sequence %d",power,sequence)
    }
    func undoReading(){if let power=previousPower {reading(power);previousPower=nil}}
    func applyReading(_ commands:[String],target:String)->Bool {
        guard dusk,ready,target=="reading:west:-1",commands==["preview-half-west"] else{return false}
        reading(0.5);return true
    }
    private var readingPass=0
    private func filmWalk() {
        let token=generation, start=ProcessInfo.processInfo.systemUptime
        // seconds, east, height, south, yaw, pitch, vertical field
        // Follow the gap between research beds and approach around the west post.
        let sanctuary = ["meadow","herbarium","trial"].contains(active?.id ?? "")
        let stops:[[Double]]=sanctuary ? [
          [0,0,1.65,12.6,0,0.035,54],[3,0.35,1.52,8.94,-0.655,-0.18,53],
          [5.6,0.12,1.26,4.13,0.77,-0.33,54],[8,0,1.54,0.72,1.40,-0.09,63],
          [11,-4.80,1.55,0.72,0.65,0.08,63],[12.5,-5.36,1.55,1.56,0.19,0.12,63],
          [15,-5.84,1.36,-0.12,0,-0.405,55],[17,-5.84,1.36,-0.12,0,-0.405,55],
          [19,-6.34,1.46,0.15,-0.31,0.57,64],[21,-6.34,1.46,0.15,-0.31,0.57,64],
          [24,-5.36,1.55,1.56,0.19,0.12,63],[25.5,-4.8,1.55,0.72,0.65,0.08,63],
          [29,0,1.54,0.72,1.4,-0.09,63],[32,0,1.6,5,0.32,0.035,56],
          [35,0,1.65,12.6,0,0.035,54]
        ] : [
          [0,0,1.65,12.6,0,0.05,54],[5,0,1.65,2.6,0.85,0.04,60],
          [9,-5.36,1.55,1.56,0.19,0.12,63],[11,-5.36,1.55,1.56,0.19,0.12,63],
          [14,-5.84,1.36,-0.12,0,-0.405,55],[16,-5.84,1.36,-0.12,0,-0.405,55],
          [19,-6.34,1.46,0.15,-0.31,0.57,64],[21,-6.34,1.46,0.15,-0.31,0.57,64],
          [24,-5.36,1.55,1.56,0.19,0.12,63],[26,-5.36,1.55,1.56,0.19,0.12,63],
          [30,0,1.65,2.6,0.85,0.04,60],[35,0,1.65,12.6,0,0.05,54]]
        districtWalkTimer=Timer.scheduledTimer(withTimeInterval:1.0/60,repeats:true){[weak self] t in
            guard let self,self.generation==token else {t.invalidate();return}
            let sec=ProcessInfo.processInfo.systemUptime-start
            guard let k=stops.indices.dropFirst().first(where:{stops[$0][0]>=sec}) else {t.invalidate();NSLog("SYLVAN film complete");return}
            let a=stops[k-1],b=stops[k],u=(sec-a[0])/(b[0]-a[0])
            func val(_ j:Int)->Double {a[j]+(b[j]-a[j])*u*u*(3-2*u)}
            self.pose["eye"]=[val(1),val(2),val(3)]
            self.pose["yaw"]=val(4); self.pose["pitch"]=val(5);self.pose["fov_deg"]=val(6)
            self.lampPower=sec<10 ? 0 : sec<20 ? 1 : sec<25 ? 0.5 : 1
            self.send(flight:0)
        }
    }
    func changeWall(){blueWall.toggle();send(flight:0)}
    func showComponent(_ i:Int){component=i;send(flight:0)}
    func dim(){lampPower = lampPower==1 ? 0.25 : lampPower>0 ? 0 : 1;send(flight:0)}
    func moveLamp(){
        lampOffset = lampOffset==0 ? -1.0 : 0
        send(flight:0)
    }
    @Published var lampLeft=false
    func crossBaffle(){lampLeft.toggle();send(flight:0)}
    func slidePartition(){partitionClosed.toggle();send(flight:0)}
    func toggleRefinement(){refine.toggle();send(flight:0)}
    @Published private(set) var film:NSImage?
    @Published private(set) var renderingFilm=false
    private var filmTask:Process?
    private func cancelFilm(){
        if filmTask?.isRunning==true {filmTask?.terminate()}
        filmTask=nil;film=nil;renderingFilm=false
    }
    func cinematic(){
        if renderingFilm || film != nil {cancelFilm();return}
        guard let scene=scene, let executable=Bundle.main.url(forAuxiliaryExecutable:"storm-renderlab") else{return}
        let source=scene.deletingLastPathComponent().appendingPathComponent("reference")
        let temp=FileManager.default.temporaryDirectory.appendingPathComponent("photon-"+UUID().uuidString)
        let output=temp.appendingPathComponent("film.png")
        do {
            try FileManager.default.createDirectory(at:temp,withIntermediateDirectories:false)
            var spec=try readObject(source.appendingPathComponent("scene.json"))
            spec["camera"]=pose
            spec["partition_closed"]=partitionClosed
            if var lamp=spec["photon_lamp_xyz_intensity"] as? [Double],lamp.count==4 {
                lamp[2]+=lampOffset;spec["photon_lamp_xyz_intensity"]=lamp
            }
            for file in ["vertices","indices","faces","materials","textures","sky","surface_maps","tangents"]{
                try FileManager.default.createSymbolicLink(at:temp.appendingPathComponent(file),withDestinationURL:source.appendingPathComponent(file))
            }
            try JSONSerialization.data(withJSONObject:spec).write(to:temp.appendingPathComponent("scene.json"))
            let task=Process();task.executableURL=executable
            let size=renderSize.rawValue.components(separatedBy:"x")
            task.arguments=[temp.path,output.path]+size+["48","6","0","0","1","oidn",String(photonState)]
            task.terminationHandler={ process in
                let data=try? Data(contentsOf:output)
                try? FileManager.default.removeItem(at:temp)
                DispatchQueue.main.async {
                    guard self.filmTask===process else{return}
                    self.filmTask=nil;self.renderingFilm=false
                    if let data=data {self.film=NSImage(data:data)}
                    else {self.message="The cinematic render could not finish."}
                }
            }
            try task.run();filmTask=task;renderingFilm=true
        } catch {try? FileManager.default.removeItem(at:temp);message=error.localizedDescription}
    }
    func toggleSun() {
        sunStrength = sunStrength == 1 ? 0 : 1
        send(flight:0)
    }
    private var process: Process?
    private var root: URL?, scene: URL?, recipe = Object()
    private var timer: Timer?
    private var sequence = 0
    private var pose: Object = [:]
    private(set) var generation = UUID()
    private(set) var editEpoch = 0
    private(set) var surfaceID=UUID()
    @Published private(set) var preparingStreet=false
    private var handoffTimer:Timer?
    private var retiring:Process?
    private var atlasReview:Bool { ProcessInfo.processInfo.arguments.contains("--atlas-tour") }

    init() {
        do {
            let c = try Configuration.read()
            entries = try JSONDecoder().decode([Destination].self,from:Data(contentsOf:URL(fileURLWithPath:c.catalog)))
            let preferred = ProcessInfo.processInfo.environment["FINALVERSE_STORM_SIZE"] ?? UserDefaults.standard.string(forKey: "stormRenderSize") ?? c.defaultRenderSize
            renderSize = ProcessInfo.processInfo.environment["FV_NATIVE_1080"] == "1" ? .fullHD : preferred.flatMap(RenderSize.init(rawValue:)) ?? .fullHD
            config=c
        } catch { message=error.localizedDescription }
    }
    var geographic: Bool { recipe["planet"] != nil }
    private var viewpoints: [(title: String, pose: Object)] {
        guard !geographic, let records = recipe["viewpoints"] as? [Object],
              (1...8).contains(records.count) else { return [] }
        return records.compactMap { record in
            guard let title = record["title"] as? String, (1...40).contains(title.count),
                  let eye = record["eye"] as? [Double], eye.count == 3,
                  eye.allSatisfy({ $0.isFinite && abs($0) <= 1e7 }),
                  let yaw = record["yaw"] as? Double, (-100...100).contains(yaw),
                  let pitch = record["pitch"] as? Double, (-1.55...1.55).contains(pitch),
                  let fov = record["fov_deg"] as? Double, (15...120).contains(fov) else { return nil }
            return (title, ["eye": eye, "yaw": yaw, "pitch": pitch, "fov_deg": fov])
        }
    }
    var stops: [String] {
        if !viewpoints.isEmpty { return viewpoints.map { $0.title } }
        if geographic { return ["Orbit","Region","District","Street","Building"] }
        if active?.id == "engineering" {return ["Capture","Reference","Deviation"]}
        if active?.id == "interior" {return ["Interior","Survey"]}
        return ["Pavilion","Approach"]
    }
    func manage(_ action:String, _ args:[String]=[], catalog: URL?=nil, done:@escaping (Object)->Void = {_ in}) {
        guard let c=config else {return}
        let script=Bundle.main.resourceURL!.appendingPathComponent("realitypack.py")
        worker.async {
            do {
                let task=Process(), output=Pipe()
                task.executableURL=URL(fileURLWithPath:"/usr/bin/python3")
                task.arguments=[script.path,action,"--catalog",catalog?.path ?? c.catalog,"--pid",String(ProcessInfo.processInfo.processIdentifier)]+args
                if let path=ProcessInfo.processInfo.environment["FINALVERSE_PACK_LIBRARY"] {task.arguments! += ["--library",path]}
                task.standardOutput=output; task.standardError=output
                try task.run()
                let data=output.fileHandleForReading.readDataToEndOfFile()
                task.waitUntilExit()
                guard task.terminationStatus==0 else {throw LibraryError.message(String(decoding:data,as:UTF8.self).trimmingCharacters(in:.whitespacesAndNewlines))}
                let result=try JSONSerialization.jsonObject(with:data) as? Object ?? [:]
                DispatchQueue.main.async {if result["items"] != nil { self.storage=result }; done(result)}
            } catch {DispatchQueue.main.async {self.busy=false;self.preparingStreet=false;self.message=error.localizedDescription}}
        }
    }
    func survey(){
        do {
            let pointer=Sanctuary.root.appendingPathComponent("survey-catalog")
            let folder=Sanctuary.root.appendingPathComponent("relief").path+"/"
            let url=URL(fileURLWithPath:try String(contentsOf:pointer,encoding:.utf8)).resolvingSymlinksInPath()
            guard url.path.hasPrefix(folder),url.lastPathComponent=="catalog.json",
                let item=try JSONDecoder().decode([Destination].self,from:Data(contentsOf:url)).first,item.id=="montreal" else{throw LibraryError.message("Unknown relief study")}
            close()
            let token=generation
            active=item;busy=true
            manage("open",["--pack",item.id],catalog:url){state in
                guard self.generation==token,let path=state["scene"] as? String else{return}
                do{try self.launch(URL(fileURLWithPath:path),item:item)}
                catch{self.close();self.message=error.localizedDescription}
            }
        }catch{message=error.localizedDescription}
    }
    func open(_ item:Destination, draft: Bool = false) {
        close()
        isDraft = draft
        if item.id=="photon-lab" {photonState=4}
        let token=generation
        active=item; busy=true
        manage("open",["--pack",item.id], catalog: draft ? Worldseed.draftCatalog : nil) { state in
            guard self.generation==token, let path=state["scene"] as? String else{return}
            do {try self.launch(URL(fileURLWithPath:path),item:item)} catch {self.message=error.localizedDescription;self.close()}
        }
    }
    func flyToStreet(_ item:Destination) {
        guard geographic,ready,active?.id=="earth",let scene else{return}
        let token=generation
        var expected=sequence
        var asia=pose
        asia.removeValue(forKey:"eye");asia["geodetic"]=[107.0,37.0,1800000.0]
        asia["scene"]=scene.path;asia["yaw"]=0.0;asia["pitch"] = -1.40
        pose=asia;send(flight:3);expected=sequence
        for (i,t) in [(1,4.0),(2,10.0),(3,16.0)]{
            DispatchQueue.main.asyncAfter(deadline:.now()+t){
                guard token==self.generation,expected==self.sequence else{return}
                self.go(i,duration:4);expected=self.sequence
            }
        }
        DispatchQueue.main.asyncAfter(deadline:.now()+22){
            if token==self.generation && expected==self.sequence {self.enterStreet(item)}
        }
    }
    // The geographic renderer keeps presenting while the destination is admitted.
    // The authored lane uses a metre-scale east/up/south frame at its registered origin.
    func enterStreet(_ item:Destination) {
        guard onBeijingLane, !preparingStreet, let parent=directory else{return}
        let token=generation
        preparingStreet=true
        manage("open",["--pack",item.id]) { result in
            guard token==self.generation, self.onBeijingLane, let path=result["scene"] as? String else {self.preparingStreet=false;return}
            do {
                let url=URL(fileURLWithPath:path), next=try readObject(url)
                let def=try readObject(url.deletingLastPathComponent().appendingPathComponent("definition.json"))
                guard let frame=(def["frames"] as? [Object])?.first, frame["axes"] as? String=="east,up,south",
                      frame["units"] as? String=="metre",let anchor=frame["anchor"] as? [Double],anchor.count==2,
                      let start=next["start"] as? Object,let eye=start["eye"] as? [Double],eye.count==3,
                      let parentAnchor=(self.recipe["planet"] as? Object)?["anchor"] as? [Double],parentAnchor.count==2,
                      abs(anchor[0]-parentAnchor[0])<0.05,abs(anchor[1]-parentAnchor[1])<0.05,
                      abs(anchor[1])<85,eye.allSatisfy({$0.isFinite && abs($0)<500}) else {
                    throw LibraryError.message("The street has no matching geographic registration.")
                }
                let latitude=anchor[1]*Double.pi/180
                let lon=anchor[0]+eye[0]/(111320*cos(latitude)),lat=anchor[1]-eye[2]/111035
                // The pack records a local ground plane. Use the planetary terrain at the entrance.
                let terrain=try readObject(parent.appendingPathComponent("planet-status.json"))
                guard let ground=terrain["ground_m"] as? Double else{throw LibraryError.message("Waiting for terrain elevation.")}
                var approach=start
                approach.removeValue(forKey:"title");approach.removeValue(forKey:"eye")
                approach["geodetic"]=[lon,lat,ground+eye[1]];approach["scene"]=self.scene?.path
                self.pose=approach;self.send(flight:2)
                let sequence=self.sequence
                let size=self.renderSize.rawValue.split(separator:"x").compactMap { UInt($0) }
                FVSurface.prepareRadiance(path,width:size[0],height:size[1]) { engine,reason in
                    guard token==self.generation else{return}
                    guard let engine else{self.preparingStreet=false;self.message=reason;return}
                    let deadline=Date().addingTimeInterval(15)
                    self.handoffTimer=Timer.scheduledTimer(withTimeInterval:0.15,repeats:true) { timer in
                        guard token==self.generation,sequence==self.sequence,Date()<deadline else{
                            self.preparingStreet=false;timer.invalidate();return
                        }
                        guard let state=try? readObject(parent.appendingPathComponent("planet-status.json")),
                              let x=state["lon"] as? Double,let y=state["lat"] as? Double,
                              let height=state["altitude_m"] as? Double,abs(height-ground-eye[1])<3,
                              hypot((x-lon)*111320*cos(latitude),(y-lat)*111035)<2 else{return}
                        do {
                            let folder=FileManager.default.temporaryDirectory.appendingPathComponent("fv-viewer-"+UUID().uuidString)
                            let output=folder.appendingPathComponent("frames")
                            try FileManager.default.createDirectory(at:output,withIntermediateDirectories:true)
                            let status:Object=["backend":"Storm Radiance Metal","title":item.title,"approach":state,
                                               "street_anchor":anchor,"width":size[0],"height":size[1]]
                            try JSONSerialization.data(withJSONObject:status).write(to:output.appendingPathComponent("reality-status.json"),options:.atomic)
                            self.generation=UUID();self.retiring=self.process;self.process=nil
                            self.root=folder;self.active=item;self.recipe=next;self.scene=url
                            self.radianceEngine=engine as AnyObject;self.directory=output
                            self.sequence=0;self.go(0,animated:false)
                        } catch {self.message=error.localizedDescription}
                        self.preparingStreet=false;timer.invalidate()
                    }
                }
            } catch {self.preparingStreet=false;self.message=error.localizedDescription}
        }
    }
    private func launch(_ url:URL,item:Destination) throws {
        guard let c=config else{return}
        recipe=try readObject(url); scene=url
        if district {
            let folder = Worldseed.reviewFolder(isDraft ? "draft" : item.id)
            let data = try readObject(folder.appendingPathComponent("collision.json"))
            guard data["units"] as? String == "m",
                  let blockers=data["blockers"] as? [[Double]], !blockers.isEmpty,
                  blockers.allSatisfy({ $0.count == 6 && $0.allSatisfy({$0.isFinite}) && $0[2] > 0 && $0[3] > 0 }) else {
                throw LibraryError.message("Missing district walk geometry.")
            }
            guard let navigation = WorldseedNavigation(authored: blockers) else {
                throw LibraryError.message("Invalid district collision geometry.")
            }
            districtNavigation = navigation
            recipe["garden_blockers"] = blockers
        }
        let folder=FileManager.default.temporaryDirectory.appendingPathComponent("fv-viewer-"+UUID().uuidString)
        try FileManager.default.createDirectory(at:folder,withIntermediateDirectories:false,attributes:[.posixPermissions:0o700])
        root=folder
        if recipe["nebula"] is String, FVSurface.hasEngine("StormNebula"),
           ProcessInfo.processInfo.environment["STORM_COMPATIBILITY"] != "1" {
            let token=generation
            var size=renderSize.rawValue.split(separator:"x").compactMap { UInt($0) }
            if size[0] < 1920 && ProcessInfo.processInfo.environment["FINALVERSE_STORM_SIZE"] == nil { size=[1920,1080] }
            FVSurface.prepareEngine("StormNebula", recipe:url.path, width:size[0], height:size[1]) { engine,reason in
                guard token==self.generation else {return}
                do {
                    guard let engine=engine else { throw LibraryError.message("The NEBULA engine could not open this reconstruction: "+(reason ?? "unavailable")) }
                    let frames=folder.appendingPathComponent("frames")
                    try FileManager.default.createDirectory(at:frames,withIntermediateDirectories:true)
                    self.radianceEngine=engine as AnyObject
                    self.nebula=true
                    self.directory=frames
                    self.go(0,animated:false)
                    self.startNebulaStatus()
                } catch {self.message=error.localizedDescription;self.close()}
            }
            return
        }
        if recipe["radiance"] is String, FVSurface.hasRadianceEngine(),
           ProcessInfo.processInfo.environment["STORM_COMPATIBILITY"] != "1" {
            let token=generation
            let size=renderSize.rawValue.split(separator:"x").compactMap { UInt($0) }
            FVSurface.prepareRadiance(url.path,width:size[0],height:size[1]) { engine,reason in
                guard token==self.generation else {return}
                do {
                    if let engine=engine {
                        let frames=folder.appendingPathComponent("frames")
                        try FileManager.default.createDirectory(at:frames,withIntermediateDirectories:true)
                        let status:Object=["title":item.title,"backend":"Storm Radiance Metal","width":size[0],"height":size[1]]
                        try JSONSerialization.data(withJSONObject:status).write(to:frames.appendingPathComponent("reality-status.json"),options:.atomic)
                        self.radianceEngine=engine as AnyObject
                        self.directory=frames
                        self.go(0,animated:false)
                    } else {
                        NSLog("Storm compatibility fallback: %@",reason ?? "Unavailable")
                        try self.launchCompatibility(folder,item:item,config:c)
                    }
                } catch {self.message=error.localizedDescription;self.close()}
            }
            return
        }
        try launchCompatibility(folder,item:item,config:c)
    }
    private func launchCompatibility(_ folder:URL,item:Destination,config c:Configuration) throws {
        let out=folder.appendingPathComponent("frames"), task=Process()
        task.currentDirectoryURL=folder;task.executableURL=URL(fileURLWithPath:c.renderer)
        task.arguments=[c.media,out.path,"2000000","hidden"]
        var env=ProcessInfo.processInfo.environment
        env["FINALVERSE_STORM_SIZE"]=renderSize.rawValue; env["FINALVERSE_STORM_QUALITY"]="high"
        let base = recipe["base"] as? Object
        if geographic || base?["lighting_volume_sha256"] != nil || base?["sun_elevation_deg"] is NSNumber {
            env["FINALVERSE_STORM_SHADOWS"]="1"
        }
        task.environment=env
        let log=folder.appendingPathComponent("renderer.log")
        FileManager.default.createFile(atPath:log.path,contents:nil)
        let stream=try FileHandle(forWritingTo:log)
        task.standardError=stream;task.standardOutput=stream
        let token=generation
        task.terminationHandler={ p in
            try? stream.close()
            DispatchQueue.main.async {
                if self.generation==token {
                    self.busy=false
                    self.message="Storm closed (code \(p.terminationStatus)). Its diagnostic log is in \(log.path)."
                } else {try? FileManager.default.removeItem(at:folder)}
            }
        }
        try task.run();process=task
        let started=Date()
        timer=Timer.scheduledTimer(withTimeInterval:0.1,repeats:true){ t in
            guard self.generation==token else{t.invalidate();return}
            if self.directory==nil && FileManager.default.fileExists(atPath:out.appendingPathComponent("transport.json").path) {
                self.directory=out
                self.go(item.id=="earth" ? 0 : self.geographic ? 3 : 0, animated:false)
            }
            if self.ready { t.invalidate() }
            else if Date().timeIntervalSince(started)>35 {
                t.invalidate();self.busy=false
                self.message="Storm has not presented this destination. Diagnostic log: "+log.path
            }
        }
    }
    var flyable: Bool { ["eden","elysium"].contains(active?.id ?? "") }
    func climb(_ metres:Double) {
        guard ready,flyable,var eye=pose["eye"] as? [Double] else{return}
        eye[1]=min(90,max(0.8,eye[1]+metres))
        pose["eye"]=eye
        send(flight:0)
    }
    var captureBounds: ([Double], [Double])? {
        guard let reps = recipe["representations"] as? [Object],
              reps.contains(where: { $0["type"] as? String == "gaussian-splat" }),
              let bounds = recipe["walk_bounds"] as? Object,
              let low = bounds["min"] as? [Double], let high = bounds["max"] as? [Double],
              low.count == 3, high.count == 3,
              (0..<3).allSatisfy({ low[$0].isFinite && high[$0].isFinite && low[$0] < high[$0] })
        else { return nil }
        return (low, high)
    }

    func moveCapture(forward: Double = 0, right: Double = 0, up: Double = 0) {
        guard ready, let (low, high) = captureBounds, var eye = pose["eye"] as? [Double],
              eye.count == 3 else { return }
        let yaw = pose["yaw"] as? Double ?? 0
        let delta = [right*cos(yaw)-forward*sin(yaw), up, -right*sin(yaw)-forward*cos(yaw)]
        for axis in 0..<3 { eye[axis] = min(high[axis], max(low[axis], eye[axis]+delta[axis])) }
        pose["eye"] = eye
        send(flight: 0)
    }
    var isInterior: Bool { ["fireplace","habitat"].contains(active?.id ?? "") }
    var hasRoomShutter: Bool { isInterior && recipe["apex_habitat"] as? Bool != true }
    var hasReferenceFiles: Bool { scene.map {FileManager.default.fileExists(atPath:$0.deletingLastPathComponent().appendingPathComponent("reference/scene.json").path)} ?? false }
    var reviewing: Bool { ProcessInfo.processInfo.arguments.contains("--review-tour") }
    func presentedFirstFrame() {
        if retiring?.isRunning==true {retiring?.terminate()}
        retiring=nil
        ready=true;busy=false
        if isDraft && CommandLine.arguments.contains("--horizon-draft-smoke") {
            FileHandle.standardError.write(Data("HORIZON generated draft presented\n".utf8))
        }
        if CommandLine.arguments.contains("--horizon-switch-smoke") {
            runSwitchProbe()
            return
        }
        if dusk && CommandLine.arguments.contains("--dusk-film") {filmWalk();return}
        if district && CommandLine.arguments.contains("--worldseed-walk") {
            startWalkthrough()
            return
        }
        if reviewing && atlasReview && active?.id=="earth",let street=entries.first(where:{$0.id=="heritage"}){
            let token=generation
            DispatchQueue.main.asyncAfter(deadline:.now()+3){if self.generation==token {self.flyToStreet(street)}}
            return
        }
        if reviewing && active?.id=="photon-lab" {
            let token=generation
            for i in 1...13 {
                DispatchQueue.main.asyncAfter(deadline:.now()+Double(i)*2) {
                    guard self.generation==token else{return}
                    switch i {
                    case 1:self.showComponent(1)
                    case 2:self.showComponent(2)
                    case 3:self.moveLamp()
                    case 4:self.slidePartition()
                    case 5:self.changeWall()
                    case 6,7:self.dim()
                    case 8:self.showComponent(0)
                    case 9:self.dim()
                    case 10:self.crossBaffle()
                    case 11:self.showComponent(2)
                    case 12:self.changeWall()
                    default:self.slidePartition()
                    }
                }
            }
            return
        }
        if ProcessInfo.processInfo.arguments.contains("--ask-tour") && nebula {
            // HORIZON phase 8 windowed check: type a request into Ask INFINITY, wait for the local model, then press
            // Apply on each ready step (as the person would), compare with the capture and undo.
            let token = generation, ask = infinityAsk
            let events = ProcessInfo.processInfo.environment["FINALVERSE_TOUR_EVENTS"]
            func mark(_ e: String) {   // unbuffered event log, so the recorder can take a window shot at each step
                guard let path = events, let data = "\(Date().timeIntervalSince1970) \(e)\n".data(using: .utf8) else { return }
                if !FileManager.default.fileExists(atPath: path) { FileManager.default.createFile(atPath: path, contents: nil) }
                if let h = FileHandle(forWritingAtPath: path) { h.seekToEndOfFile(); h.write(data); try? h.close() }
            }
            let request = ProcessInfo.processInfo.environment["FINALVERSE_ASK_REQUEST"] ?? "Hide the beanbag so I can see the floor behind it."
            DispatchQueue.main.asyncAfter(deadline: .now() + 2) { guard self.generation == token else { return }; self.askOpen = true }
            DispatchQueue.main.asyncAfter(deadline: .now() + 3) { guard self.generation == token else { return }; ask.request = request }
            DispatchQueue.main.asyncAfter(deadline: .now() + 5) { guard self.generation == token else { return }; ask.ask(request, model: self); mark("asked") }
            func waitAndApply() {
                guard self.generation == token else { return }
                if ask.running { DispatchQueue.main.asyncAfter(deadline: .now() + 0.5, execute: waitAndApply); return }
                mark("answered")
                let steps: [(Double, () -> Void)] = [
                    (4, { for st in ask.steps where !st.commands.isEmpty { st.commands.forEach { self.nebulaAction($0) }; ask.applied.insert(st.id) }; mark("applied") }),
                    (8, { self.nebulaAction("edit:compare:on"); mark("compare") }), (10, { self.nebulaAction("edit:compare:off") }),
                    (12, { self.nebulaAction("edit:unknown:on"); mark("unseen") }), (14, { self.nebulaAction("edit:unknown:off") }),
                    (16, { self.nebulaAction("edit:undo"); mark("undo") }), (18, { mark("done") })]
                for (t, f) in steps { DispatchQueue.main.asyncAfter(deadline: .now() + t) { if self.generation == token { f() } } }
            }
            DispatchQueue.main.asyncAfter(deadline: .now() + 6, execute: waitAndApply)
            return
        }
        if reviewing && nebula && active?.id == "playroom" {
            let token = generation
            // HORIZON 54 s native editing review: select, hide (unknown footprint), compare, replace, throw at the
            // replacement, move and undo, approve, reject and restore, reset. Every step drives the live engine.
            let a = { (name: String) in { self.nebulaAction(name) } }
            let script: [(Double, () -> Void)] = [
                (2.5, a("pick:0.44,0.70")), (5.0, a("edit:hide:24")), (7.5, a("edit:unknown:on")), (10.0, a("edit:unknown:off")),
                (11.0, a("edit:compare:on")), (13.0, a("edit:compare:off")), (14.0, a("edit:replace:24")),
                (16.0, { self.nebulaKey("w", down: true); self.nebulaKey("q", down: true) }),
                (17.6, { self.nebulaKey("w", down: false); self.nebulaKey("q", down: false) }),
                (18.0, a("throw")), (20.5, a("throw")),
                (23.0, a("edit:move:12:-0.3,0,0.2")), (25.0, a("edit:undo")), (27.0, a("edit:approve")),
                (29.0, a("edit:reject")), (31.0, a("edit:undo")), (33.0, a("edit:reset-all")), (35.0, a("edit:select:-1")), (36.0, { self.go(1, duration: 2.2) }),
                // HORIZON FUSION: authored physical objects lit by the rendered room probes
                (38.6, a("spawn:crate:0.72,0.45,0.18")), (39.6, a("spawn:ceramic:0.42,0.5,0.32")), (40.4, a("spawn:steel:0.58,0.5,-0.08")),
                (41.2, a("spawn:pouf:1.02,0.6,0.25")), (43.5, a("throw")), (46.5, a("throw")), (50.0, a("clear")), (50.5, { self.go(0, duration: 2.2) })]
            for (time, step) in script {
                DispatchQueue.main.asyncAfter(deadline: .now() + time) { if self.generation == token { step() } }
            }
            return
        }
        if reviewing && nebula {
            let token = generation
            // 48 s native review: walk, look, throw the ball, inspect streaming, physics and semantics, fly between viewpoints
            let script: [(Double, () -> Void)] = [
                (2.0, { self.nebulaKey("w", down: true) }), (2.9, { self.nebulaKey("w", down: false) }),
                (3.4, { self.nebulaAction("turn:-0.45") }), (5.2, { self.nebulaAction("turn:0.75") }),
                (7.0, { self.nebulaAction("throw") }), (9.5, { self.nebulaAction("throw") }),
                (12.0, { self.go(1, duration: 2.4) }), (15.5, { self.nebulaAction("mode:1") }),
                (19.0, { self.nebulaAction("mode:2") }), (23.0, { self.nebulaAction("mode:3") }),
                (27.0, { self.nebulaAction("mode:0"); self.go(2, duration: 2.4) }),
                (30.0, { self.nebulaAction("turn:0.4") }), (32.0, { self.nebulaAction("throw") }),
                (35.0, { self.go(3, duration: 2.4) }), (38.0, { self.nebulaAction("turn:-0.5") }),
                (39.8, { self.nebulaAction("turn:0.3") }),
                (41.0, { self.nebulaAction("throw") }), (44.0, { self.go(0, duration: 2.4) })]
            for (time, step) in script {
                DispatchQueue.main.asyncAfter(deadline: .now() + time) { if self.generation == token { step() } }
            }
            return
        }
        if reviewing && captureBounds != nil {
            let token = generation
            for frame in 1...120 {
                DispatchQueue.main.asyncAfter(deadline: .now() + 2 + Double(frame)/12) {
                    guard self.generation == token else { return }
                    self.moveCapture(forward: 0.009, right: frame < 60 ? 0.004 : -0.004)
                }
            }
            return
        }
        if reviewing && isInterior {
            let token=generation
            for i in 1...10 {
                DispatchQueue.main.asyncAfter(deadline:.now()+Double(i)*2) {
                    guard self.generation==token else{return}
                    switch i {
                    case 1,2,9:self.walk(0.24)
                    case 3:if self.hasRoomShutter { self.slidePartition() } else { self.go(1) }
                    case 4:self.lighting(2)
                    case 5:self.lighting(3)
                    case 6:self.lighting(4)
                    case 7:self.moveLamp()
                    case 8:self.toggleRefinement()
                    default:self.adjust(yaw:0.12)
                    }
                }
            }
            return
        }
        if reviewing && flyable && stops.count==4 {
            let token=generation
            for i in 1...3 {
                DispatchQueue.main.asyncAfter(deadline:.now()+Double(i)*6) {
                    guard self.generation==token else{return}
                    self.go(i,duration:4)
                }
            }
            return
        }
        if reviewing && active?.id=="heritage" && stops.count==6 {
            let token=generation
            let itinerary=[1,2,3,4,3,2,5,0]
            for (step,index) in itinerary.enumerated() {
                DispatchQueue.main.asyncAfter(deadline:.now()+5+Double(step)*8) {
                    guard self.generation==token else{return}
                    self.go(index,duration:6)
                }
            }
            return
        }
        guard reviewing, active?.id=="sundrift", stops.count==3 else {return}
        let token=generation
        // Use the same navigation entry points as the destination controls.
        for (time,index) in [(2.0,1),(4.5,2),(7.0,0),(10.0,1),(14.0,2),(18.0,0),
                             (22.0,1),(26.0,2),(30.0,0),(34.0,-1),(38.0,-1)] {
            DispatchQueue.main.asyncAfter(deadline:.now()+time) {
                guard self.generation==token else {return}
                if index>=0 {
                    if time==10 {self.photonState=3}
                    if time==18 {self.photonState=1}
                    self.go(index)
                }
                else if self.radianceEngine != nil {self.toggleSun()}
            }
        }
    }
    func close() {
        infinityAsk.cancel(); askOpen = false; isDraft=false
        districtWalkTimer?.invalidate(); districtWalkTimer=nil; districtNavigation=nil
        cancelFilm()
        surfaceID=UUID();preparingStreet=false;handoffTimer?.invalidate();handoffTimer=nil
        if retiring?.isRunning==true {retiring?.terminate()};retiring=nil
        generation=UUID();timer?.invalidate();timer=nil
        if process?.isRunning==true {process?.terminate()}
        if active != nil {manage("release")}
        if process==nil, let root=root {try? FileManager.default.removeItem(at:root)}
        statusTimer?.invalidate();statusTimer=nil;nebula=false;nebulaMode=0;nebulaStatus=[:];annotations=[];editLog=[];redoLog=[];editGroups=[];redoGroups=[]
        radianceEngine=nil;camera=[:];cameraSequence=0;sunStrength=1;photonState=1;exposureAuto=true;exposureLocked=false;exposureCompensation=0;displayTransform="agx";partitionClosed=false;lampOffset=0;refine=false;blueWall=false;component=0;lampPower=1;lampLeft=false;previousPower=nil;readingPass=0
        process=nil; directory=nil; scene=nil;root=nil;active=nil;ready=false;busy=false;sourceOpen=false;sequence=0;recipe=[:]
    }
    func go(_ index:Int,animated:Bool=true,duration:Double=1.8) {
        guard let scene=scene, stops.indices.contains(index) else{return}
        station=index
        var p=recipe["start"] as? Object ?? [:]
        if geographic, let planet=recipe["planet"] as? Object, let a=planet["anchor"] as? [Double] {
            if index<3 {
                p.removeValue(forKey:"eye")
                p["geodetic"]=[a[0],a[1],[500000.0,56000.0,2200.0][index]]
                p["yaw"]=index==0 ? 2.2 : 0.0;p["pitch"] = [-0.52,-1.18,-1.45][index]
            } else if index==4,let proxies=recipe["proxies"] as? [Object],let center=proxies.first?["centre"] as? [Double] {
                p["eye"]=[center[0],center[1]+8,center[2]+20];p["yaw"]=0.0;p["pitch"] = -0.34
            }
        } else if viewpoints.indices.contains(index) { p = viewpoints[index].pose }
        else if active?.id=="engineering" {p["mode"]=["auto","procedural","engineering"][index]}
        else if active?.id=="interior" {p["mode"]=index==0 ? "photographic":"engineering"}
        else if index==1 {p["eye"]=[18.0,6.0,48.0];p["yaw"]=0.3;p["pitch"]=0.03}
        p["scene"]=scene.path; pose=p
        arrival = UInt64(sequence + 1)
        send(flight:animated && !NSWorkspace.shared.accessibilityDisplayShouldReduceMotion ? duration:0)
    }
    var onBeijingLane: Bool { geographic && station==3 && ["earth","beijing"].contains(active?.id ?? "") }
    var garden:Bool { district || active?.id=="garden-review" }
    func gardenStep(_ distance:Double, right:Double=0) {
        guard garden, ready, var eye=pose["eye"] as? [Double], eye.count==3,
              let blockers=recipe["garden_blockers"] as? [[Double]], !blockers.isEmpty else{return}
        let yaw=pose["yaw"] as? Double ?? 0
        if district {
            guard let next = districtNavigation?.move(eye:eye,yaw:yaw,forward:distance,right:right) else {return}
            pose["eye"]=next; editEpoch += 1; send(flight:0)
            return
        }
        let x=eye[0]-sin(yaw)*distance+cos(yaw)*right
        let z=eye[2]-cos(yaw)*distance-sin(yaw)*right
        let path = abs(x)<=1.20 && z >= -5 && z <= 18
        let hall = abs(x)<7.36 && z > -4.95 && z<4.16
        let benches = abs(x)<8.0 && z>6.30 && z<7.67
        guard path || hall || benches else{return}
        for b in blockers {
            guard b.count==6 else{return}
            if abs(x-b[0])<=b[2]*0.5+0.24 && abs(z+b[1])<=b[3]*0.5+0.24 {return}
        }
        eye[0]=x;eye[2]=z;pose["eye"]=eye;editEpoch += 1;send(flight:0)
    }
    // Share the same collision checks and camera submission path as manual walking.
    // Match actual Metal presentation log sequence values to the requested poses.
    private func startWalkthrough() {
        let start = ProcessInfo.processInfo.systemUptime
        let isGroveBay = dusk || active?.id.hasPrefix("promethean-") == true || active?.id == "veritas-grove"
        let routeStart = isGroveBay ? 12.6 : 22.0
        let routeLength = isGroveBay ? 18.5 : 22.0
        var output: FileHandle?
        if let file=ProcessInfo.processInfo.environment["WORLDSEED_ROUTE_LOG"],
           !FileManager.default.fileExists(atPath:file),
           FileManager.default.createFile(atPath:file, contents:Data("uptime,sequence,x,y,z,yaw\n".utf8)) {
            output = FileHandle(forWritingAtPath:file)
            try? output?.seekToEnd()
        }
        let routeLog = output
        let token = generation
        districtWalkTimer?.invalidate()
        districtWalkTimer = Timer.scheduledTimer(withTimeInterval:1.0/60, repeats:true) { [weak self] t in
            guard let self, self.generation == token, let eye=self.pose["eye"] as? [Double],
                  eye.count == 3 else { t.invalidate();return }
            let now = ProcessInfo.processInfo.systemUptime
            let elapsed = now - start
            let time = elapsed.truncatingRemainder(dividingBy:22)
            if self.dusk {
                self.readingPass=ProcessInfo.processInfo.environment["SYLVAN_DIRECT"]=="1" ? 1:0
                let power:Double=time<5 ? 0 : time<12 ? 1 : time<18 ? 0.5 : 1
                if self.lampPower != power {NSLog("SYLVAN change %.6f %d %.1f",now,self.sequence+1,power);self.lampPower=power}
            }
            guard elapsed <= (self.dusk ? 155 : 22) else { t.invalidate(); self.districtWalkTimer=nil; return }
            // 11 seconds per leg. Pan to either side without leaving the accessible aisle.
            let z = routeStart - routeLength * 0.5 * (1 - cos(time * .pi / 11))
            let yaw = 0.45 * sin(time * .pi / 11)
            let step = min(0.1, max(-0.1,eye[2]-z))
            self.pose["yaw"] = yaw
            self.gardenStep(step*cos(yaw),right:step*sin(yaw))
            if let output=routeLog, let e=self.pose["eye"] as? [Double] {
                let row = "\(now),\(self.cameraSequence),\(e[0]),\(e[1]),\(e[2]),\(yaw)\n"
                try? output.write(contentsOf:Data(row.utf8))
            }
        }
    }
    // Runs only when the owner starts a private test binary with the explicit flag.
    private func runSwitchProbe() {
        let itinerary = ["grove", "court", "tide", "garden-review", "grove"]
        guard itinerary.indices.contains(switchProbeIndex),
              active?.id == itinerary[switchProbeIndex] else {return}
        let index = switchProbeIndex
        FileHandle.standardError.write(Data(("HORIZON presented \(index) \(itinerary[index])\n").utf8))
        switchProbeIndex += 1
        guard itinerary.indices.contains(switchProbeIndex),
              let next = entries.first(where: { $0.id == itinerary[switchProbeIndex] }) else {return}
        let token = generation
        DispatchQueue.main.asyncAfter(deadline: .now() + 1.5) { [weak self] in
            guard let self, self.generation == token else {return}
            self.open(next)
        }
    }
    func gardenProbe(){
        guard garden && ready else{return}
        go(0,animated:false)
        for _ in 0..<64 {gardenStep(0.24)}
        let end = pose["eye"] as? [Double] ?? []
        for _ in 0..<18 {gardenStep(0,right:0.24)}
        let lateral = pose["eye"] as? [Double] ?? []
        // At z=0.74 the bench begins at x=3.91. At z=-0.94 the post begins at x=3.083.
        // The walking disc has a radius of 0.24 m. A complete step also measures 0.24 m.
        go(0,animated:false)
        for _ in 0..<71 {gardenStep(0.24)}
        for _ in 0..<18 {gardenStep(0,right:0.24)}
        let post = pose["eye"] as? [Double] ?? []
        let ok = end.count==3 && lateral.count==3 && post.count==3 && abs(end[2]-0.74)<0.02 && abs(lateral[0]-3.6)<0.01 && abs(post[0]-2.64)<0.01
        FileHandle.standardError.write(Data(("GARDEN route "+String(ok)+" "+String(describing:end)+" "+String(describing:lateral)+" "+String(describing:post)+"\n").utf8))
        go(0,animated:false)
    }
    func walk(_ distance:Double) {
        if garden { gardenStep(distance);return }
        if captureBounds != nil { moveCapture(forward: distance); return }
        guard ready, (onBeijingLane || isInterior || flyable || active?.id=="heritage"), var eye=pose["eye"] as? [Double] else{return}
        let yaw=pose["yaw"] as? Double ?? 0
        // Keep the visitor on the registered principal pedestrian lane.
        if isInterior {
            let bounds = recipe["walk_bounds_xz"] as? [Double]
            let valid = bounds.flatMap { b -> [Double]? in
                guard b.count == 4, b.allSatisfy({ $0.isFinite }),
                      b[0] < b[2], b[1] < b[3] else { return nil }
                return b
            } ?? [-0.35, -3.48, 4.95, 0.45]
            eye[0]=min(valid[2],max(valid[0],eye[0]-sin(yaw)*distance))
            eye[2]=min(valid[3],max(valid[1],eye[2]-cos(yaw)*distance))
        } else if flyable {
            eye[0]=min(95,max(-95,eye[0]-sin(yaw)*distance))
            eye[2]=min(25,max(-160,eye[2]-cos(yaw)*distance))
        } else if active?.id=="heritage" {
            let z=min(0,max(-85,eye[2]-cos(yaw)*distance))
            let center=z*0.0308
            let inGate=abs(z+18.2)<0.88
            let inCourt=eye[0]>center+4.85 && abs(z+18.2)<3.85
            let x=eye[0]-sin(yaw)*distance
            if abs(x-center)<=3.95 || ((inGate || inCourt) && x>=center && x<center+9.9) {
                eye[0]=x;eye[2]=z
            }
        } else {
        eye[0]=min(203,max(198,eye[0]-sin(yaw)*distance))
        eye[2]=min(-115,max(-312,eye[2]-cos(yaw)*distance))
        }
        pose["eye"]=eye
        send(flight:0)
    }
    func adjust(yaw:Double=0,pitch:Double=0,zoom:Double=0) {
        guard ready else{return}
        pose["yaw"]=(pose["yaw"] as? Double ?? 0)+yaw
        pose["pitch"]=min(1.53,max(-1.53,(pose["pitch"] as? Double ?? 0)+pitch))
        pose["fov_deg"]=min(100,max(20,(pose["fov_deg"] as? Double ?? 58)+zoom))
        send(flight:0)
    }
    private func send(flight:Double) {
        guard let dir=directory else{return}
        cancelFilm()
        sequence+=1
        var p=pose;p["flight_s"]=flight
        if radianceEngine != nil {
            if active?.id == "aurora-grove",
               let scale = recipe["aurora_sky_scale"] as? Double,
               scale.isFinite, (1.0...1.55).contains(scale) {
                p["sky_scale"] = scale
            }
            p["lamp_left"]=lampLeft;p["blue_wall"]=blueWall;p["lamp_power"]=lampPower;p["light_component"]=component
            p["photon_state"]=photonState
            p["lamp_offset"]=lampOffset
            p["partition_closed"]=partitionClosed
            p["photon_refine"]=refine
            p["sun_scale"]=sunStrength
            p["exposure_mode"]=exposureAuto ? "auto" : "fixed"
            p["exposure_lock"]=exposureLocked
            p["exposure_compensation"]=exposureCompensation
            p["display_transform"]=displayTransform
            if dusk {
                p["exposure_mode"]="manual";p["exposure_ev"]=0.05;p["exposure_compensation"]=0
                p["photon_state"]=0;p["reading_power"]=lampPower;p["reading_pass"]=readingPass
            }
            camera=p
            cameraSequence=sequence
        }
        let command:Object=["schema":"finalverse.storm-scene-context/0.3","context":"4f9d0c8e-0000-5000-8000-0000000000d4",
                    "sequence":sequence,"kind":"reality","transition":"none","quality":"high","reality":p]
        do {try JSONSerialization.data(withJSONObject:command).write(to:dir.appendingPathComponent("context.json"),options:.atomic)}
        catch {message=error.localizedDescription}
    }
    func loadFile() {
        let panel=NSOpenPanel();panel.allowedContentTypes=[UTType(filenameExtension:"frp")!];panel.allowsMultipleSelection=false
        if panel.runModal() == .OK,let f=panel.url {manage("import",["--file",f.path]){result in
            if let id=result["selected"] as? String, let d=self.entries.first(where:{$0.id==id}) {self.open(d)}
        }}
    }
    func export(_ d:Destination) {
        let p=NSSavePanel();p.nameFieldStringValue=d.id+".frp"
        if p.runModal() == .OK, let f=p.url {manage("export",["--file",f.path,"--pack",d.id])}
    }
}
