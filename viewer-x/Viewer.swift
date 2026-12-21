import SwiftUI
import AppKit
import MetalKit
private let canvas=Color(red:0.048,green:0.068,blue:0.085)
private let panel=Color(red:0.083,green:0.11,blue:0.13)
private let accent=Color(red:0.60,green:0.87,blue:0.84)

struct Cover: View {
    let slug:String
    var body:some View {
        GeometryReader { box in
            if let url=Bundle.main.url(forResource:slug,withExtension:"png",subdirectory:"art") ?? Bundle.main.url(forResource:slug,withExtension:"jpg",subdirectory:"art"),
               let image=NSImage(contentsOf:url) {
                Image(nsImage:image).resizable().aspectRatio(contentMode:.fill)
                    .frame(width:box.size.width,height:box.size.height).clipped().accessibilityHidden(true)
            }
        }
    }
}
struct Wordmark:View {
    var body:some View {
        HStack(spacing:9) {
            Image(systemName:"globe.europe.africa.fill").font(.system(size:20)).foregroundStyle(accent)
            Text("FINALVERSE").font(.system(size:15,weight:.bold)).tracking(2.1)
        }
    }
}
struct Surface: NSViewRepresentable {
    let dir:URL
    @ObservedObject var model:Library
    func makeNSView(context:Context)->FVSurface {
        let view=FVSurface(frame:.zero,device:MTLCreateSystemDefaultDevice())
        view.radianceEngine=model.radianceEngine
        view.frameDirectory=dir.path
        if model.reviewing {
            DispatchQueue.main.async {
                view.window?.level = .floating
                view.window?.orderFrontRegardless()
            }
        }
        let surfaceID=model.surfaceID
        view.firstFrame={ [weak model] in
            guard let model, model.surfaceID==surfaceID, model.active != nil else{return}
            model.presentedFirstFrame()
        }
        view.setAccessibilityLabel("Live Storm scene")
        return view
    }
    func updateNSView(_ view:FVSurface, context:Context){
        view.radianceEngine=model.radianceEngine
        view.arrivalSequence=model.arrival
        if model.radianceEngine != nil {view.applyPose(model.camera,sequence:UInt(model.cameraSequence))}
    }
}

struct DestinationCard:View {
    let item:Destination
    let action:()->Void
    @State private var hovering=false
    var body:some View {
        Button(action:action){
            VStack(alignment:.leading,spacing:0){
                Cover(slug:item.id).frame(height:119)
                HStack {
                    VStack(alignment:.leading,spacing:4){
                        Text(item.title).font(.system(size:17,weight:.semibold))
                        Text(item.area).font(.system(size:12)).foregroundStyle(.secondary)
                    }
                    Spacer()
                    Image(systemName:"arrow.up.right").foregroundStyle(hovering ? accent:.secondary)
                }.padding(.horizontal,15).padding(.vertical,11)
            }.background(panel).clipShape(RoundedRectangle(cornerRadius:12))
                .overlay(RoundedRectangle(cornerRadius:12).stroke(hovering ? accent.opacity(0.8):.white.opacity(0.09),lineWidth:1))
        }.buttonStyle(.plain).onHover{hovering=$0}.accessibilityLabel("Open "+item.title)
          .help(item.summary+"  •  "+item.artwork)
    }
}

struct Home:View {
    @ObservedObject var model:Library
    @Binding var storage:Bool
    @State private var query=""
    @AppStorage("sentienceStars") private var stars=""
    @State private var favourites=false
    private func starred(_ id:String)->Bool { stars.components(separatedBy:",").contains(id) }
    private func toggle(_ id:String) {
        var ids=Set(stars.components(separatedBy:",").filter{!$0.isEmpty})
        if ids.contains(id) {ids.remove(id)} else {ids.insert(id)}
        stars=ids.sorted().joined(separator:",")
    }
    @AppStorage("stormLocalReflections") private var localReflections = false
    private let supportsLocalReflections = MTLCreateSystemDefaultDevice()?.supportsRaytracingFromRender == true
    var body:some View {
        VStack(spacing:0){
            HStack {
                Wordmark()
                if model.hasDistrict {
                    Button {model.districtOpen=true} label: {Label("Worldseed",systemImage:"leaf")}
                }
                Spacer()
                HStack(spacing:6){Image(systemName:"magnifyingglass");TextField("Find a destination",text:$query).textFieldStyle(.plain)}
                    .padding(.vertical,7).padding(.horizontal,11).frame(width:190).background(.white.opacity(0.06),in:Capsule())
                Menu {
                    Picker("Render resolution", selection: Binding(get: { model.renderSize }, set: model.chooseRenderSize)) {
                        ForEach(RenderSize.allCases, id: \.self) { size in
                            Text(size.label).tag(size)
                        }
                    }
                    if supportsLocalReflections {
                        Divider()
                        Toggle("Ray-trace polished room surfaces", isOn: $localReflections)
                            .help("Higher-quality indoor reflections, with a higher GPU cost")
                    }
                } label: {
                    Text(model.renderSize.label).font(.system(size:12, weight:.medium))
                }.fixedSize().accessibilityLabel("Rendering settings").help("Rendering settings for the next destination")
                Button{storage=true;model.manage("status")} label:{Image(systemName:"externaldrive")}.buttonStyle(.plain).padding(.leading,12).help("Manage local storage").accessibilityLabel("Manage local storage")
            }.padding(.horizontal,30).frame(height:58)
            Divider()
            ScrollView {
                VStack(alignment:.leading,spacing:19) {
                    if !favourites,query.isEmpty,let featured=model.entries.first {
                        ZStack(alignment:.bottomLeading){
                            Cover(slug:featured.id)
                            LinearGradient(colors:[.black.opacity(0.79),.black.opacity(0.28),.clear],startPoint:.leading,endPoint:.trailing)
                            VStack(alignment:.leading,spacing:8){
                                Text(featured.area.uppercased()).font(.system(size:11,weight:.semibold)).tracking(2.3).foregroundStyle(accent)
                                Text(featured.title).font(.system(size:51,weight:.medium,design:.serif))
                                Text(featured.summary).font(.system(size:15)).foregroundStyle(.white.opacity(0.88))
                                Button{model.open(featured)}label:{HStack{Text("Explore");Image(systemName:"arrow.right")}.font(.system(size:13,weight:.semibold)).foregroundStyle(canvas).padding(.vertical,10).padding(.horizontal,16).background(accent,in:Capsule())}.buttonStyle(.plain).padding(.top,6)
                            }.padding(27)
                        }.frame(height:245).clipShape(RoundedRectangle(cornerRadius:16)).overlay(alignment:.bottomTrailing){
                            Button{ toggle(featured.id) }label:{Image(systemName:starred(featured.id) ? "star.fill":"star")}.help("Favorite").padding(.bottom,42).padding(.trailing,12)
                            Text(featured.artwork).font(.caption2).foregroundStyle(.white.opacity(0.8)).padding(11)
                        }
                    }
                    HStack(alignment:.firstTextBaseline){
                        Text(query.isEmpty ? "Reality library":"Search results").font(.system(size:26,weight:.medium))
                        Spacer()
                        Button{favourites.toggle()} label:{Label("Favorites",systemImage:favourites ? "star.fill":"star")}.buttonStyle(.plain).foregroundStyle(accent)
                    }
                    let visible=model.entries.filter{ item in (!favourites || starred(item.id)) && (query.isEmpty ? (favourites || item.id != model.entries.first?.id) : [item.title,item.area,item.summary].joined(separator:" ").localizedCaseInsensitiveContains(query))}
                    DisclosureGroup("Research Archive · HORIZON inventory") {
                        Text("Historical records only. Original packs are offline.").font(.caption).foregroundStyle(.secondary)
                        if let u = Bundle.main.url(forResource:"history",withExtension:"txt"), let data = try? String(contentsOf:u,encoding:.utf8) {
                            Text(data.split(separator:"\n").filter{query.isEmpty || String($0).localizedCaseInsensitiveContains(query)}.joined(separator:"   ·   "))
                                .font(.callout).textSelection(.enabled).frame(maxWidth:.infinity,alignment:.leading).padding(.vertical,6)
                        }
                    }
                    if visible.isEmpty {Text("No destinations match your search.").foregroundStyle(.secondary)}
                    LazyVGrid(columns:[GridItem(.adaptive(minimum:220,maximum:480),spacing:16)],alignment:.leading,spacing:15){
                        ForEach(visible){ item in
                            DestinationCard(item:item){model.open(item)}.contextMenu{
                                Button(starred(item.id) ? "Remove favorite":"Add favorite"){toggle(item.id)}
                                Button("Explore "+item.title){model.open(item)}
                                Button("Export reality pack…"){model.export(item)}
                                Text(item.artwork)
                            }
                        }
                    }
                }.padding(.horizontal,30).padding(.vertical,20)
            }
        }.background(canvas)
    }
}
struct Journey:View {
    @ObservedObject var sanctuary:Sanctuary
    @ObservedObject var model:Library
    let item:Destination
    @State private var last=CGSize.zero
    var body:some View{
        ZStack{
            canvas
            if let d=model.directory{Surface(dir:d,model:model).id(model.surfaceID).accessibilityLabel("Storm viewport")}
            if let film=model.film {Image(nsImage:film).resizable().scaledToFit().accessibilityLabel("Cinematic render")}
            if !model.ready {
                VStack(spacing:12){ProgressView();Text("Opening "+item.title).font(.headline);Text("Preparing the local scene").foregroundStyle(.secondary)}
            }
            if model.ready && !model.reviewing && !model.nebula {
                Color.clear.contentShape(Rectangle()).gesture(DragGesture(minimumDistance:2).onChanged{p in
                    model.adjust(yaw:Double(p.translation.width-last.width)*0.003,pitch:Double(p.translation.height-last.height)*0.003)
                    last=p.translation
                }.onEnded{_ in last = .zero})
            }
            if model.nebula && model.ready && item.id != "montreal" { NebulaOverlay(model:model) }
            VStack{
                HStack{
                    Button{model.close()} label:{Label("Earth",systemImage:"globe.americas")}.buttonStyle(.plain).keyboardShortcut(.escape,modifiers:[])
                    Divider().frame(height:18)
                    Text(item.title).font(.headline)
                    if item.id=="montreal" {
                        Text("RECONSTRUCTED   /   1:1200   •   Relief ×4").font(.caption).foregroundStyle(accent)
                    } else {
                    Button {sanctuary.visible.toggle()} label:{Label("Sanctuary",systemImage:"leaf")}
                        .keyboardShortcut("g",modifiers:.command).help("Worldgenesis · ⌘G")
                    }
                    if model.dusk {
                        Button {model.reading(model.lampPower==1 ? 0.5 : model.lampPower==0 ? 1 : 0)} label:{
                            Label("Lamp  \(Int(model.lampPower*100))%",systemImage:model.lampPower>0 ? "lightbulb.fill":"lightbulb")
                        }.keyboardShortcut("l",modifiers:[]).help("Cycle full, half and off · L")
                        Button { model.undoReading() } label:{Image(systemName:"arrow.uturn.backward")}
                           .accessibilityLabel("Undo lamp change").disabled(model.previousPower==nil).keyboardShortcut("z",modifiers:.command)
                    } else if model.district {
                        Button {model.districtOpen=true} label:{Label("Compare",systemImage:"rectangle.split.3x1")}
                        Text("Proposal").font(.caption).foregroundStyle(accent)
                    }
                    if !model.nebula && model.ready && model.active?.id=="sylvan-dusk" {
                        Button {model.askOpen.toggle()} label:{Label("Ask INFINITY",systemImage:"sparkles")}
                          .keyboardShortcut("i",modifiers:.command)
                          .popover(isPresented:$model.askOpen){AskPanel(model:model,ask:model.infinityAsk,open:$model.askOpen).onDisappear{model.infinityAsk.cancel()}}
                    }
                    Spacer()
                    Button{model.sourceOpen.toggle()} label:{Label("Sources",systemImage:"info.circle")}.buttonStyle(.plain)
                }.padding(.horizontal,22).frame(height:48).background(.ultraThinMaterial)
                if model.sourceOpen {
                    HStack {
                        Spacer()
                        VStack(alignment:.leading,spacing:9){
                            Text(item.area).font(.title3.bold());Text(item.summary)
                            if let core=item.zones["core"]{Text("Core · "+core)}
                            if let halo=item.zones["halo"]{Text("Halo · "+halo)}
                            if let frontier=item.zones["frontier"]{Text("Frontier · "+frontier)}
                            if item.id != "montreal",model.nebula, let source=model.nebulaSource {
                                Text("Mip-NeRF 360 “room” photographs, Barron et al., CC BY 4.0. Appearance reconstructed by Storm Reality Lab (3D Gaussian splatting, 30,000 iterations, 272 training photographs).").foregroundStyle(.secondary)
                                if let accuracy=source["accuracy"] as? String { Text("Scale · "+accuracy).font(.caption).foregroundStyle(.secondary) }
                                Text("The red ball is an editable physical object simulated against a collision proxy derived from the reconstruction. Entity labels are model proposals awaiting review.").font(.caption).foregroundStyle(.secondary)
                            }
                            if item.id=="heritage" {
                                Text("Nanluoguxiang pedestrian way 49226622 · OpenStreetMap, OpenFreeMap and Overture. Street alignment and context footprints come from map data. Gates, paving, trees and furnishings are generated.").foregroundStyle(.secondary)
                            }
                            if model.geographic { Text("NASA Blue Marble · Copernicus Sentinel-2 · Terrain Tiles · Overture. Building heights and façades are illustrative.").foregroundStyle(.secondary)}
                            Button("Show installed source files"){if let src=model.storage["scene"] as? String {NSWorkspace.shared.activateFileViewerSelecting([URL(fileURLWithPath:src)])}}
                        }.padding(18).frame(width:315,alignment:.leading).background(.regularMaterial,in:RoundedRectangle(cornerRadius:12))
                    }.padding(.horizontal,18)
                }
                Spacer()
                if model.ready && model.nebula && item.id=="montreal" {
                    VStack(spacing:10){
                        HStack{
                            Button("Garden"){model.go(0)}
                            Button("River"){model.go(1)}
                            Button("Ponds"){model.go(2)}
                            Divider().frame(height:16)
                            Button("Drop marker"){model.nebulaAction("clear");model.nebulaAction("spawn:ball:0,0.6,0")}
                            Button("Clear"){model.nebulaAction("clear")}
                        }
                        Text("Simulated marker   /   Copernicus 2025 · NASA · Terrain Tiles · OpenFreeMap © OpenMapTiles © OpenStreetMap contributors").font(.caption)
                    }.padding(14).background(.regularMaterial,in:RoundedRectangle(cornerRadius:14)).padding(.bottom,22)
                } else if model.ready && model.nebula { NebulaDock(model:model).padding(.bottom,20) }
                else if model.ready{
                    HStack(spacing:7){
                        ForEach(Array(model.stops.enumerated()),id:\.offset){idx,name in
                            Button{model.go(idx)}label:{Text(name).font(.system(size:13,weight:.medium)).padding(.horizontal,12).padding(.vertical,8)
                                .foregroundStyle(model.station==idx ? canvas:.white)
                                .background(model.station==idx ? accent:Color.clear,in:Capsule())}
                                .buttonStyle(.plain).keyboardShortcut(KeyEquivalent(Character(String(idx+1))),modifiers:[])
                        }
                        if model.radianceEngine != nil && !model.dusk {
                            Button{model.toggleSun()} label:{Image(systemName:model.sunStrength>0 ? "sun.max.fill":"cloud.fill")}
                                .keyboardShortcut("l",modifiers:[]).help("Toggle direct and bounced sunlight · L")
                        }
                        if model.radianceEngine != nil && !model.dusk {
                            Menu(["Morning","Overcast","Golden hour","Night"][model.photonState-1]){
                                ForEach(1...4,id:\.self){ i in
                                    Button(["Morning","Overcast","Golden hour","Night"][i-1]){model.lighting(i)}
                                }
                            }.fixedSize()
                            Menu(model.exposureAuto ? (model.exposureLocked ? "Exposure locked" : model.exposureCompensation==0 ? "Auto exposure" : String(format:"Auto %+.1f EV",model.exposureCompensation)) : "Fixed exposure"){
                                Button((model.exposureAuto ? "✓ " : "")+"Automatic"){model.setExposure(auto:true)}
                                Button((!model.exposureAuto ? "✓ " : "")+"Fixed (scene-referred)"){model.setExposure(auto:false)}
                                Button((model.exposureLocked ? "✓ " : "")+"Lock current exposure"){model.setExposure(locked:!model.exposureLocked)}.disabled(!model.exposureAuto)
                                Divider()
                                Button("Brighter  +½ EV"){model.setExposure(compensation:model.exposureCompensation+0.5)}.keyboardShortcut("]",modifiers:[])
                                Button("Darker  −½ EV"){model.setExposure(compensation:model.exposureCompensation-0.5)}.keyboardShortcut("[",modifiers:[])
                                Button("Reset compensation"){model.setExposure(compensation:0)}.disabled(model.exposureCompensation==0)
                                Divider()
                                Button((model.displayTransform=="agx" ? "✓ " : "")+"AgX display"){model.setExposure(transform:"agx")}
                                Button((model.displayTransform=="legacy" ? "✓ " : "")+"Legacy display (ACES fit)"){model.setExposure(transform:"legacy")}
                            }.fixedSize().help("Exposure and display transform · [ and ] adjust")
                            if model.active?.id=="photon-lab" {
                                Button("Wall"){model.changeWall()}
                                Menu("Lamp"){Button("Move along room"){model.moveLamp()};Button("Cross baffle"){model.crossBaffle()}}
                                Button("Power"){model.dim()};Button("Shutter"){model.slidePartition()}
                                Menu(["Combined","Direct","Indirect"][model.component]) {
                                    ForEach(0..<3,id:\.self){i in Button(["Combined","Direct","Indirect"][i]){model.showComponent(i)}}
                                }
                            }
                            if model.hasReferenceFiles && (model.isInterior || item.id=="heritage") {
                                Button(model.renderingFilm ? "Cancel render" : model.film != nil ? "Back to live" : "Cinematic"){model.cinematic()}.keyboardShortcut("c",modifiers:[])
                            }
                            if model.isInterior {
                                if model.hasRoomShutter { Button("Shutter"){model.slidePartition()} }
                                if model.photonState==4 {Button("Move lamp"){model.moveLamp()}}
                                Button(model.refine ? "Interactive" : "Refine"){model.toggleRefinement()}
                            }
                        }
                        if model.active?.id=="earth", model.station==0,let street=model.entries.first(where:{$0.id=="heritage"}){
                            Button("Fly to Nanluoguxiang"){model.flyToStreet(street)}
                        }
                        if model.onBeijingLane, let street=model.entries.first(where:{$0.id=="heritage"}) {
                            Button(model.preparingStreet ? "Preparing street…" : "Enter courtyard walk"){model.enterStreet(street)}.disabled(model.preparingStreet)
                        }
                        if model.captureBounds != nil {
                            Button { model.moveCapture(right: -0.2) } label: { Image(systemName:"arrow.left") }.keyboardShortcut("a",modifiers:[]).help("Move left · A")
                            Button { model.moveCapture(right: 0.2) } label: { Image(systemName:"arrow.right") }.keyboardShortcut("d",modifiers:[]).help("Move right · D")
                            Button { model.moveCapture(up: 0.2) } label: { Image(systemName:"arrow.up") }.keyboardShortcut("e",modifiers:[]).help("Rise · E")
                            Button { model.moveCapture(up: -0.2) } label: { Image(systemName:"arrow.down") }.keyboardShortcut("q",modifiers:[]).help("Lower · Q")
                        }
                        if model.flyable {
                            Button{model.climb(2)} label:{Image(systemName:"arrow.up")}.help("Climb")
                            Button{model.climb(-2)} label:{Image(systemName:"arrow.down")}.help("Descend")
                        }
                        if model.garden {
                            Button {model.gardenStep(0,right:-0.2)} label:{Image(systemName:"arrow.left")}.keyboardShortcut("a",modifiers:[]).help("Step left")
                            Button {model.gardenStep(0,right:0.2)} label:{Image(systemName:"arrow.right")}.keyboardShortcut("d",modifiers:[]).help("Step right")
                        }
                        if model.garden || model.captureBounds != nil || model.flyable || model.onBeijingLane || (model.isInterior || model.active?.id=="heritage") {
                            Button{model.walk((model.onBeijingLane || model.flyable) ? 1.4 : 0.24)} label:{Image(systemName:"figure.walk")}.keyboardShortcut("w",modifiers:[]).help("Walk forward · W")
                            Button{model.walk((model.onBeijingLane || model.flyable) ? -1.4 : -0.24)} label:{Image(systemName:"arrow.uturn.backward")}.keyboardShortcut("s",modifiers:[]).help("Step back · S")
                        }
                        Divider().frame(height:19)
                        Button{model.adjust(zoom:-5)}label:{Image(systemName:"plus.magnifyingglass")}.buttonStyle(.plain).help("Zoom in")
                        Button{model.adjust(zoom:5)}label:{Image(systemName:"minus.magnifyingglass")}.buttonStyle(.plain).help("Zoom out")
                    }.padding(7).padding(.horizontal,5).background(.ultraThickMaterial,in:Capsule()).padding(.bottom,20)
                }
            }
        }
    }
}
struct Storage:View{
    @ObservedObject var model:Library
    @Environment(\.dismiss) var dismiss
    var body:some View{
        let items=model.storage["items"] as? [String:Object] ?? [:]
        let budget=(model.storage["budget"] as? Int ?? 805306368)/1048576
        VStack(alignment:.leading,spacing:16){
            HStack{Text("Local storage").font(.title.bold());Spacer();Button("Done"){dismiss()}.keyboardShortcut(.defaultAction)}
            Text("Recently visited destinations stay on this Mac. Pin a pack to keep it available when storage fills.").foregroundStyle(.secondary).fixedSize(horizontal:false,vertical:true)
            HStack{Text("Working set limit");Spacer();Menu("\(budget) MiB"){ForEach([64,192,384,768,1536],id:\.self){v in Button("\(v) MiB"){model.manage("budget",["--mib",String(v)])}}}}
            Divider()
            ForEach(model.entries){item in
                let local=items[item.payload ?? item.id]
                HStack{VStack(alignment:.leading){Text(item.title);Text(local==nil ? "In pack archive":"Available locally").font(.caption).foregroundStyle(.secondary)}
                    Spacer();Text(ByteCountFormatter.string(fromByteCount:Int64(item.bytes),countStyle:.file)).foregroundStyle(.secondary)
                    if let local=local{Button{model.manage("pin",["--pack",item.id])} label:{Image(systemName: local["pinned"] as? Bool == true ? "pin.fill":"pin")}.help("Toggle pin")}
                    Button{model.export(item)}label:{Image(systemName:"square.and.arrow.up")}.help("Export pack")
                }
            }
        }.padding(26).frame(width:480)
    }
}
@main struct ViewerApp:App{
    init() {
        umask(0o077)
        #if FIRST_LIGHT
        if CommandLine.arguments.dropFirst().first == "--first-light" {
            exit(fv_first_light_run(CommandLine.argc, CommandLine.unsafeArgv))
        }
        #endif
    }
    @StateObject var model=Library()
    @StateObject var sanctuary=Sanctuary()
    @State private var atlas=AtlasCamera()
    @State var storage=false
    @StateObject var infinity=InfinityReview()
    @State var review=false
    @StateObject var seed=Worldseed()

    private func runDraftSmoke(_ request: String) {
        seed.prompt = request
        seed.plan()
        var submitted = false
        let deadline = Date().addingTimeInterval(120)
        Timer.scheduledTimer(withTimeInterval: 0.20, repeats: true) { timer in
            guard Date() < deadline else { timer.invalidate(); seed.cancel(); return }
            guard !seed.running else {return}
            if !submitted, let plan = seed.pendingPlan {
                FileHandle.standardError.write(Data(("HORIZON plan reviewed " + plan.style + "\n").utf8))
                submitted = true
                seed.generate()
            } else if submitted, seed.progress == "Draft ready for review.", let draft = seed.draft {
                timer.invalidate()
                FileHandle.standardError.write(Data("HORIZON private draft ready\n".utf8))
                model.open(draft, draft:true)
            }
        }
    }
    var body:some Scene{
        WindowGroup("Finalverse Viewer X"){
            #if TERRA_NOVA
            EchoView()
            #else
            Group{
                if let d=model.active {
                    HStack(spacing:0) {
                        Journey(sanctuary:sanctuary,model:model,item:d)
                        if sanctuary.visible {SanctuaryPanel(g:sanctuary,model:model)}
                    }
                } else {
                    GaiaView(c:atlas,g:sanctuary,survey:{sanctuary.visible=false;model.survey()}){
                        sanctuary.call("inspect"){s in
                            sanctuary.visible=true
                            sanctuary.sync(model,s,open:true)
                        }
                    }
                }
            }
            #if WG_REHEARSAL
            .safeAreaInset(edge:.top) { ReplayBanner() }
            #endif
            .preferredColorScheme(.dark).frame(minWidth:1060,minHeight:470)
            .sheet(isPresented:$model.districtOpen) {
                DistrictReview(library:model,seed:seed).preferredColorScheme(.dark)
            }
            .sheet(isPresented:$storage){Storage(model:model).preferredColorScheme(.dark)}
            .sheet(isPresented:$review){InfinityReviewView(review:infinity).preferredColorScheme(.dark)}
            .alert("Finalverse Viewer",isPresented:Binding(get:{model.message != nil},set:{if !$0 {model.message=nil}})){Button("OK"){model.message=nil}} message:{Text(model.message ?? "")}
            .onReceive(NotificationCenter.default.publisher(for:NSApplication.willTerminateNotification)){_ in seed.cancel();model.close()}
            .onAppear {
                NSApp.activate(ignoringOtherApps:true)
                let a=CommandLine.arguments
                #if WG_REHEARSAL
                Task { @MainActor in await Rehearsal.shared.run(model,sanctuary,atlas) }
                #endif
                sanctuary.visible=a.contains("--worldgenesis")
                if let i=a.firstIndex(of:"--open"),a.indices.contains(i+1),let d=model.entries.first(where:{$0.id==a[i+1]}) {model.open(d)}
                if ProcessInfo.processInfo.environment["FINALVERSE_CANCEL_PROBE"] == "1" {
                    DispatchQueue.main.asyncAfter(deadline:.now()+3) {
                        guard model.ready,model.active?.id=="garden-review" else{return}
                        model.gardenProbe()
                        model.askOpen = true
                        model.infinityAsk.ask("Give a detailed extended tour of the garden in 20 paragraphs.",model:model)
                    }
                }
                if a.contains("--worldseed") {model.districtOpen=true}
                if a.contains("--horizon-draft-smoke"),
                   let request = ProcessInfo.processInfo.environment["FINALVERSE_PRIVATE_DRAFT_SMOKE"] {
                    runDraftSmoke(request)
                }
                if a.contains("--infinity-review") {review=true}
            }
            #endif
        }.defaultSize(width:CommandLine.arguments.contains("--echo") ? 1184:1120,height:CommandLine.arguments.contains("--echo") ? 666:780).commands{
            #if !TERRA_NOVA
            CommandGroup(replacing:.newItem){}
            CommandMenu("Reality"){
                Button("Compare districts…"){model.districtOpen=true}.keyboardShortcut("d",modifiers:[.command,.shift]).disabled(!model.hasDistrict)
                Button("Reality library"){model.close()}.keyboardShortcut("l",modifiers:.command)
                Button("Import pack…"){model.loadFile()}.keyboardShortcut("o",modifiers:.command)
                Button("Manage storage…"){storage=true;model.manage("status")}
                Divider()
                Button("INFINITY proposals…"){review=true}.keyboardShortcut("i",modifiers:[.command,.shift])
            }
            #else
            CommandGroup(replacing:.newItem){}
            #endif
        }
    }
}
