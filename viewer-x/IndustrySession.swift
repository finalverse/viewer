import Foundation

// A read-only session into a GENESIS XII study region (Core ADR 0013).
//
// The region is a MutSea journal a Core workshop host keeps on this Mac. This session
// opens nothing for writing: it asks the host to *look* and shows what the kernel
// committed: the machine's life, the parts' places and the region's revision. It never
// sends a command, never touches a journal and never names a resident beyond the labels
// the region already holds. A look that comes back from another schema, a revision that
// goes backwards or a part outside the kernel's grammar is refused, not smoothed over.

struct IndustryPart: Equatable {
  let part: Int
  let kind: String
  let position: [Double]  // region metres, z up
}

struct IndustryLook: Equatable {
  let revision: Int
  let ticks: Int
  let machine: String  // the drawing's digest, first 16 hex digits
  let state: String
  let sequence: Int
  let parts: [IndustryPart]
  let body: String?  // the label of the body at the interface, if one is there
}

enum IndustryRefusal: Error, Equatable {
  case notALook(String)
  case revisionWentBackwards(Int, Int)
  case partOutsideTheGrammar(String)
  case stateSaidTwice(String, String)  // by number in the region, by name from the host
  case notReadOnly
}

final class IndustrySession {
  // The kernel's numbers, 0 to 7 (Core FV_MACHINE_DRAWN to FV_MACHINE_DISMANTLED).
  static let states = ["drawn", "trialled", "built", "running", "stopped", "broken", "repaired", "dismantled"]
  static let kinds = Set([
    "frame", "post", "beam", "base", "wheel", "axle", "drum", "lever", "gear", "pulley", "rope",
    "strap", "chain", "flywheel", "weight", "spring", "brake", "pawl", "stop", "governor", "crank",
    "handle", "treadle", "rope_end", "hook", "basket", "sled",
  ])
  private(set) var last: IndustryLook?
  private(set) var looks = 0

  // Decode one `look` as Core's `workshop-host look ROOT` prints it. `allow` names the acts
  // a session may perform; this session allows exactly one, and refuses to be built with more.
  init(allow: Set<String> = ["look"]) throws {
    guard allow == ["look"] else { throw IndustryRefusal.notReadOnly }
  }

  @discardableResult
  func take(_ data: Data) throws -> IndustryLook {
    guard let any = try? JSONSerialization.jsonObject(with: data), let root = any as? [String: Any]
    else { throw IndustryRefusal.notALook("not a JSON object") }
    guard let region = root["region"] as? [String: Any] ?? root["look"] as? [String: Any] ?? Optional(root),
      let revision = region["revision"] as? Int, let entities = region["entities"] as? [[String: Any]]
    else { throw IndustryRefusal.notALook("no region revision and entities") }
    if let l = last, revision < l.revision {
      throw IndustryRefusal.revisionWentBackwards(l.revision, revision)
    }
    var parts: [IndustryPart] = []
    var machine = ""
    var body: String?
    var state = "drawn"
    var numbered: String?
    var sequence = 0
    for e in entities {
      guard let label = e["label"] as? String else { continue }
      let pos = (e["at"] as? [Double]) ?? (e["position"] as? [Double]) ?? ((e["transform"] as? [String: Any])?["position"] as? [Double]) ?? []
      // Core's region host keeps the machine's life on the base part as typed values
      // (`state`: {"type": "integer", "value": 4}); MutSea's mechanism command keeps it on a
      // machine entity as `mechanism.state`. Both use the kernel's numbers.
      if let c = e["creative"] as? [String: Any], let v = c["variables"] as? [String: Any] {
        func number(_ names: String...) -> Int? {
          for n in names { if let i = (v[n] as? Int) ?? ((v[n] as? [String: Any])?["value"] as? Int) { return i } }
          return nil
        }
        if let s = number("mechanism.state", "state") {
          guard Self.states.indices.contains(s) else { throw IndustryRefusal.notALook("machine state \(s)") }
          state = Self.states[s]
          numbered = state
        }
        if let q = number("mechanism.sequence") { sequence = q }
      }
      let pieces = label.split(separator: "/").map(String.init)
      if pieces.count == 3, pieces[0] == "part", let n = Int(pieces[1]) {
        guard n >= 1, Self.kinds.contains(pieces[2]) else {
          throw IndustryRefusal.partOutsideTheGrammar(label)
        }
        parts.append(IndustryPart(part: n, kind: pieces[2], position: pos))
      } else if pieces.count == 2, pieces[0] == "machine" {
        machine = pieces[1]
      } else if pieces.count >= 2, pieces[0] == "body" {
        body = label
      }
    }
    if let m = root["machine"] as? [String: Any] {
      if let s = m["state"] as? String, Self.states.contains(s) {
        if let n = numbered, n != s { throw IndustryRefusal.stateSaidTwice(n, s) }
        state = s
      }
      if let q = m["sequence"] as? Int { sequence = q }
      if machine.isEmpty, let d = (m["drawing"] as? String) ?? (m["digest"] as? String) { machine = String(d.prefix(16)) }
    }
    parts.sort { $0.part < $1.part }
    let look = IndustryLook(
      revision: revision, ticks: (root["ticks_done"] as? Int) ?? (region["ticks_replayed"] as? Int) ?? 0,
      machine: machine, state: state, sequence: sequence, parts: parts, body: body)
    last = look
    looks += 1
    return look
  }

  // Ask the host. The only argument is `look`; anything else is refused before a process
  // starts. `host` is Core's workshop-host binary and `root` the region's journal directory.
  func look(host: URL, root: URL) throws -> IndustryLook {
    let p = Process()
    p.executableURL = host
    p.arguments = ["look", root.path]
    let out = Pipe()
    p.standardOutput = out
    p.standardError = FileHandle.nullDevice
    try p.run()
    let data = out.fileHandleForReading.readDataToEndOfFile()
    p.waitUntilExit()
    guard p.terminationStatus == 0 else { throw IndustryRefusal.notALook("host exit \(p.terminationStatus)") }
    return try take(data)
  }

  // One line a viewer can show, from what the kernel committed and nothing more.
  var caption: String {
    guard let l = last else { return "No look yet." }
    let who = l.body.map { " · \($0) at the interface" } ?? ""
    return "machine \(l.machine) \(l.state) · sequence \(l.sequence) · \(l.parts.count) parts · revision \(l.revision)\(who)"
  }
}
