import SwiftUI
import Foundation

final class Sanctuary: ObservableObject {
    @Published var record:Object=[:]
    @Published var authorization=""
    @Published var question9=""
    @Published var analysis=""
    @Published var cityState:Object=[:]
    @Published var studyOpen=true
    @Published var cityAnswer=""
    @Published var pendingCity=""
    @Published var cityQuestion="What is this building and what surrounds it?"
    static let base="sylvan-dusk"
    static let projects=FileManager.default.homeDirectoryForCurrentUser.appendingPathComponent("FinalProjects")
    static let root=projects.appendingPathComponent("_workspace/gaia")
    @Published var route="Take me to a real botanical garden and explain its landscape."
    @Published var place:Object=[:]
    func find(_ camera:AtlasCamera){
        call("navigate",["request":route]){info in
            self.place=info
            camera.diagram=true;camera.history=false;camera.offset=SIMD2(-180,-60)
            camera.fly(940,12.5)
        }
    }
    @Published var visible=false
    @Published var prompt="Transform this reading garden into a botanical research sanctuary. Preserve the book and table. Improve natural light, add an accessible path, plants and environmental monitoring. Show the proposal first."
    @Published var style="meadow"
    @Published var current=base
    @Published var state:Object=[:]
    @Published var plan:Object=[:]
    @Published var report:Object=[:]
    @Published var error=""
    @Published var progress=""
    @Published var step=0
    @Published var inspected=""
    @Published var question="Which plants grow here?"
    @Published var answer=""
    @Published var hour=12
    @Published var cn=false
    private var job:Process?
    private var generation=UUID()
    var token:String {plan["plan"] as? String ?? ""}
    var edition:String {plan["edition"] as? String ?? ""}
    var busy:Bool {!progress.isEmpty}
    var canCancel:Bool { progress=="noesisAsk" || progress=="urbanAsk" || progress=="propose" || progress=="ask" }
    func call(_ op:String,_ args:Object=[:],then:@escaping (Object)->Void) {
        guard !busy else{return}
        let id=UUID()
        generation=id;progress=op;error=""
        let p=Process(),out=Pipe(),input=Pipe()
        job=p
        do {
            #if WG_REHEARSAL
            guard let test=ProcessInfo.processInfo.environment["WG_TEST_ID"],UUID(uuidString:test) != nil else{fatalError("Missing test ID")}
            let credentials=Self.projects.appendingPathComponent("_workspace/noesis").appendingPathComponent("replays/"+test)
            let bridge="tools.worldgenesis.rehearsal"
            #else
            let credentials=Self.projects.appendingPathComponent("_workspace/noesis").appendingPathComponent("state")
            let bridge="tools.worldgenesis.api"
            #endif
            let key=try String(contentsOf:credentials.appendingPathComponent(["noesisApply","urbanCommit","approve","reject","revoke"].contains(op) ? "owner":"reader"),encoding:.utf8)
            let request:Object=["op":op,"input":args,"schema":"finalverse.worldgenesis/1","capability":key]
            let data=try JSONSerialization.data(withJSONObject:request)
            p.executableURL=Self.projects.appendingPathComponent("_runtime/research/bin/python")
            p.currentDirectoryURL=FileManager.default.homeDirectoryForCurrentUser.appendingPathComponent(".codex/worktrees/noesis/finalverse")
            p.arguments=["-m",bridge]
            p.standardInput=input;p.standardOutput=out
            try p.run()
            try input.fileHandleForWriting.write(contentsOf:data);try input.fileHandleForWriting.close()
            DispatchQueue.global(qos:.userInitiated).async {
                let bytes=out.fileHandleForReading.readDataToEndOfFile()
                p.waitUntilExit()
                DispatchQueue.main.async {
                    guard self.generation==id else{return}
                    self.job=nil;self.progress=""
                    guard let obj=(try? JSONSerialization.jsonObject(with:bytes)) as? Object else {self.error="No response. Refresh history.";return}
                    if let reason=obj["error"] as? String {self.error=reason;return}
                    guard p.terminationStatus==0 else{self.error="Request stopped";return}
                    NSLog("WORLDGENESIS %@ %@ %.2f ms",op,(obj["edition"] as? String) ?? "",obj["elapsed_ms"] as? Double ?? 0)
                    then(obj)
                }
            }
        } catch {progress="";self.error=error.localizedDescription}
    }
    func cancel(){
        guard canCancel else{return}
        generation=UUID()
        if let job=job,job.isRunning {job.terminate()}
        job=nil;progress="";error=cn ? "已取消" : "Cancelled. No change."
    }
    func show(_ model:Library,_ which:String) {
        guard let next=model.entries.first(where:{$0.id==which}) else{error="Edition unavailable";return}
        if model.active?.id != which {model.open(next)}
    }
    func sync(_ model:Library,_ value:Object,open:Bool) {
        state=value;current=value["edition"] as? String ?? Self.base
        if open {answer="";step=0;plan=[:];report=[:];inspected="";show(model,current)}
    }
    func request(restore:Bool=false) {
        inspected="";report=[:]
        call(restore ? "restore":"propose",restore ? [:]:["request":prompt,"style":style]){r in self.plan=r;self.step=1}
    }
    func preview(_ model:Library) {
        call("preview",["plan":token]){r in
            self.plan=r;self.step=self.edition==Self.base ? 3:2
            self.show(model,self.step==2 ? "trial":self.edition)
        }
    }
    func refine(_ model:Library){
        call("simulate",["plan":token]){r in self.plan["simulation"]=r["simulation"];self.step=3;self.show(model,self.edition)}
    }
    func decide(_ model:Library,_ approve:Bool){
        guard !approve || (step==3 && model.ready && model.active?.id==edition) else{return}
        let args:Object=approve ? ["plan":token,"confirmation":"Approve private change "+token]:["plan":token]
        call(approve ? "approve":"reject",args){r in self.sync(model,r,open:true)}
    }
}
struct SanctuaryPanel:View{
    @ObservedObject var g:Sanctuary
    @ObservedObject var model:Library
    @State private var confirm=false
    var tint:Color {Color(red:0.63,green:0.86,blue:0.71)}
    func text(_ en:String,_ zh:String)->String{g.cn ? zh:en}
    var ready:Bool{model.ready && !g.busy}
    func number(_ v:Any?)->String{String(format:"%.2f",v as? Double ?? 0)}
    func heading(_ title:String)->some View{Text(title).font(.caption.bold()).tracking(1.4).foregroundStyle(tint)}
    var body:some View{
        VStack(alignment:.leading,spacing:15){
            HStack{
                Image(systemName:"leaf.fill").foregroundStyle(tint)
                Text("GAIA  /  PRIVATE").font(.headline).tracking(1.2)
                Spacer()
                Button(g.cn ? "EN":"中文"){g.cn.toggle()}
                Button{g.visible=false}label:{Image(systemName:"xmark")}.buttonStyle(.plain).accessibilityLabel("Hide inspector")
            }
            Text(g.step==0 ? (model.active?.id==g.current ? text("Private world","私有世界"):text("Historical view","历史视图")):text("Preview only · world unchanged","仅预览 · 世界未改变"))
              .font(.callout.weight(.medium)).foregroundStyle(g.step==0 ? tint:.orange)
            Divider()
            ScrollView{
                VStack(alignment:.leading,spacing:14){
                    if g.step==0 {explore} else {proposal}
                    if g.busy {HStack{ProgressView().controlSize(.small);Text(g.progress);if g.canCancel{Button(text("Stop","停止")){g.cancel()}}}}
                    if !g.error.isEmpty {Text(g.error).foregroundStyle(.orange).textSelection(.enabled)}
                    Divider()
                    history
                }.frame(maxWidth:.infinity,alignment:.leading).padding(.trailing,3)
            }
        }.font(.system(size:13)).padding(19).frame(width:325).background(Color(red:0.057,green:0.103,blue:0.098))
        .onAppear{g.call("inspect"){g.sync(model,$0,open:false)}}
        .alert(text("Change this private world?","更改此私有世界？"),isPresented:$confirm){
            Button(text("Cancel","取消"),role:.cancel){}
            Button(text("Approve private change","批准私有更改")){g.decide(model,true)}
        }message:{Text(text("Commit","提交")+" "+g.edition+" · "+String(g.token.prefix(12))+" · MutSea / WorldLine\n"+text("The original remains available. Nothing is published.","保留原始版本。不会发布。"))}
    }
    @ViewBuilder var explore:some View{
        Text(text("Montréal reference · unregistered study","蒙特利尔参考 · 未配准设计")).font(.caption).foregroundStyle(tint)
        heading(text("ASK INFINITY","询问 INFINITY"))
        TextEditor(text:$g.prompt).font(.body).scrollContentBackground(.hidden).padding(8).frame(height:118).background(.white.opacity(0.07),in:RoundedRectangle(cornerRadius:8))
        Picker(text("Planting","种植"),selection:$g.style){
            Text(text("Meadow","草甸")).tag("meadow")
            Text(text("Herbarium","标本园")).tag("herbarium")
        }.pickerStyle(.segmented)
        Button(text("Generate plan","生成方案")){g.request()}.buttonStyle(.borderedProminent).disabled(!ready || g.current==g.style || model.active?.id != g.current)
        if g.current != Sanctuary.base && model.active?.id==g.current {
            Divider()
            heading(text("SYLVAN  /  SYNTHETIC","SYLVAN  /  模拟数据"))
            Stepper(text("Model hour","模拟时间")+" · \(g.hour) h",value:$g.hour,in:0...23)
            Button(text("Read station 01","查看气象站")){model.go(4);g.call("steward",["hour":g.hour]){g.report=$0}}.disabled(!ready)
            if let temp=g.report["temperature"] as? Double {
                Text("\(temp,specifier:"%.1f") °C  ·  \(number(g.report["moisture"]))%").font(.title2.monospacedDigit())
                Text((g.report["species"] as? [String] ?? []).joined(separator:" · "))
                Text(text("Simulated soil moisture. Check soil before watering.","模拟土壤湿度。浇水前先检查土壤。"))
            }
            TextField(text("Ask SYLVAN","询问 SYLVAN"),text:$g.question)
            Button(text("Ask SYLVAN","询问 SYLVAN")){
                g.answer=""
                g.call("ask",["question":g.question,"hour":g.hour]){g.answer=$0["answer"] as? String ?? ""}
            }.disabled(!ready)
            if !g.answer.isEmpty {Text(g.answer).textSelection(.enabled)}
            Button(text("Restore original…","恢复原始版本…")){g.request(restore:true)}.disabled(!ready)
        }
        heading(text("INSPECT","查看对象"))
        HStack{ForEach(["book","table","lamp"],id:\.self){key in
            Button(key.capitalized){model.go(key=="lamp" ? 3:1);g.call("query",["key":key]){row in
                if let u=row["uro"] as? Object,let ent=u["entity"] as? Object {
                    g.inspected=(ent["label"] as? String ?? "")+"\n"+(ent["entity_id"] as? String ?? "")
                }
            }}.disabled(!ready || model.active?.id != g.current)
        }}
        if !g.inspected.isEmpty {Text(g.inspected).font(.caption.monospaced()).textSelection(.enabled)}
    }
    @ViewBuilder var proposal:some View{
        let rollback=g.edition==Sanctuary.base
        heading(rollback ? text("RESTORE FOLIO","恢复原始场景"):text("DESIGN PROPOSAL","设计提案"))
        Text(rollback ? text("Return to Reading at Dusk","回到暮色阅读园"):text("Botanical sanctuary","植物研究园")).font(.title2.bold())
        if !rollback{
            Text(text("Keep the illustrated book and table. Add flowering beds, a study bench, daylight and a synthetic weather station.","保留图书和书桌。添加花坛、长椅、日光和模拟气象站。"))
            Text(text("Illustrative planting. Check level aisle width only. No accessibility certification.","示意种植。仅检测平面通道宽度，不代表无障碍认证。")).foregroundStyle(.secondary)
        }
        Text("\(g.plan["objects"] as? Int ?? 0) objects  ·  \((g.plan["size"] as? Int ?? 0)/1000000) MB").font(.callout.monospacedDigit())
        Text(String(g.token.prefix(16))).font(.caption.monospaced()).foregroundStyle(.secondary)
        if g.step==1 {Button(text("Preview in Storm","预览场景")){g.preview(model)}.buttonStyle(.borderedProminent).disabled(!ready)}
        if g.step==2 {
            Text(text("First layout · verify the passage between beds.","初版 · 检查花坛之间的通道。"))
            Button(text("Simulate and refine","模拟并优化")){g.refine(model)}.buttonStyle(.borderedProminent).disabled(!ready)
        }
        if g.step==3 {
            if !rollback,let tests=g.plan["simulation"] as? [Object] {
                heading(text("CLEAR WIDTH","净宽"))
                ForEach(tests.indices,id:\.self){i in
                    HStack{Text(i==0 ? text("First","初版"):text("Revised","优化"));Spacer();Text(number(tests[i]["clear_m"])+" m").monospacedDigit()}.foregroundStyle(i==0 ? .orange:tint)
                }
                Text(text("GAIA · simulated · 1.80 m target. Meadow has two more beds. Herbarium offers 0.20 m more width.","GAIA 模拟 · 目标净宽 1.80 米。草甸多两个花坛，标本园多 0.20 米净宽。"))
            }
            Button(text("Review approval…","确认批准…")){confirm=true}.buttonStyle(.borderedProminent).disabled(!ready || model.active?.id != g.edition)
        }
        Button(text("Discard proposal","放弃提案")){g.decide(model,false)}.disabled(g.busy)
    }
    @ViewBuilder var history:some View{
        heading("WORLDLINE  /  R\(g.state["revision"] as? Int ?? 0)")
        HStack{
            Button(text("Original","原始")){g.show(model,Sanctuary.base)}
            Button(g.step>0 ? text("Preview","预览"):text("Current","当前")){g.show(model,g.step==2 ? "trial":g.step==3 ? g.edition:g.current)}
        }.disabled(!ready)
        if let logs=g.state["history"] as? [Object] {
            ForEach(logs.indices.reversed(),id:\.self){i in
                let name=logs[i]["edition"] as? String ?? ""
                Button("R\(i+2)   "+name+"   ·   "+String((logs[i]["head"] as? String ?? "").prefix(8))){g.show(model,name)}.buttonStyle(.plain).disabled(!ready || g.step>0)
            }
        }
        Button(text("Reconnect","重新连接")){g.call("inspect"){g.sync(model,$0,open:true)}}.disabled(g.busy || g.step>0)
    }
}
