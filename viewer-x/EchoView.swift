import MetalKit
import SwiftUI

struct EchoViewport: NSViewRepresentable {
  let surface: EchoSurface
  func makeNSView(context: Context) -> EchoSurface { surface }
  func updateNSView(_ view: EchoSurface, context: Context) {}
}

private let pearl = Color(red: 1, green: 0.913, blue: 0.75)
private let dusk = Color(red: 0.034, green: 0.076, blue: 0.092)
private let water = Color(red: 0.565, green: 0.951, blue: 0.866)

struct EchoView: View {
  @StateObject var game = EchoChapter()
  @State var monitor: Any?
  @State var settings = false
  func chip(_ name: String, lit: Bool = false, _ action: @escaping () -> Void) -> some View {
    Button(action: action) {
      Text(name).font(.system(size: 14, weight: .semibold))
        .foregroundStyle(lit ? dusk : pearl)
        .padding(.horizontal, 14).padding(.vertical, 10)
        .background(lit ? pearl : dusk.opacity(0.82), in: Capsule())
        .overlay(Capsule().stroke(pearl.opacity(0.26)))
    }.buttonStyle(.plain)
  }
  var toolbar: some View {
    HStack(spacing: 12) {
      Image(systemName: "waveform").foregroundStyle(water)
      Text("F I N A L V E R S E").font(.system(size: 12, weight: .bold))
      Text(" / ").opacity(0.38)
      Text(game.place).font(.system(size: 20, design: .serif))
      Spacer()
      if game.busy { ProgressView().controlSize(.small) }
      chip("Chronicle   J", lit: game.journal) { game.press("j") }
      chip(game.mute ? "Sound off   M" : "Sound on   M") { game.press("m") }
      chip(game.pause ? "Resume   P" : "Pause   P") { game.press("p") }
      if game.surface.layers != nil && !game.offline {
        if game.hold {
          chip("Resume art") { game.commission("resume") }
        } else if game.working {
          chip("Stop building") { game.commission("cancel") }
        } else {
          chip("Weave   ·   R" + String(game.revision)) { game.commission("live") }
        }
      }
      chip("Controls") { settings.toggle() }
    }.padding(.horizontal, 25).padding(.top, 16)
  }
  var panel: some View {
    VStack(alignment: .leading, spacing: 16) {
      Text("The Songweaver’s Chronicle").font(.system(size: 29, design: .serif)).foregroundStyle(
        pearl)
      if let s = game.state, let d = s.deed {
        Text("You held \(d.motif) against the Shade. The Star Whale carries a \(d.patch).").font(
          .system(size: 19, design: .serif))
        Text(game.sequence).font(.title).foregroundStyle(water)
        HStack {
          chip("Hear my song") { game.queue(s.phrase) }
          chip("Source") { game.detail.toggle() }
        }
        if game.detail {
          Text("Anya   /   \(d.revision)   /   \(d.id)\n\(d.head)").font(
            .system(.caption, design: .monospaced)
          ).textSelection(.enabled)
        }
        chip("Withdraw Anya’s recall") { game.forget = true }
      } else {
        Text(
          game.state?.revoked == true
            ? "Anya’s private recall is closed. The sculpture remains."
            : "The first page is still blank."
        ).font(.title3)
      }
      if let c = game.state?.civic {
        Divider()
        Text("Life along the river").font(.system(size: 23, design: .serif)).foregroundStyle(pearl)
        Text("\(c.worker)’s next task is to \(c.work).")
        Text(
          "\(c.completed) completed  ·  \(c.available) hours available  ·  \(c.reserved) reserved"
        )
        .font(.caption).foregroundStyle(water)
        Text("Private simulation   /   \(c.turns.count) residents on the rota")
          .font(.caption).opacity(0.8)
      }
      Divider()
      HStack {
        chip("New telling") { game.confirm = true }
        chip("Return   J", lit: true) { game.journal = false }
      }
    }.frame(width: 425, alignment: .leading).padding(30).background(
      dusk.opacity(0.98), in: RoundedRectangle(cornerRadius: 21))
  }
  var options: some View {
    VStack(alignment: .leading, spacing: 12) {
      Text("Explore Terra Nova").font(.title2)
      Text(
        "A / D    Walk along the bank     W / S    Approach or step back\nQ / E    Turn, or drag the view     Space    Interact or follow\n1 / 2 / 3    Sound a note     R    Listen again     F    Defer\nH    Hide controls     X    Step away     U    Undo last artwork\nController     A interact     B / X / Y notes     LB replay     RB journal"
      )
      .lineSpacing(5)
      HStack {
        Text("Volume")
        Slider(value: $game.volume, in: 0...1).onChange(of: game.volume) { v in
          game.sound.volume = Float(v)
        }
      }
      Toggle("Reduce motion", isOn: $game.still).onChange(of: game.still) { v in
        game.surface.still = v
      }
      HStack {
        chip("Pool") {
          game.go(-12)
          settings = false
        }
        chip("Workshop") {
          game.go(0)
          settings = false
        }
        chip("Grove") {
          game.go(12)
          settings = false
        }
        chip("Done", lit: true) { settings = false }
      }
    }.padding(25).background(dusk, in: RoundedRectangle(cornerRadius: 20))
  }
  @ViewBuilder var actions: some View {
    if let b = game.beat {
      if !game.near {
        chip(game.goal == nil ? "Follow the wisp    ↵" : "Walking…", lit: true) { game.act() }
      } else {
        if game.stage == 0 || (game.stage == 1 && game.invitation == .listening) {
          ForEach(0..<3, id: \.self) { i in
            chip("\(i+1)   " + game.state!.story.notes[i]) { game.answer(String(i + 1)) }
          }
        }
        if game.stage == 2 {
          chip("Wake") { game.inspectWork("1") }
          chip("Marks") { game.inspectWork("2") }
          chip("Offcut") { game.inspectWork("3") }
        }
        if game.stage == 4 {
          chip("1   River", lit: game.selected == "River") { game.answer("1") }
          chip("2   Stars", lit: game.selected == "Stars") { game.answer("2") }
        }
        if game.stage == 3 { chip("Later    F") { game.press("f") } }
        if game.stage == 5 || game.stage == 7 || game.page == 10 {
          ForEach(0..<3, id: \.self) { i in
            chip(
              "\(i+1)    " + game.state!.story.notes[i],
              lit: game.input.last == Character(String(i + 1))
            ) { game.answer(String(i + 1)) }
          }
        } else {
          if game.stage == 1 && game.invitation == .asking {
            chip("Step away   X") { game.interrupt() }
          } else if game.stage == 1 && game.invitation == .interrupted {
            chip("Ask again    ↵", lit: true) { game.act() }
          } else if game.stage != 1 || game.invitation != .listening {
            chip(b.action + "    ↵", lit: true) { game.act() }
          }
        }
      }
      chip("Replay   R") { game.replay() }
    }
  }
  var dialogue: some View {
    VStack(spacing: 9) {
      if !game.caption.isEmpty {
        Text(game.caption).font(.system(size: 15, weight: .semibold)).padding(.horizontal, 14)
          .padding(.vertical, 6).background(dusk.opacity(0.8), in: Capsule())
      }
      HStack {
        if let b = game.beat {
          Text(game.near ? b.speaker.uppercased() : "THE RIVER PATH").font(
            .system(size: 12, weight: .heavy)
          ).tracking(2.1).foregroundStyle(water)
          if game.near && [4, 5, 7, 10].contains(game.page) {
            Text(game.sequence).font(.headline).foregroundStyle(pearl)
          }
        }
      }
      Text(dialogueText).font(.system(size: 21, design: .serif)).multilineTextAlignment(.center)
        .lineLimit(2).minimumScaleFactor(0.8)
      HStack(spacing: 10) { actions }.disabled(game.busy)
    }.padding(.horizontal, 24).padding(.bottom, 19).shadow(color: .black.opacity(0.6), radius: 3)
  }
  var dialogueText: String {
    if !game.instruction.isEmpty { return game.instruction }
    if !game.near {
      return game.surface.target > 5
        ? "The mint light turns east, towards Whisperwood."
        : "Follow the river to the willow workshop."
    }
    if game.stage == 1 || game.stage == 0 && !game.variant { return game.waitingText }
    if !game.line.isEmpty { return game.line }
    return game.beat?.line ?? "An Echo in the Silence"
  }
  var body: some View {
    ZStack {
      EchoViewport(surface: game.surface).ignoresSafeArea()
      LinearGradient(
        stops: [
          .init(color: dusk.opacity(0.84), location: 0), .init(color: .clear, location: 0.17),
          .init(color: .clear, location: 0.66), .init(color: dusk.opacity(0.95), location: 1),
        ], startPoint: .top, endPoint: .bottom
      ).allowsHitTesting(false)
      if game.portrait && !game.hiddenHUD {
        VStack {
          Spacer()
          HStack {
            Text("Elara Vayne").font(.system(size: 26, design: .serif)).foregroundStyle(pearl)
            Spacer()
            chip("Play take   R", lit: true) { game.playTake() }
            chip("Portrait") { game.surface.closeUp = 1 }
            chip("Full figure") { game.surface.closeUp = 0 }
            chip(game.mute ? "Unmute" : "Mute") { game.press("m") }
          }.padding(24)
        }
      } else if game.atelier {
        atelierBar
      } else if !game.hiddenHUD {
        VStack {
          toolbar
          Spacer()
          if !game.pause { dialogue }
        }
      }
      if game.pause { chip("Resume the chapter   P", lit: true) { game.press("p") } }
      if game.journal { panel }
      if settings { options }
    }.foregroundStyle(Color.white).frame(minWidth: 960, minHeight: 595).preferredColorScheme(.dark)
      .alert("Begin a new telling?", isPresented: $game.confirm) {
        Button("Cancel", role: .cancel) {}
        Button("Begin") { game.newTelling() }
      } message: {
        Text("The current history stays archived. The next visit opens your new telling.")
      }
      .alert("Withdraw Anya’s recall?", isPresented: $game.forget) {
        Button("Cancel", role: .cancel) {}
        Button("Withdraw", role: .destructive) {
          game.send("forget")
          game.journal = false
        }
      } message: {
        Text(
          "The witness memory will be removed. The private event history and restored stone remain."
        )
      }
      .onAppear {
        NSApp.activate(ignoringOtherApps: true)
        game.begin()
        if game.atelier { return }
        monitor = NSEvent.addLocalMonitorForEvents(matching: .keyDown) { e in
          guard !e.modifierFlags.contains(.command), !game.forget, !game.confirm,
            e.window == game.surface.window
          else { return e }
          guard let k = e.charactersIgnoringModifiers?.lowercased() else { return e }
          if !e.isARepeat || ["a", "s", "w", "d", "q", "e"].contains(k) { game.press(k) }
          return nil
        }
      }.onDisappear {
        if let monitor { NSEvent.removeMonitor(monitor) }
        if game.working { game.commission("cancel") }
        game.sound.pause(true)
        game.stopDirection()
        if game.reader?.isRunning == true { game.reader?.terminate() }
        NSApp.terminate(nil)
      }
  }
}
