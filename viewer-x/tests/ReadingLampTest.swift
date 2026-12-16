import AppKit

// Exercise the real Viewer model and async loading without requiring a display.
// Simulate first presentation only after Storm has produced an engine.
@main struct ReadingLampTest {
    static func waitFor(_ done: () -> Bool, limit: Double = 35) {
        let deadline = Date().addingTimeInterval(limit)
        while !done() {
            precondition(Date() < deadline, "Timeout")
            RunLoop.main.run(until: Date().addingTimeInterval(0.01))
        }
    }
    static func main() {
        let model = Library()
        let entry = model.entries.first { $0.id == "sylvan-dusk" }!
        let ask = model.infinityAsk
        let question = "Dim only this reading lamp to half power and leave the garden unchanged."
        model.open(entry)
        waitFor { model.radianceEngine != nil }
        precondition(model.dusk)
        model.presentedFirstFrame()
        model.go(1, animated: false)
        let initial = model.camera
        precondition(model.lampPower == 1)
        ask.ask(question, model: model)
        precondition(ask.running)
        waitFor { !ask.running }
        if ProcessInfo.processInfo.environment["FINALVERSE_CANCEL_PROBE"] == "1" {
            RunLoop.main.run(until: Date().addingTimeInterval(1.5))
            precondition(ask.steps.isEmpty && ask.error == nil && ask.answer == nil && model.lampPower == 1)
            print("Cancelled. No proposal or lamp change.")
        } else {
            guard ask.fresh(model), let step = ask.steps.first else { fatalError(ask.error ?? "No step") }
            print(ask.answer ?? "", step.target, step.commands)
            precondition(model.lampPower == 1 && step.target == "reading:west:-1")
            precondition(!model.applyReading(step.commands, target: "east"))
            precondition(model.applyReading(step.commands, target: step.target))
            precondition(model.lampPower == 0.5 && !ask.fresh(model))
            precondition(model.camera["reading_power"] as? Double == 0.5)
            model.undoReading()
            precondition(model.lampPower == 1 && model.previousPower == nil)
            precondition(NSDictionary(dictionary: initial).isEqual(to: model.camera))
            print("Applied 0.5, rejected stale ticket and restored all camera parameters.")
            ask.ask(question, model: model)
            model.close()
            RunLoop.main.run(until: Date().addingTimeInterval(1))
            precondition(model.radianceEngine == nil && ask.steps.isEmpty && !model.dusk)
            print("Closed during request. No late mutation.")
            // Spin only until the scene begins asynchronous Metal preparation.
            model.open(entry)
            let deadline = Date().addingTimeInterval(10)
            while model.scenePath == nil {
                precondition(Date() < deadline)
                RunLoop.main.run(until: Date().addingTimeInterval(0.001))
            }
            precondition(model.radianceEngine == nil)
            print("Closing before the loader returns.")
            model.close()
            RunLoop.main.run(until: Date().addingTimeInterval(2))
            precondition(model.radianceEngine == nil && model.camera.isEmpty && !model.dusk)
            print("No stale engine attached.")
        }
        model.close()
    }
}
