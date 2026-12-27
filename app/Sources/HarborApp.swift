import SwiftUI

@main
struct HarborApp: App {
    @StateObject private var runner = Runner()
    @StateObject private var terminal = Terminal()

    var body: some Scene {
        WindowGroup {
            ContentView()
                .environmentObject(runner)
                .environmentObject(terminal)
                .task { if ProcessInfo.processInfo.arguments.contains("--autorun") { runner.runAll() } }
        }
    }
}
