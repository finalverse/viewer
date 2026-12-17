import MetalKit
import SwiftUI

/// One timed path uses the very same surface, pages and shaders as interactive inspection.
final class PraxisRoute {
  static let enabled = CommandLine.arguments.contains("--praxis-route")
  let file: FileHandle
  private let lock = NSLock()
  private var number = 0
  private let started = CACurrentMediaTime()
  init?() {
    guard Self.enabled,
      let name = ProcessInfo.processInfo.environment["PRAXIS_EVENTS"],
      name.hasSuffix("/events.csv")
    else { return nil }
    let fd = open(name, O_WRONLY | O_CREAT | O_EXCL, 0o600)
    guard fd >= 0 else { return nil }
    file = FileHandle(fileDescriptor: fd, closeOnDealloc: true)
  }
  func log(_ row: String) {
    lock.lock()
    defer { lock.unlock() }
    file.write(Data((row + "\n").utf8))
  }
  func state(_ t: Double) -> CaptureSettings {
    let u = Float(t - started)
    let phase = Int(u / 5) % 6
    let page = phase >= 3 ? 2 : 0
    let lamp = [-1, 0, 1, -1, 0, 1][phase]
    let mode = phase == 3 && u.truncatingRemainder(dividingBy: 5) < 2 ? 4 : 2
    return CaptureSettings(
      shot: page, mode: mode, lamp: lamp,
      x: 0.013 * sin(u * 1.9), y: 0.007 * cos(u * 1.27), zoom: 1.05 + 0.048 * sin(u * 1.09),
      power: 0.76 + 0.24 * cos(u * 2.37))
  }
  func trace(
    _ frame: CAMetalDrawable, _ cmd: MTLCommandBuffer, _ s: CaptureSettings, _ t: Double,
    _ acquired: Double, _ view: MTKView
  ) {
    number += 1
    let id = number
    let w = frame.texture.width
    let h = frame.texture.height
    if id == 1 { NSLog("PRAXIS drawable %d x %d", w, h) }
    let cpu = (CACurrentMediaTime() - t) * 1000
    let hz = view.window?.screen?.maximumFramesPerSecond ?? 0
    let therm = ProcessInfo.processInfo.thermalState.rawValue
    log(
      "S,\(id),\(t),\(w),\(h),\(s.shot),\(s.mode),\(s.lamp),\(s.x),\(s.y),\(s.zoom),\(s.power),\(cpu),\((acquired-t)*1000),\(hz),\(therm)"
    )
    frame.addPresentedHandler { d in self.log("P,\(id),\(d.presentedTime)") }
    cmd.addCompletedHandler { c in
      self.log(
        "G,\(id),\(c.gpuStartTime),\(c.gpuEndTime),\(c.device.currentAllocatedSize),\(c.status == .completed ? 0 : 1)"
      )
    }
  }
}
