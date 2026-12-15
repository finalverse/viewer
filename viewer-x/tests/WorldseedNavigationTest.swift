import Foundation

@main struct WorldseedNavigationTest {
    static func main() {
        let rows = [[2.0, 0.0, 0.2, 0.2, 0.0, 2.0],
                    [0.0, 2.0, 0.5, 0.12, 0.0, 1.0],
                    [0.0, 0.0, 4.0, 4.0, 3.0, 4.0],
                    [0.0, 0.0, 4.0, 4.0, -1.0, 0.0]]
        precondition(WorldseedNavigation(authored: []).map { _ in false } ?? true)
        precondition(WorldseedNavigation(authored: [[0, 0, .infinity, 1, 0, 1]]) == nil)
        let n = WorldseedNavigation(authored: rows)!
        precondition(n.move(eye: [0, 1.65, 0], yaw: 0, forward: 0.20, right: 0) == [0, 1.65, -0.20])
        precondition(n.move(eye: [1.5, 1.65, 0], yaw: 0, forward: 0, right: 0.4) == nil)
        precondition(n.move(eye: [0, 1.65, -1.6], yaw: 0, forward: 0.45, right: 0) == nil)
        precondition(n.move(eye: [0, 1.65, 23.95], yaw: 0, forward: -0.2, right: 0) == nil)
        precondition(n.move(eye: [0, 1.65, 0], yaw: 0, forward: 1, right: 0) == nil)
        precondition(n.move(eye: [0, 1.65, 0], yaw: .nan, forward: 0.2, right: 0) == nil)
        let rotated = n.move(eye: [0, 1.65, 0], yaw: .pi/2, forward: 0.2, right: 0)!
        precondition(abs(rotated[0] + 0.2) < 1e-9 && abs(rotated[2]) < 1e-9)
        print("WORLDSEED navigation: 9 deterministic checks passed")
    }
}
