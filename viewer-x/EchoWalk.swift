import CoreMedia
import MetalKit
import ScreenCaptureKit

@available(macOS 15.0, *)
private final class EchoRecorder: NSObject, SCRecordingOutputDelegate {
  var done = false
  func recordingOutputDidFinishRecording(_ output: SCRecordingOutput) {
    DispatchQueue.main.async { self.done = true }
  }
  func recordingOutput(_ output: SCRecordingOutput, didFailWithError error: Error) {
    NSLog("Recording %@", error.localizedDescription)
    exit(38)
  }
}
@available(macOS 15.0, *)
extension EchoChapter {
  func walk() async {
    guard automation, let dir = ProcessInfo.processInfo.environment["ECHO_OUTPUT"],
      dir.hasPrefix(home.path + "/_evidence/TITAN-12C/")
    else { exit(20) }
    func wait(_ ms: Int) async { try? await Task.sleep(nanoseconds: UInt64(ms) * 1_000_000) }
    func ready(_ expected: Int) async {
      for _ in 0..<400 {
        if !busy && state != nil && goal == nil && page == expected { return }
        await wait(50)
      }
      NSLog("Stalled %@ page %d expected %d", instruction, page, expected)
      exit(21)
    }
    let second = CommandLine.arguments.contains("--second")
    let stars = CommandLine.arguments.contains("--stars")
    await ready(second ? 10 : 0)
    guard let w = surface.window else { exit(22) }
    w.setContentSize(NSSize(width: 1184, height: 666))
    w.center()
    await wait(600)
    do {
      func shot(_ s: String) async throws { try await echoShot(w, dir + "/" + s + ".png") }
      if variant {
        try await shot("variation")
        exit(0)
      }
      let available = try await SCShareableContent.currentProcess
      guard
        let own = available.windows.first(where: {
          Int($0.windowID) == w.windowNumber && $0.owningApplication?.processID == getpid()
        })
      else { exit(23) }
      let filter = SCContentFilter(desktopIndependentWindow: own)
      let config = SCStreamConfiguration()
      config.width = Int(own.frame.width) * 2
      config.height = Int(own.frame.height) * 2
      config.minimumFrameInterval = CMTime(value: 1, timescale: 24)
      config.ignoreShadowsSingleWindow = true
      config.showsCursor = false
      config.capturesAudio = false
      let stream = SCStream(filter: filter, configuration: config, delegate: nil)
      let opts = SCRecordingOutputConfiguration()
      opts.outputURL = URL(fileURLWithPath: dir + "/play.mov")
      let observer = EchoRecorder()
      let record = SCRecordingOutput(configuration: opts, delegate: observer)
      try stream.addRecordingOutput(record)
      try await stream.startCapture()
      try sound.capture(dir + "/score.caf")
      replay()
      await wait(1600)
      if second {
        guard state?.deed?.motif == (stars ? "Stars" : "River") else { exit(24) }
        if !stars { commission("undo") }
        await wait(2400)
        try await shot("calf")
        press("r")
        await wait(2010)
        for k in stars ? "321" : "123" {
          press(String(k))
          await wait(600)
        }
        await wait(100)
        try await shot("reply")
        turn(0.44)
        await wait(730)
        try await shot("side")
        press("j")
        await wait(1800)
        detail = true
        await wait(450)
        try await shot("chronicle")
        await wait(1300)
      } else {
        try await shot("pool")
        press("p")
        await wait(440)
        press("p")
        for i in 0..<9 {
          await ready(i)
          if !near {
            press(" ")
            await wait(270)
            await ready(i)
          }
          if !near { exit(25) }
          await wait(1450)
          if i == 0 { press(stars ? "3" : "1") }
          if i == 1 {
            if stars {
              turn(0.77)
              await wait(850)
              guard invitation == .interrupted else { exit(51) }
              turn(-0.77)
              press("r")
            }
            await wait(4100)
            try await shot("following")
            await wait(5580)
            try await shot("flute")
            await wait(6100)
            guard invitation == .listening, stage == 1 else { exit(52) }
            await wait(1750)
            try await shot("waiting")
            press(stars ? "1" : "3")
            await wait(4070)
            try await shot("leaf")
          }
          if i == 2 {
            for k in ["1", "2", "3"] {
              press(k)
              await wait(1200)
            }
            try await shot("stone")
          }
          if i == 3 {
            press("f")
            await wait(340)
            await ready(3)
            await wait(800)
            press(" ")
            await wait(190)
            await ready(3)
          }
          if i == 4 && !stars && !variant {
            for op in ["pin", "study", "compare", "compare"] {
              let rev = revision
              commission(op)
              for tick in 0..<360 {
                if !working && revision > rev { break }
                if tick % 4 == 0 { turn(tick % 36 < 18 ? 0.022 : -0.022) }
                await wait(95)
              }
              guard !working && revision > rev else { exit(35) }
              await wait(530)
              try await shot("grove-" + op + "-" + String(revision))
            }
            surface.yaw = 0
          }
          if i == 4 {
            press("2")
            await wait(1670)
            press("1")
            await wait(1630)
            if stars {
              press("2")
              await wait(1660)
            }
            try await shot("lumi")
          }
          if i == 6 && !stars {
            try await shot("open")
            commission("compare")
            await wait(870)
          }
          if i == 5 || i == 7 {
            if i == 5 {
              press("2")
              await wait(1250)
              guard input == "" && stage == 5 else { exit(27) }
            }
            if i == 7 { try await shot("shade") }
            for k in stars ? "321" : "123" {
              press(String(k))
              await wait(650)
            }
          } else {
            if i == 8 {
              try await shot("ignis")
              if !stars {
                let before = revision
                commission("study")
                for _ in 0..<450 {
                  if !working && revision > before { break }
                  await wait(100)
                }
                guard !working, revision > before else { exit(43) }
                await wait(1400)
                try await shot("amber")
              }
            }
            press(" ")
          }
        }
        await ready(9)
        await wait(2200)
        try await shot("held")
        guard state?.deed?.motif == (stars ? "Stars" : "River") else { exit(26) }
      }
      await wait(600)
      sound.finishCapture()
      try await stream.stopCapture()
      for _ in 0..<200 {
        if observer.done { exit(0) }
        await wait(50)
      }
      exit(29)
    } catch {
      NSLog("Walk %@ ", error.localizedDescription)
      exit(31)
    }
  }
}
