import Foundation

// World X/Z uses the GLB horizontal axes; authored collision centres are Z-up metres.
struct WorldseedNavigation {
    struct Blocker {
        let x: Double
        let z: Double
        let halfX: Double
        let halfZ: Double
        let bottom: Double
        let top: Double
    }
    let bounds: ClosedRange<Double>
    let radius = 0.24
    let maxStep = 0.45
    let blockers: [Blocker]

    init?(authored rows: [[Double]], bounds: ClosedRange<Double> = -24 ... 24) {
        guard !rows.isEmpty, rows.count <= 8192, rows.allSatisfy({ r in
            r.count == 6 && r.allSatisfy(\.isFinite) && r[2] > 0 && r[3] > 0 && r[4] <= r[5]
        }) else { return nil }
        self.bounds = bounds
        blockers = rows.map { Blocker(x: $0[0], z: -$0[1], halfX: $0[2] / 2,
                                     halfZ: $0[3] / 2, bottom: $0[4], top: $0[5]) }
    }

    func move(eye: [Double], yaw: Double, forward: Double, right: Double) -> [Double]? {
        guard eye.count == 3, eye.allSatisfy(\.isFinite), yaw.isFinite,
              forward.isFinite, right.isFinite, hypot(forward, right) <= maxStep
        else { return nil }
        let dx = -sin(yaw) * forward + cos(yaw) * right
        let dz = -cos(yaw) * forward - sin(yaw) * right
        let x = eye[0] + dx, z = eye[2] + dz
        guard bounds.contains(eye[0]), bounds.contains(eye[2]),
              bounds.contains(x), bounds.contains(z)
        else { return nil }
        // Sweep the entire step through conservative expanded rectangles, not only its endpoint.
        let feet = eye[1] - 1.65
        for b in blockers where b.bottom <= feet + 1.9 && b.top >= feet + 0.02 {
            var enter = 0.0, exit = 1.0
            let axes = [(eye[0], dx, b.x, b.halfX + radius),
                        (eye[2], dz, b.z, b.halfZ + radius)]
            for (position, delta, centre, half) in axes {
                if abs(delta) < 1e-12 {
                    if abs(position - centre) > half { enter = 2 }
                } else {
                    let near = (centre - half - position) / delta
                    let far = (centre + half - position) / delta
                    enter = max(enter, min(near, far))
                    exit = min(exit, max(near, far))
                }
            }
            if enter <= exit { return nil }
        }
        return [x, eye[1], z]
    }
}
