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
            camera.approach(29,14);await pause(15100)
            guard camera.localReady else{exit(19)}
            await ready()
            event("03   /   Lac de rêve     •     Authored garden")
            g.studyOpen=false;camera.viewpoint(2)
            await pause(2400)
            for _ in 1...91 {camera.yaw += 0.0031;camera.pitch -= 0.0005;await pause(43)}
            event("04   /   Select the pavilion path")
            g.resetStudy(camera);await ready()
            guard !g.record.isEmpty && g.saved=="Original" else{exit(21)}
            await pause(3000)
            event("05   /   INFINITY     •     Compare the two placements")
            g.compare9(camera);await ready()
            guard !g.analysis.isEmpty else{exit(22)}
            await pause(4500)
            camera.option="West";camera.comparison=true
            event("06   /   West     •     All three sightlines blocked")
            await pause(3500)
            camera.option="Shifted"
            event("07   /   Move 1.15 m     •     Sightlines clear")
            await pause(3500)
            camera.option="East"
            event("08   /   East     •     Full test patch in shade")
            await pause(3400)
            camera.comparison=false;camera.guides=false
            for n in 1...96 {camera.angle=0.46*sin(Double(n)*Double.pi/96);camera.elevation = -0.22*sin(Double(n)*Double.pi/96);await pause(41)}
            camera.guides=true;g.preview9(camera);await ready()
            guard !g.authorization.isEmpty else{exit(16)}
            event("09   /   Prepare East     •     No change until approval")
            await pause(2900)
            g.confirm9(camera,true);await ready()
            guard g.saved=="East" else{exit(17)}
            let head=g.currentHead
            event("10   /   MutSea     •     Private test revision 2")
            await pause(2400)
            g.resetStudy(camera);await ready()
            guard head==g.currentHead && g.saved=="East" else{exit(18)}
            event("11   /   Reopen saved revision     •     Verify East")
            await pause(2450)
            event("12   /   WorldLine     •     Separate restoration plan")
            camera.option="Original";g.preview9(camera);await ready()
            guard !g.authorization.isEmpty else{exit(20)}
            await pause(2750)
            g.confirm9(camera,true);await ready()
            guard g.saved=="Original" && g.record["revision"] as? Int==3 else{exit(19)}
            event("13   /   Revision 3     •     Original restored")
            await pause(2600)
            event("14   /   TUM RGB-D     •     Independent depth capture")
            g.resetStudy(camera,true);await ready()
            await pause(2400)
            g.compare9(camera);await ready()
            for n in 1...100 {camera.angle=0.13*sin(Double(n)*Double.pi/100);camera.distance=1+0.15*sin(Double(n)*Double.pi/100);await pause(44)}
            event("15   /   Unregistered route     •     Saving disabled")
            await pause(3400)
            camera.observed=false;camera.decision=false;camera.viewpoint(2);g.studyOpen=false
            event("16   /   Jardin de Chine     •     Private review")
            await pause(4000)
            if ProcessInfo.processInfo.environment["FV_RECORD_CAPTURE"]=="1"{
                event("17   /   Indoor study     •     Separate optical frame")
                let lab=CaptureStudy.shared
                camera.lab=true
                for _ in 0..<80 {if lab.renderer != nil{break};await pause(100)}
                guard lab.renderer != nil else{exit(20)}
                await pause(2600)
                for mode in [3,2,4,5,0,1,2]{
                    lab.settings.mode=mode
                    event("18   /   "+["Surface mesh","Point discs","Hybrid depth","Withheld photo","Error map","View support"][mode])
                    await pause(2100)
                }
                lab.settings.lamp=0;event("19   /   Reject edge     •     Incomplete support")
                await pause(2900)
                lab.settings.lamp=1;lab.settings.power=1
                event("20   /   Inboard     •     Generated object only")
                await pause(2500)
                for k in 1...100 {
                    let t=Float(k)*Float.pi/100
                    lab.settings.x=0.035*sin(2*t)
                    lab.settings.zoom=1+0.22*sin(t)
                    lab.settings.power=1-Float(k)/200
                    await pause(38)
                }
                event("21   /   Half power     •     Baked room unchanged")
                await pause(1900)
                lab.settings=CaptureSettings()
                for i in [1,2,3]{
                    lab.settings.shot=i
                    event(i==3 ? "23   /   D0     •     Original image gate still open":"22   /   D1     •     Measured geometry")
                    await pause(2500)
                }
                lab.settings=CaptureSettings();camera.lab=false
                event("24   /   Return to garden     •     No saved edits")
                await pause(2500)
            }
            try await stream.stopCapture()
            for _ in 0..<100 {if delegate.complete {exit(0)};await pause(100)}
            exit(9)
        } catch {NSLog("Rehearsal error %@",String(describing:error));exit(6)}
    }
}
#endif
