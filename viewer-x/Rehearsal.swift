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
                    if !g.busy && !g.cityState.isEmpty{return}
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
            event("01   /   Living Earth")
            await pause(2400)
            event("02   /   Montréal     •     From orbit to the botanical garden")
            camera.approach(172,17);await pause(18100)
            guard camera.localReady else{exit(19)}
            await ready()
            event("03   /   Inspect a mapped footprint")
            camera.approach(36,5);await pause(5600)
            camera.pick(CGPoint(x:560,y:360),CGSize(width:1120,height:720))
            guard camera.selected=="building-174366410-4afd705fd2e6" else{exit(22)}
            event("04   /   INFINITY     •     Evidence and surroundings")
            g.cityAsk(camera);await ready();await pause(4200)
            event("05   /   Lac de rêve     •     Generated architecture")
            g.studyOpen=false
            for n in 1...95 {camera.yaw=0.43*Double(n)/95;camera.pitch = -0.18*Double(n)/95;camera.range=36-7*Double(n)/95;await pause(47)}
            await pause(2400)
            for n in 1...80 {camera.yaw=0.43-0.36*Double(n)/80;camera.range=29-10*Double(n)/80;await pause(44)}
            await pause(1300)
            event("06   /   East walk     •     One summer sun angle")
            g.cityAnswer="";g.studyOpen=true;camera.viewpoint(4);await pause(3700)
            event("07   /   Generate alternatives within the mapped constraints")
            g.cityQuestion="Compare shade and walking routes for a greener garden."
            g.cityAsk(camera);await ready();await pause(2900)
            event("08   /   Grove     •     Keep the path")
            g.alternative(camera,"grove");await ready();await pause(3900)
            event("09   /   Link     •     Shorten the walk")
            g.alternative(camera,"link");await ready();await pause(3900)
            event("10   /   Native preview under the canopy")
            g.studyOpen=false;camera.viewpoint(5);await pause(3700);g.studyOpen=true;camera.viewpoint(4);await pause(1300)
            event("11   /   Synthetic approval     •     Disposable world only")
            guard !g.pendingCity.isEmpty else{exit(16)}
            await pause(1800)
            g.decideCity(camera,true);await ready()
            event("12   /   MutSea     •     Private test revision 2")
            guard let head=g.cityState["head"] as? String,g.cityState["revision"] as? Int==2 else{exit(17)}
            await pause(2400)
            event("13   /   WorldLine     •     Revisit original")
            g.alternative(camera,"original");await ready();await pause(2900)
            g.decideCity(camera,false);await ready()
            event("14   /   Restart coordinator     •     Check world and revision")
            g.timeline(camera);await ready()
            guard g.cityState["head"] as? String==head,camera.scenario=="link" else{exit(18)}
            await pause(2300)
            event("15   /   INFINITY     •     Compare tradeoffs")
            g.cityQuestion="Explain the shade tradeoffs of Link and Grove."
            g.cityAsk(camera);await ready();await pause(3300)
            event("16   /   Restore the original in the disposable world")
            g.alternative(camera,"original");await ready();g.decideCity(camera,true);await ready()
            guard g.cityState["revision"] as? Int==3,camera.scenario=="original" else{exit(19)}
            camera.viewpoint(2);g.studyOpen=false;await pause(3300)
            event("17   /   Return to Montréal     •     Owner review separate")
            camera.leave();await pause(6200)
            try await stream.stopCapture()
            for _ in 0..<100 {if delegate.complete {exit(0)};await pause(100)}
            exit(9)
        } catch {NSLog("Rehearsal error %@",String(describing:error));exit(6)}
    }
}
#endif
