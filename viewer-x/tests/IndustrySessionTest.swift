// swiftc -parse-as-library -D INDUSTRY_TEST ../IndustrySession.swift IndustrySessionTest.swift -o /tmp/industry-test && /tmp/industry-test
// The read-only session decodes a region look, refuses a backwards revision, a part outside
// the grammar and any allowance beyond looking. The fixture is synthetic.
import Foundation

@main struct IndustrySessionTest {
  static func main() throws {
    let look1 = """
      {"region":{"revision":41,"entities":[
        {"label":"machine/0123456789abcdef","position":[32,32,0],"creative":{"variables":{"mechanism.state":2,"mechanism.sequence":5}}},
        {"label":"part/6/crank","position":[32.0,32.52,1.1]},
        {"label":"part/1/base","position":[32.0,32.0,0.05]},
        {"label":"body/0","position":[32.0,32.72,0]}]},
       "ticks_done":37}
      """
    let s = try IndustrySession()
    let a = try s.take(look1.data(using: .utf8)!)
    precondition(a.revision == 41 && a.ticks == 37 && a.machine == "0123456789abcdef")
    precondition(a.state == "running" && a.sequence == 5 && a.body == "body/0")
    precondition(a.parts.map(\.part) == [1, 6] && a.parts[1].kind == "crank")
    precondition(s.caption.contains("running") && s.caption.contains("2 parts"))

    let older = look1.replacingOccurrences(of: "\"revision\":41", with: "\"revision\":40")
    do {
      _ = try s.take(older.data(using: .utf8)!)
      preconditionFailure("a backwards revision was taken")
    } catch IndustryRefusal.revisionWentBackwards(let have, let got) {
      precondition(have == 41 && got == 40)
    }
    let foreign = look1.replacingOccurrences(of: "part/6/crank", with: "part/6/engine")
    do {
      _ = try s.take(foreign.data(using: .utf8)!)
      preconditionFailure("a part outside the grammar was taken")
    } catch IndustryRefusal.partOutsideTheGrammar(let label) {
      precondition(label == "part/6/engine")
    }
    do {
      _ = try s.take("[1,2,3]".data(using: .utf8)!)
      preconditionFailure("a list was taken as a look")
    } catch IndustryRefusal.notALook { }
    do {
      _ = try IndustrySession(allow: ["look", "run"])
      preconditionFailure("a session that may run was made")
    } catch IndustryRefusal.notReadOnly { }
    precondition(s.looks == 1 && s.last == a)
    print("industry session: \(s.caption)")
  }
}
