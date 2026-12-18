import AVFoundation
import Foundation

/// One source node survives output route changes. The render callback never starts
/// a player or waits on the UI. All voice samples are immutable after configuration.
private final class RiverBus: @unchecked Sendable {
  private struct Voice {
    var sample: AVAudioPCMBuffer?
    var offset = 0
    var left: Float = 0
    var right: Float = 0
  }
  private var channels = Array(repeating: Voice(), count: 8)
  private let lock = NSLock()
  private var cursor = 2
  private var silent = false
  func silence(_ muted: Bool) {
    lock.lock()
    defer { lock.unlock() }
    silent = muted
    if muted { for i in 2..<8 { channels[i].sample = nil } }
  }
  func bed(_ wind: AVAudioPCMBuffer, _ river: AVAudioPCMBuffer) {
    channels[0].sample = wind
    channels[1].sample = river
  }
  func spatial(_ x: Float, _ shade: Bool) {
    lock.lock()
    defer { lock.unlock() }
    let w = min(1, max(0, (x + 11) / 22))
    for i in 0..<2 {
      let gain = i == 0 ? cos(w * .pi / 2) * (shade ? 0.22 : 1) : sin(w * .pi / 2)
      let pan = max(-1, min(1, i == 0 ? -x / 9 : (-12 - x) / 15))
      channels[i].left = gain * sqrt(0.5 * (1 - pan))
      channels[i].right = gain * sqrt(0.5 * (1 + pan))
    }
  }
  func enqueue(_ pcm: AVAudioPCMBuffer, _ pan: Float) {
    lock.lock()
    defer { lock.unlock() }
    let q = max(-1, min(1, pan))
    channels[cursor] = Voice(
      sample: pcm, offset: 0, left: sqrt(0.5 * (1 - q)), right: sqrt(0.5 * (1 + q)))
    cursor = 2 + (cursor - 1) % 6
  }
  func fill(_ size: Int, _ output: UnsafeMutablePointer<AudioBufferList>) -> OSStatus {
    let buffers = UnsafeMutableAudioBufferListPointer(output)
    for b in buffers { if let raw = b.mData { memset(raw, 0, Int(b.mDataByteSize)) } }
    guard buffers.count == 2, let l = buffers[0].mData?.assumingMemoryBound(to: Float.self),
      let r = buffers[1].mData?.assumingMemoryBound(to: Float.self), lock.try()
    else { return noErr }
    defer { lock.unlock() }
    guard !silent else { return noErr }
    for i in channels.indices {
      guard let sample = channels[i].sample, let src = sample.floatChannelData?[0] else { continue }
      let left = channels[i].left
      let right = channels[i].right
      let count = Int(sample.frameLength)
      var offset = channels[i].offset
      for j in 0..<size {
        if offset >= count {
          if i > 1 {
            channels[i].sample = nil
            break
          }
          offset = 0
        }
        l[j] += src[offset] * left
        r[j] += src[offset] * right
        offset += 1
      }
      channels[i].offset = offset
    }
    return noErr
  }
}
final class EchoScore {
  private let engine = AVAudioEngine()
  private let river = RiverBus()
  private var samples = [Character: AVAudioPCMBuffer]()

  private var observer: NSObjectProtocol?
  var muted = false {
    didSet {
      guard oldValue != muted else { return }
      mix()
      river.silence(muted)
    }
  }
  var volume: Float = 0.52 { didSet { mix() } }
  var shade = false
  var suspended = false
  var healthy: Bool { muted || suspended || engine.isRunning }
  func mix() { engine.mainMixerNode.outputVolume = muted ? 0 : volume }
  func configure() {
    let fmt = AVAudioFormat(standardFormatWithSampleRate: 44100, channels: 1)!
    for (ch, freq) in zip(
      "123thbwracfg",
      [293.665, 369.994, 440, 821, 73.416, 880, 146.832, 81.0, 1174.66, 1479.98, 587.33, 739.99])
    {
      let ambient = ch == "w" || ch == "r"
      let count = ambient ? 176400 : 88200
      let b = AVAudioPCMBuffer(pcmFormat: fmt, frameCapacity: AVAudioFrameCount(count))!
      b.frameLength = b.frameCapacity
      var seed: UInt32 = 9001
      var drift = 0.0
      for i in 0..<count {
        let t = Double(i) / 44100
        let phase = 2 * Double.pi * t * freq
        seed = 1_664_525 &* seed &+ 1_013_904_223
        drift = 0.89 * drift + 0.11 * (Double(seed) / 2_147_483_648 - 1)
        var y = sin(phase) + 0.16 * sin(phase * 2.01)
        if ch == "2" { y += 0.28 * sin(phase * 3) }
        if ch == "3" || ch == "b" { y += 0.43 * sin(phase * 2.773) + 0.12 * sin(phase * 4.15) }
        if ch == "h" { y = sin(phase + sin(3 * t)) + 0.51 * sin(phase * 1.501) }
        if ch == "t" { y = (4 * drift + sin(phase)) * exp(-23 * t) }
        if ch == "a" || ch == "c" { y = sin(phase) + 0.35 * sin(phase * 2.82) }
        if ch == "f" || ch == "g" {
          let breath = 0.65 * sin(t * 32) * min(1, t * 3)
          y =
            (sin(phase + breath) + 0.14 * sin(phase * 2) + 0.13 * drift) * min(1, t * 20)
            * exp(1.6 * t)
        }
        if ambient { y = ch == "r" ? drift * 0.44 : 0.091 * (sin(phase) + 0.39 * sin(phase * 1.5)) }
        let envelope =
          ambient
          ? sin(.pi * t / 4) * sin(.pi * t / 4)
          : min(1, t * 94) * exp(-t * (ch == "h" ? 1.9 : 3.4)) * min(1, (2 - t) * 10)
        b.floatChannelData![0][i] = Float(y * envelope * 0.28)
      }
      samples[ch] = b
    }
    river.bed(samples["w"]!, samples["r"]!)
    river.silence(muted)
    river.spatial(-12, false)
    let format = AVAudioFormat(standardFormatWithSampleRate: 44100, channels: 2)!
    let node = AVAudioSourceNode(format: format) { [river] _, _, n, output in
      river.fill(Int(n), output)
    }
    engine.attach(node)
    engine.connect(node, to: engine.mainMixerNode, format: format)
    observer = NotificationCenter.default.addObserver(
      forName: .AVAudioEngineConfigurationChange, object: engine, queue: .main
    ) { [weak self] _ in self?.resume() }
    resume()
  }
  func resume() {
    if suspended { return }
    if !engine.isRunning {
      mix()
      do { try engine.start() } catch {
        NSLog("Silent mode, device unavailable")
        return
      }
      mix()

    }
  }
  func pause(_ yes: Bool) {
    suspended = yes
    if yes { engine.pause() } else { resume() }
  }
  func location(_ x: Float) { river.spatial(x, shade) }
  func play(_ ch: Character, pan: Float = 0) {
    guard let audio = samples[ch], engine.isRunning, !suspended, !muted else { return }
    river.enqueue(audio, pan)
  }
  // Diagnostic capture is restricted to this app’s own synthesizer bus.
  func capture(_ path: String) throws {
    let bus = engine.mainMixerNode
    let fmt = bus.outputFormat(forBus: 0)
    var settings = fmt.settings
    settings[AVLinearPCMIsNonInterleaved] = false
    let file = try AVAudioFile(forWriting: URL(fileURLWithPath: path), settings: settings)
    let stamps = URL(fileURLWithPath: path).deletingPathExtension().appendingPathExtension("clock")
    FileManager.default.createFile(atPath: stamps.path, contents: nil)
    let samples = try FileHandle(forWritingTo: stamps)
    bus.installTap(onBus: 0, bufferSize: 2048, format: fmt) { buf, time in
      let row = [
        AVAudioTime.seconds(forHostTime: time.hostTime), Double(file.framePosition), fmt.sampleRate,
        Double(buf.frameLength),
      ]
      try? row.withUnsafeBytes { try samples.write(contentsOf: Data($0)) }
      try? file.write(from: buf)
    }
  }
  func finishCapture() { engine.mainMixerNode.removeTap(onBus: 0) }
  deinit {
    if let observer { NotificationCenter.default.removeObserver(observer) }
    engine.stop()
  }
}
