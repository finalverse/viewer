// swiftc -parse-as-library -D INDUSTRY_TEST ../IndustrySession.swift IndustrySessionTest.swift -o /tmp/industry-test && /tmp/industry-test
// The read-only session decodes a region look, refuses a backwards revision, a part outside
// the grammar and any allowance beyond looking. The fixture is synthetic.
import Foundation

@main struct IndustrySessionTest {
  static func main() throws {
    let look1 = """
      {"region":{"revision":41,"entities":[
        {"label":"machine/0123456789abcdef","position":[32,32,0],"creative":{"variables":{"mechanism.state":3,"mechanism.sequence":5}}},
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

    // the numbers and the kinds are the kernel's (Core civilization/include/finalverse/mechanism.h)
    precondition(IndustrySession.states == ["drawn", "trialled", "built", "running", "stopped", "broken", "repaired", "dismantled"])
    // as the lock names them, which is written from Core's source at one published commit
    let file = URL(fileURLWithPath: #filePath).deletingLastPathComponent().appendingPathComponent("../industry-core.lock.json")
    let lock = try JSONSerialization.jsonObject(with: Data(contentsOf: file)) as! [String: Any]
    precondition((lock["accepted_main"] as! String).range(of: "^[0-9a-f]{40}$", options: .regularExpression) != nil)
    precondition(lock["machine_states"] as! [String] == IndustrySession.states)
    precondition(Set(lock["part_kinds"] as! [String]) == IndustrySession.kinds && IndustrySession.kinds.count == 27)
    precondition(lock["allowed_acts"] as! [String] == ["look"])

    // the host says the state twice, by name and by number; a look where they differ is refused
    let named = look1.replacingOccurrences(of: "\"ticks_done\":37", with: "\"ticks_done\":37,\"machine\":{\"state\":\"running\"}")
    let agreed = try IndustrySession().take(named.data(using: .utf8)!)
    precondition(agreed.state == "running")
    do {
      _ = try IndustrySession().take(named.replacingOccurrences(of: "\"mechanism.state\":3", with: "\"mechanism.state\":4").data(using: .utf8)!)
      preconditionFailure("a look with two different states was taken")
    } catch IndustryRefusal.stateSaidTwice(let number, let name) {
      precondition(number == "stopped" && name == "running")
    }

    // the same number as Core's region host writes it: typed, on the base part
    let typed = """
      {"revision":7,"entities":[{"label":"part/1/base","at":[32,32,0.05],"creative":{"variables":{"state":{"type":"integer","value":4}}}}],"machine":{"state":"STATE"}}
      """
    let asHostWrites = try IndustrySession().take(typed.replacingOccurrences(of: "STATE", with: "stopped").data(using: .utf8)!)
    precondition(asHostWrites.state == "stopped")
    do {
      _ = try IndustrySession().take(typed.replacingOccurrences(of: "STATE", with: "running").data(using: .utf8)!)
      preconditionFailure("a typed state that differs from the name was taken")
    } catch IndustryRefusal.stateSaidTwice(let number, let name) {
      precondition(number == "stopped" && name == "running")
    }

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
