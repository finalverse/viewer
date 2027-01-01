// swiftc -parse-as-library -D INDUSTRY_TEST ../IndustrySession.swift IndustrySessionDrive.swift -o industry-drive
//   industry-drive HOST ROOT     one read-only look at a region through Core's workshop-host, as JSON, plus the refusals
// A driver for the acceptance check of a read-only session: it prints what the session decoded so that it can be
// compared, outside this process, with what the host printed. It cannot write: the session allows only "look".
import Foundation

@main struct IndustrySessionDrive {
  static func main() throws {
    let a = CommandLine.arguments
    guard a.count == 3 else { FileHandle.standardError.write("industry-drive HOST ROOT\n".data(using: .utf8)!); exit(2) }
    var refused: [String] = []
    do { _ = try IndustrySession(allow: ["look", "build"]) } catch { refused.append("allow look+build: \(error)") }
    do { _ = try IndustrySession(allow: ["run"]) } catch { refused.append("allow run: \(error)") }
    do { _ = try IndustrySession(allow: []) } catch { refused.append("allow nothing: \(error)") }
    let s = try IndustrySession()
    let l = try s.look(host: URL(fileURLWithPath: a[1]), root: URL(fileURLWithPath: a[2]))
    let again = try s.look(host: URL(fileURLWithPath: a[1]), root: URL(fileURLWithPath: a[2]))
    let out: [String: Any] = [
      "revision": l.revision, "ticks": l.ticks, "machine": l.machine, "state": l.state, "sequence": l.sequence, "body": l.body ?? NSNull(),
      "parts": l.parts.map { ["part": $0.part, "kind": $0.kind, "at": $0.position] }, "caption": s.caption,
      "second_look_equal": again == l, "looks": s.looks, "refused_allowances": refused, "arguments_to_host": ["look", a[2]],
    ]
    let j = try JSONSerialization.data(withJSONObject: out, options: [.prettyPrinted, .sortedKeys])
    print(String(data: j, encoding: .utf8)!)
  }
}
