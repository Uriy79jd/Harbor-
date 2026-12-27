import SwiftUI

@main
struct HarborApp: App {
    @StateObject private var runner = Runner()
    @StateObject private var terminal = Terminal()
    @StateObject private var boot = Boot()

    var body: some Scene {
        WindowGroup {
            ContentView()
                .environmentObject(runner)
                .environmentObject(terminal)
                .environmentObject(boot)
                .task { if ProcessInfo.processInfo.arguments.contains("--autorun") { runner.runAll() } }
                .task { if ProcessInfo.processInfo.arguments.contains("--boot") { boot.start() } }
        }
    }
}
