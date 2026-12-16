import SwiftUI
extension Sanctuary {
    var decisionTarget:String {record["entity"] as? String ?? ""}
    var currentHead:String {record["head"] as? String ?? ""}
    var saved:String {record["edition"] as? String ?? "Original"}
    func resetStudy(_ c:AtlasCamera,_ room:Bool=false){
        guard !busy else{return}
        c.decision=true;c.observed=room;c.option="Original";c.scenario="original";c.guides=true;c.comparison=false
        c.angle=0;c.distance=1;c.elevation=0;c.duration=0;c.range=30;c.offset=SIMD2(-234,-59)
        record=[:];authorization="";analysis=""
        question9=room ? "What can you verify about this desk and corridor?":"Compare two shade screens beside this path. Preserve clearance and the pavilion view. Preview only."
        call("noesisInspect",["site":room ? "B":"A"]){s in self.record=s;c.option=self.saved}
    }
    func compare9(_ c:AtlasCamera){
        call("noesisAsk",["site":c.observed ? "B":"A","target":decisionTarget,"head":currentHead,"question":question9]){s in
            self.analysis=s["answer"] as? String ?? ""
            if s["route"] as? String=="compare" && !c.observed {c.option="East";c.comparison=true;self.authorization=""}
        }
    }
    func preview9(_ c:AtlasCamera){
        guard !c.observed && c.option != saved && ["East","Original"].contains(c.option) else{return}
        let pick=c.option
        call("noesisPreview",["site":"A","target":decisionTarget,"head":currentHead,"edition":pick,"id":UUID().uuidString.lowercased()]){s in
            if c.option==pick {self.authorization=s["plan"] as? String ?? ""}
        }
    }
    func confirm9(_ c:AtlasCamera,_ yes:Bool){
        guard !authorization.isEmpty else{return}
        let a:Object=yes ? ["plan":authorization,"confirmation":"Authorize NOESIS "+authorization]:["plan":authorization]
        call(yes ? "noesisApply":"noesisCancel",a){s in
            self.record=s;self.authorization="";c.option=self.saved;c.comparison=false;self.analysis=""
        }
    }
}
struct Decision:View {
    @ObservedObject var c:AtlasCamera
    @ObservedObject var g:Sanctuary
    @State private var last=CGSize.zero
    @State private var confirm=false
    @State private var evidence=false
    let mint=Color(red:0.61,green:0.97,blue:0.83)
    let ink=Color(red:0.017,green:0.056,blue:0.067).opacity(0.94)
    var rows:Object{((g.record["result"] as? Object)?["rows"] as? Object) ?? [:]}
    var history:[Object]{g.record["history"] as? [Object] ?? []}
    var revision:Int{g.record["revision"] as? Int ?? 0}
    var labels:[String]{["Original","West","Shifted","East"]}
    func choose(_ k:String){c.option=k;g.authorization="";c.comparison=k != "Original" && !c.observed}
    var study:some View{
        VStack(alignment:.leading,spacing:10){
            HStack{
                Text(c.observed ? "DESK   /   PROXY":"PATH   /   MODEL METRES").tracking(1.4).font(.caption.bold()).foregroundColor(mint)
                Spacer()
                Button(evidence ? "Compare":"Evidence"){evidence.toggle()}
            }
            Text(c.observed ? "The desk study":"The pavilion decision").font(.system(size:24,design:.serif))
            if evidence{
                Text("Selected entity  ·  "+g.decisionTarget).font(.caption.monospaced()).textSelection(.enabled)
                ForEach((g.record["roles"] as? [Object] ?? []).indices,id:\.self){i in
                    let r=(g.record["roles"] as? [Object] ?? [])[i]
                    Text((r["role"] as? String ?? "")+"  /  "+(r["observation"] as? String ?? "")+"  ·  "+String((r["digest"] as? String ?? "").prefix(9))).font(.caption)
                }
                Text(c.observed ? "TUM RGB-D • CC BY 4.0. Black gaps have no usable depth. No registered route or measured scale.":"OpenFreeMap © OpenMapTiles © OpenStreetMap contributors. Path alignment from the map. Width, rest patch, camera rays and sun are authored.").font(.caption).fixedSize(horizontal:false,vertical:true)
            }else{
                Text(c.observed ? "Unregistered comparison  ·  relative width only":"Added shade     /     Clear width     /     Rays blocked").font(.caption)
                ForEach(labels,id:\.self){k in
                    let r=rows[k] as? Object ?? [:]
                    let rays=(r["rays"] as? [Int] ?? []).filter{$0 != 0}.count
                    Button{choose(k)}label:{
                        HStack{
                            Text(k).frame(width:66,alignment:.leading)
                            Text(c.observed ? "—" : String(format:"%.1f%%",(r["shade"] as? Double ?? 0)*100)).frame(width:61)
                            Text(String(format:"%.2f",(r["width"] as? Double ?? 0))+(c.observed ? " u":" m"))
                            Spacer()
                            Text("\(rays) / 3").foregroundStyle(rays>0 ? Color.orange:mint)
                        }.padding(6).background(c.option==k ? mint.opacity(0.18):.clear,in:RoundedRectangle(cornerRadius:6))
                    }.buttonStyle(.plain).monospacedDigit()
                }
                Text(c.observed ? "This diagram tests the same layout in relative units. Unknown site constraints block approval.":"Gold marks the width check. Turquoise marks shade and clear rays. Red marks obstruction. One stipulated sun direction.").font(.caption).fixedSize(horizontal:false,vertical:true)
            }
            Divider()
            HStack{
                Menu("WorldLine  ·  R\(revision)  \(g.saved)"){
                    Button("Reload saved state"){g.resetStudy(c,c.observed)}
                    Button("R1  Original"){choose("Original")}
                    ForEach(history.indices,id:\.self){i in
                        let name=history[i]["edition"] as? String ?? ""
                        Button("R\(i+2)  "+name){choose(name)}
                    }
                }.fixedSize()
                Spacer()
                if !c.observed && !g.authorization.isEmpty{
                    Button("Cancel"){g.confirm9(c,false)}
                    Button("Approve…"){confirm=true}
                }else if !c.observed && c.option != g.saved && ["East","Original"].contains(c.option){
                    Button(c.option=="East" ? "Prepare East":"Prepare restore"){g.preview9(c)}
                }
            }
            if !g.authorization.isEmpty {Text("Private plan  ·  "+String(g.authorization.prefix(16))).font(.caption.monospaced())}
        }.padding(14).frame(width:346).background(ink,in:RoundedRectangle(cornerRadius:17)).disabled(g.busy)
    }
    var diagram:some View{
        Canvas {ctx,size in
            let rect=CGRect(origin:.zero,size:size)
            func p(_ u:Double,_ v:Double)->CGPoint{CGPoint(x:size.width*(0.5+u/11),y:size.height*(0.77-v/8))}
            func line(_ a:CGPoint,_ b:CGPoint,_ color:Color,_ w:CGFloat){
                var path=Path();path.move(to:a);path.addLine(to:b);ctx.stroke(path,with:.color(color),lineWidth:w)
            }
            for v in [-1.18,1.18]{line(p(-5,v),p(5,v),mint,2)}
            if let r=rows[c.option] as? Object{
                if let x=r["center"] as? Double{line(p(x-1.4,3),p(x+1.4,3),.orange,8)}
                for (i,n) in (r["rays"] as? [Int] ?? []).enumerated(){
                    line(p(Double(i-1)*0.3,4.5),p(0,-1.7),n==0 ? mint:.red,1.5)
                }
            }
            ctx.stroke(Path(rect),with:.color(mint.opacity(0.25)))
        }.frame(width:270,height:125).background(ink)
    }
    var body:some View{
        ZStack{
            Color.clear.contentShape(Rectangle()).gesture(DragGesture().onChanged{v in
                c.angle=min(0.85,max(-0.85,c.angle+Double(v.translation.width-last.width)*0.003))
                c.elevation=min(0.75,max(-1.1,c.elevation+Double(v.translation.height-last.height)*0.004));last=v.translation
            }.onEnded{_ in last = .zero})
            if c.comparison && !c.observed {Rectangle().fill(.white.opacity(0.7)).frame(width:1).allowsHitTesting(false)}
            VStack{
                HStack{
                    Button("‹  Jardin de Chine"){c.decision=false;c.observed=false;c.comparison=false;g.authorization="";c.viewpoint(2)}
                    Text("NOESIS").tracking(3).bold().foregroundStyle(mint)
                    Button("A   Pavilion path"){g.resetStudy(c)}
                    Button("B   TUM desk"){g.resetStudy(c,true)}
                    Spacer()
                    Text(c.observed ? "CAPTURED   /   TUM RGB-D":"AUTHORED    /    PRIVATE").font(.caption.bold())
                    Button(c.guides ? "Hide guides":"Show guides"){c.guides.toggle()}
                    if !c.observed{Button(c.comparison ? "Single":"Side by side"){c.comparison.toggle()}}
                }.padding(12).background(ink,in:RoundedRectangle(cornerRadius:12)).disabled(g.busy)
                if c.comparison && !c.observed{
                    HStack{Text("Original");Spacer();Text("Preview  ·  "+c.option)}.font(.headline).shadow(radius:2)
                }
                Spacer()
                HStack(alignment:.bottom){
                    if c.guides{VStack(alignment:.leading){if c.observed{diagram};study}}
                    Spacer()
                    VStack(alignment:.leading){
                        Text("CAMERA RANGE").font(.caption)
                        Slider(value:$c.distance,in:c.observed ? 0.91...1.65:0.7...1.5).frame(width:150).tint(mint)
                    }.padding(10).background(ink,in:RoundedRectangle(cornerRadius:12))
                }
                VStack(alignment:.leading,spacing:6){
                    if !g.analysis.isEmpty{Text(g.analysis).foregroundStyle(mint).fixedSize(horizontal:false,vertical:true)}
                    if !g.error.isEmpty{Text(g.error).foregroundColor(.orange)}
                    HStack{
                        Text("INFINITY").tracking(2).bold().foregroundStyle(mint)
                        TextField("Ask about this path",text:$g.question9).textFieldStyle(.plain).onSubmit{g.compare9(c)}
                        if g.busy {ProgressView().controlSize(.small);if g.canCancel{Button("Stop"){g.cancel()}}}
                        Button("Ask"){g.compare9(c)}.disabled(g.busy || g.decisionTarget.isEmpty)
                    }
                }.padding(14).background(ink,in:RoundedRectangle(cornerRadius:14))
            }.padding(18)
        }.alert("Save "+c.option+" in the private NOESIS edition?",isPresented:$confirm){
            Button("Keep preview",role:.cancel){}
            Button("Authorize "+c.option){g.confirm9(c,true)}
        }message:{Text("Applies only to revision \(revision) of this study. Plan "+g.authorization)}
    }
}
