import AVFoundation
import Foundation

/// Eight bounded, precomputed voices. Pulse and audio use the same scene clock.
final class EchoScore {
  private let engine = AVAudioEngine()
  private var voices = [AVAudioPlayerNode]()
  private var samples = [Character: AVAudioPCMBuffer]()
  private var next = 2
  private var observer: NSObjectProtocol?
  var muted = false {
    didSet {
      guard oldValue != muted else { return }
      mix()
      if muted { for voice in voices { voice.stop() } } else if engine.isRunning { background() }
    }
  }
  var volume: Float = 0.52 { didSet { mix() } }
  var shade = false
  var suspended = false
  var healthy: Bool { muted || suspended || engine.isRunning }
  func mix() { engine.mainMixerNode.outputVolume = muted ? 0 : volume }
  func configure() {
    let fmt = AVAudioFormat(standardFormatWithSampleRate: 44100, channels: 1)!
    for _ in 0..<8 {
      let node = AVAudioPlayerNode()
      engine.attach(node)
      engine.connect(node, to: engine.mainMixerNode, format: fmt)
      voices.append(node)
    }
    for (ch, freq) in zip("123thbwr", [293.665, 369.994, 440, 821, 73.416, 880, 146.832, 81.0]) {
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
        if ambient { y = ch == "r" ? drift * 0.44 : 0.091 * (sin(phase) + 0.39 * sin(phase * 1.5)) }
        let envelope =
          ambient
          ? sin(.pi * t / 4) * sin(.pi * t / 4)
          : min(1, t * 94) * exp(-t * (ch == "h" ? 1.9 : 3.4)) * min(1, (2 - t) * 10)
        b.floatChannelData![0][i] = Float(y * envelope * 0.28)
      }
      samples[ch] = b
    }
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
      if !muted { background() }
    }
  }
  private func background() {
    guard voices.count == 8 else { return }
    for (i, k) in "wr".enumerated() {
      voices[i].stop()
      voices[i].scheduleBuffer(samples[k]!, at: nil, options: .loops)
      voices[i].play()
    }
  }
  func pause(_ yes: Bool) {
    suspended = yes
    if yes { engine.pause() } else { resume() }
  }
  func location(_ x: Float) {
    guard voices.count == 8 else { return }
    voices[0].pan = max(-1, min(1, -x / 9))
    voices[0].volume = shade ? 0 : 1
    voices[1].pan = max(-1, min(1, (-12 - x) / 15))
  }
  func play(_ ch: Character, pan: Float = 0) {
    guard let audio = samples[ch], engine.isRunning, !suspended, !muted else { return }
    let v = voices[next]
    next = 2 + (next - 1) % 6
    v.stop()
    v.pan = pan
    v.scheduleBuffer(audio)
    v.play()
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
