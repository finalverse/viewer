#if WG_REHEARSAL
import SwiftUI
import ScreenCaptureKit
import CoreMedia

struct ReplayBanner: View {
    @ObservedObject var replay=Rehearsal.shared
    var body:some View {
        HStack {
            Text("DISPOSABLE WORLD    /    TEST APPROVALS").foregroundStyle(.orange)
            Spacer()
            Text(replay.message)
        }.font(.headline).padding(14).background(Color.black)
    }
}
@available(macOS 15.0, *)
final class CaptureDelegate:NSObject,SCRecordingOutputDelegate {
    var complete=false
    func recordingOutputDidStartRecording(_ recordingOutput:SCRecordingOutput) {NSLog("Recording started")}
    func recordingOutputDidFinishRecording(_ recordingOutput:SCRecordingOutput) { DispatchQueue.main.async{ self.complete=true } }
    func recordingOutput(_ recordingOutput:SCRecordingOutput,didFailWithError error:Error) {NSLog("Recorder failed %@",error.localizedDescription);exit(5)}
}
@MainActor final class Rehearsal:ObservableObject {
    static let shared=Rehearsal()
    @Published var message="Starting native integration test"
    var started=false
    func pause(_ ms:Int)async{try? await Task.sleep(nanoseconds:UInt64(ms)*1000000)}
    func event(_ text:String){message=text;NSLog("ACT %@",text)}
    func run(_ m:Library,_ g:Sanctuary)async{
        guard !started else{return}
        started=true
        guard #available(macOS 15.0,*) else{exit(3)}
        do {
            func ready()async {
                for _ in 0..<450 {
                    if !g.error.isEmpty {NSLog("Failed %@",g.error);exit(7)}
                    if m.ready && !g.busy && !g.state.isEmpty{return}
                    await pause(100)
                }
                NSLog("Timed out %@",message);exit(7)
            }
            await ready()
            guard let window=NSApp.windows.first(where:{$0.contentView != nil && $0.isVisible && $0.title=="Finalverse Viewer X"}),
                  let movie=ProcessInfo.processInfo.environment["WG_MOVIE"] else{exit(4)}
            let available=try await SCShareableContent.currentProcess
            guard let own=available.windows.first(where:{Int($0.windowID)==window.windowNumber && $0.owningApplication?.processID==getpid()}) else{NSLog("No own capture surface");exit(4)}
            let filter=SCContentFilter(desktopIndependentWindow:own)
            let conf=SCStreamConfiguration()
            conf.width=Int(own.frame.width)*2;conf.height=Int(own.frame.height)*2
            conf.minimumFrameInterval=CMTime(value:1,timescale:24)
            conf.showsCursor=false;conf.capturesAudio=false;conf.ignoreShadowsSingleWindow=true
            let stream=SCStream(filter:filter,configuration:conf,delegate:nil)
            let options=SCRecordingOutputConfiguration()
            options.outputURL=URL(fileURLWithPath:movie)
            let delegate=CaptureDelegate()
            let output=SCRecordingOutput(configuration:options,delegate:delegate)
            try stream.addRecordingOutput(output)
            try await stream.startCapture()
            event("01    Reading at Dusk")
            await pause(1400);m.go(1);await pause(2500)
            event("02    Ask INFINITY for a botanical sanctuary")
            await pause(2200)
            event("03    Inspect the existing book and protect its identity")
            g.call("query",["key":"book"]){row in
                if let u=row["uro"] as? Object,let ent=u["entity"] as? Object {
                    g.inspected=(ent["label"] as? String ?? "")+"\n"+(ent["entity_id"] as? String ?? "")
                }
            }
            await ready();await pause(2500)
            event("04    Build a proposal with the local model and Genesis")
            g.request();await ready();await pause(3000)
            event("05    Preview the first planting")
            g.preview(m);await ready();await pause(2900)
            event("06    Test the passage between the planting beds")
            g.refine(m);await ready();await pause(2200)
            event("07    Move the beds outward to open the aisle")
            await pause(2800)
            event("08    Synthetic approval for this disposable world only")
            await pause(2400)
            event("09    Commit the selected plan through MutSea")
            g.decide(m,true);await ready()
            guard g.current=="meadow",let head=g.state["head"] as? String else{exit(7)}
            await pause(1800)
            event("10    Walk the aisle and visit the planting beds")
            for _ in 0..<18 {m.gardenStep(0.12);await pause(80)}
            m.go(5);await pause(2900);m.go(3);await pause(2900)
            event("11    Read SYLVAN’s synthetic weather station")
            m.go(4)
            g.call("steward",["hour":12]){g.report=$0}
            await ready();await pause(3600)
            event("12    Visit the original and the active edition")
            g.show(m,Sanctuary.base);await ready();await pause(2300)
            g.show(m,"meadow");await ready();await pause(2000)
            event("13    Reload the head from a fresh coordinator and MutSea process")
            g.state=[:];g.call("inspect"){g.sync(m,$0,open:true)}
            await ready();guard g.state["head"] as? String==head else{exit(8)}
            event("13    Recovered revision 2    /    "+String(head.prefix(12)))
            await pause(2700)
            event("14    Preview the original before a compensating change")
            g.request(restore:true);await ready();await pause(1600)
            g.preview(m);await ready();await pause(2100)
            event("14    Synthetic approval to restore the original")
            await pause(1500);g.decide(m,true);await ready()
            guard g.current==Sanctuary.base,g.state["revision"] as? Int==3 else{exit(8)}
            event("15    Reading at Dusk    /    revision 3    /    both changes retained")
            m.go(1);await pause(3400)
            try await stream.stopCapture()
            for _ in 0..<100 {if delegate.complete {exit(0)};await pause(100)}
            exit(9)
        } catch {NSLog("Rehearsal error %@",String(describing:error));exit(6)}
    }
}
#endif
