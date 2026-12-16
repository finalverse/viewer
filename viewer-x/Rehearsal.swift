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
    func run(_ m:Library,_ g:Sanctuary,_ camera:AtlasCamera)async{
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
            for _ in 0..<120 {if camera.ready {break};await pause(100)}
            guard camera.ready else{exit(12)}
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
            event("01    One Earth, Infinite Possibilities")
            await pause(2800)
            event("02    INFINITY   /   Find a botanical garden")
            g.find(camera)
            while g.busy {await pause(100)}
            guard !g.place.isEmpty else{NSLog("Destination failed %@",g.error);exit(14)}
            event("03    Continuous descent   /   Québec to Montréal")
            await pause(5500)
            camera.fly(10800,3.3);await pause(4700)
            event("03    Montréal   /   Streets and footprints over satellite imagery")
            camera.fly(4600,2.1);await pause(4500)
            camera.offset=SIMD2(-180,-60);camera.fly(940,2.8);await pause(3250)
            event("04    Mapped garden   /   paths, water and building footprints")
            await pause(3200)
            event("05    Satellite coverage   /   2 August 2025")
            camera.fly(11400,2.6);await pause(3000);camera.diagram=false;await pause(3200)
            event("05    Same view   /   7 August 2025")
            camera.history=true;await pause(3100)
            camera.history=false;camera.diagram=true;camera.fly(4400,2.5);await pause(4000)
            event("05    NEBULA   /   scale relief from satellite imagery and elevation")
            m.survey()
            for _ in 0..<125 {if m.ready {break};await pause(100)}
            guard m.ready && m.nebula else{NSLog("Survey failed %@",m.message ?? "timeout");exit(18)}
            await pause(1000);m.nebulaAction("spawn:ball:0,0.6,0");await pause(1750)
            m.go(1);await pause(2800);m.nebulaAction("clear");m.close()
            await pause(1300)
            event("06    Enter a separate private design study   /   no real site edit")
            await pause(2100)
            g.call("inspect"){s in g.visible=true;g.sync(m,s,open:true)}
            await ready();await pause(1300);m.go(1,animated:false);await pause(1900)
            event("07    INFINITY   /   Preserve the book and table")
            g.request();await ready();await pause(2600)
            event("08    GAIA   /   Evaluate the clear path between beds")
            g.preview(m);await ready();await pause(2400)
            g.refine(m);await ready()
            event("09    Preview the revised design before any write")
            await pause(3500)
            event("10    Synthetic approval for this disposable world only")
            await pause(2100)
            g.decide(m,true);await ready()
            guard g.current=="meadow",let head=g.state["head"] as? String else{exit(7)}
            event("11    MutSea   /   private revision 2")
            for _ in 0..<18 {m.gardenStep(0.12);await pause(80)}
            m.go(5);await pause(3100)
            g.state=[:];g.call("inspect"){g.sync(m,$0,open:true)}
            await ready();guard g.state["head"] as? String==head else{exit(8)}
            event("12    Reloaded from a new host process   /   "+String(head.prefix(12)))
            await pause(2200)
            event("13    WorldLine   /   original and active")
            g.show(m,Sanctuary.base);await ready();await pause(2200)
            g.show(m,"meadow");await ready();await pause(1900)
            event("14    SYLVAN   /   synthetic station")
            m.go(4);g.call("steward",["hour":12]){g.report=$0}
            await ready();await pause(3300)
            event("15    Test authorization   /   restore Reading at Dusk")
            g.request(restore:true);await ready();g.preview(m);await ready();await pause(2100)
            g.decide(m,true);await ready()
            guard g.current==Sanctuary.base,g.state["revision"] as? Int==3 else{exit(8)}
            m.go(1,animated:false);await pause(1600);m.reading(0.5);await pause(1600);m.undoReading()
            event("16    NASA + OSM   /   "+String(camera.frames)+" atlas draws   /   R3 restored   /   owner review pending")
            await pause(3200)
            try await stream.stopCapture()
            for _ in 0..<100 {if delegate.complete {exit(0)};await pause(100)}
            exit(9)
        } catch {NSLog("Rehearsal error %@",String(describing:error));exit(6)}
    }
}
#endif
