import SwiftUI

struct GaiaView:View {
    @ObservedObject var c:AtlasCamera
    @ObservedObject var g:Sanctuary
    let survey:()->Void
    let enter:()->Void
    @State private var magnification:CGFloat=1
    @State private var last=CGSize.zero
    let mint=Color(red:0.62,green:0.92,blue:0.80)
    var city:Bool{c.range<30000}
    var mapped:Bool{c.diagram && c.range<3000 && c.activePage=="district"}
    func tr(_ en:String,_ zh:String)->String{g.cn ? zh:en}
    var source:String {
        if c.activePage=="valley"{return "NASA HLS S30   /   107 m grid   •   02 AUG 2025"}
        if ["pass2","pass7"].contains(c.activePage){return "SENTINEL-2   /   10 m   •   "+(c.activePage=="pass7" ? "07":"02")+" AUG 2025"}
        if ["blocks","metro","basin"].contains(c.activePage){return tr("HYBRID   /   OpenStreetMap + imagery","混合地图   /   OpenStreetMap + 影像")}
        if mapped{return tr("RECONSTRUCTED  /  Mapped district","重建  /  街区地图")}
        if ["city","regional","history"].contains(c.activePage){return "OBSERVED  /  HLS S30   •   "+(c.activePage=="history" ? "07":"02")+" AUG 2025"}
        return "OBSERVED  /  NASA BLUE MARBLE"
    }
    var body:some View {
        if c.lab && CommandLine.arguments.contains("--praxis") {RealityLab(camera:c)}else if c.lab {CaptureLab(camera:c)}else{journey}
    }
    var journey:some View {
        ZStack{
            Color.black.overlay {
                AtlasSurface(camera:c).accessibilityLabel("Storm Planetary · Earth to Montréal")
                    .aspectRatio(16/9,contentMode:.fill)
            }.clipped()
            if c.decision {Decision(c:c,g:g)}else if c.localReady && c.offset == SIMD2(-234,-59) && c.range<315 {Dreams(c:c,g:g)}else{
            Color.clear.contentShape(Rectangle()).gesture(DragGesture().onChanged{v in
                guard city && c.range>=320 else{return}
                let scale=c.range/880
                c.offset.x=min(1200,max(-1200,c.offset.x-Double(v.translation.width-last.width)*scale))
                c.offset.y=min(1200,max(-1200,c.offset.y-Double(v.translation.height-last.height)*scale))
                last=v.translation
            }.onEnded{_ in last = .zero})
            LinearGradient(colors:[.black.opacity(0.7),.clear,.clear,.black.opacity(0.84)],startPoint:.top,endPoint:.bottom).allowsHitTesting(false)
            if city && !c.moving {
                Circle().stroke(.white,lineWidth:1.3).frame(width:13,height:13).shadow(radius:2)
            }
            VStack(alignment:.leading,spacing:12){
                HStack(spacing:12){
                    Image(systemName:"globe.americas.fill").foregroundStyle(mint).font(.title2)
                    Text("FINALVERSE").tracking(3).bold()
                    Divider().frame(height:16)
                    Text(c.renderScale==2 ? "AETHER   4K":"AETHER").tracking(1.5).foregroundStyle(mint)
                    Button("Capture lab"){c.lab=true}
                    Button("Jardin de Chine  ↘"){c.walk = .zero;c.pitch=0;c.yaw=0;c.approach(36,max(3,min(13,log(c.range/36))))}.buttonStyle(.borderedProminent).tint(mint).foregroundStyle(.black).disabled(!c.localReady || g.busy)
                    Spacer()
                    Text(c.status).font(.callout)
                    Menu(tr("Data layers","数据图层")){
                        Text("OBSERVED · Sentinel-2 / 10 m · HLS / 30 m")
                        Text("RECONSTRUCTED · mapped district & relief")
                        Text("GENERATED · private garden designs")
                        Text("SIMULATED · clearance and sensor")
                        Text("PREDICTED · unavailable")
                        Text("AUTHORITATIVE_WORLD_STATE · private history")
                        Divider()
                        ForEach((g.place["landmarks"] as? [Object] ?? []).indices,id: \.self){index in
                            let p=(g.place["landmarks"] as? [Object] ?? [])[index]
                            Button(p["label"] as? String ?? "Map feature"){
                                c.offset=SIMD2(p["x"] as? Double ?? 0,p["y"] as? Double ?? 0)
                                c.diagram=true;c.fly(630)
                            }
                        }
                    }.fixedSize()
                    Button(g.cn ? "EN":"中文"){g.cn.toggle()}
                }
                Spacer()
                HStack(alignment:.bottom){
                    VStack(alignment:.leading,spacing:7){
                        Text(source).font(.system(size:11,weight:.bold)).tracking(1.6).foregroundStyle(mint)
                        Text(city ? (c.range>3400 ? "Montréal":"Jardin botanique") : c.range>2500000 ? tr("One Earth","同一个地球") : "Québec").font(.system(size:42,weight:.medium,design:.serif))
                        Text(city ? "Montréal, Canada    /    45.5587° N   73.5557° W" : tr("Infinite possibilities    /    Planetary explorer","无限可能    /    行星探索")).font(.callout)
                    }.shadow(radius:3)
                    Spacer()
                    if city {
                        VStack(alignment:.trailing,spacing:9){
                            HStack{
                                Button("02 Aug 2025"){c.history=false;c.diagram=false;c.fly(11400)}
                                Button("07 Aug 2025"){c.history=true;c.diagram=false;c.fly(11400)}
                                Button(tr("Hybrid","混合地图")){c.history=false;c.diagram=true;c.fly(4600)}
                                Button(tr("District model","街区模型")){c.diagram=true;c.history=false;c.fly(1150)}
                            }
                            Button(tr("Open 3D relief study","打开三维地形模型")){survey()}.disabled(g.busy)
                            Button(tr("Enter private Reading Garden  ↗","进入私有阅读园  ↗")){enter()}.buttonStyle(.borderedProminent).tint(mint).foregroundColor(.black)
                            Text(tr("Separate design study · no geographic registration","独立设计研究 · 无地理配准")).font(.caption)
                        }.padding(12).background(.black.opacity(0.62),in:RoundedRectangle(cornerRadius:14))
                    }
                }
                VStack(alignment:.leading,spacing:10){
                    HStack(spacing:12){
                        Image(systemName:"sparkles").foregroundStyle(mint)
                        Text("INFINITY").font(.caption.bold()).tracking(1.3)
                        TextField("Ask about Montréal",text:$g.route).textFieldStyle(.plain).onSubmit{g.find(c)}
                        if g.busy{ProgressView().controlSize(.small)}
                        Button(tr("Navigate","导航")){g.find(c)}.disabled(g.busy).keyboardShortcut(.return,modifiers:.command)
                    }
                    if !g.error.isEmpty{Text(g.error).foregroundStyle(.orange)}
                    if !g.place.isEmpty {
                        Text(((g.place["point"] as? Object)?["label"] as? String ?? "Montréal")+"   /   "+tr("Mapped paths and ponds · 10 m satellite imagery · illustrative heights and trees","地图包含水域和步道 · 10米卫星影像 · 高度和树木仅供示意")).font(.callout).foregroundStyle(mint)
                    }
                    Divider()
                    HStack(spacing:12){
                        Button(tr("Orbit","轨道")){c.fly(12800000,5)}
                        Button(tr("Region","区域")){c.fly(63500)}
                        Button(tr("City","城市")){c.diagram=true;c.history=false;c.fly(10700)}
                        Button(tr("Garden","植物园")){c.offset=SIMD2(-180,-60);c.history=false;c.diagram=true;c.fly(840,4)}
                        Button("−"){c.fly(c.range*1.7,0.6)}.accessibilityLabel("Zoom out")
                        Slider(value:Binding(get:{-log(c.range)},set:{c.zoom(exp(-$0))}),in:(-log(15000000.0))...(-log(c.closeLimit))).accessibilityLabel("Camera range").tint(mint)
                        Button("+"){c.fly(c.range/1.7,0.6)}.accessibilityLabel("Zoom in")
                        Text(c.range>2500 ? String(format:"%.1f km",c.range/1000):String(format:"%.0f m",c.range)).monospacedDigit().frame(width:91)
                        Button(c.tilt>0 ? tr("Plan","俯视"):tr("Tilt","倾斜")){c.tilt=c.tilt>0 ? 0:0.54}
                    }
                }.padding(16).background(Color(red:0.026,green:0.073,blue:0.093).opacity(0.93),in:RoundedRectangle(cornerRadius:17))
                Text("NASA GIBS  ·  HLS / modified Copernicus Sentinel data  ·  Terrain Tiles  ·  OpenFreeMap © OpenMapTiles © OpenStreetMap contributors").font(.system(size:10)).foregroundStyle(.white.opacity(0.88))
            }.padding(28)
            }
        }.frame(maxWidth:.infinity,maxHeight:.infinity).clipped()
        .simultaneousGesture(MagnificationGesture().onChanged{v in
            guard !c.decision && v>0 else{return}
            c.zoom(c.range*Double(magnification/v));magnification=v
        }.onEnded{_ in magnification=1})
    }
}
