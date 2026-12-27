import SwiftUI

@main
struct HarborApp: App {
    @StateObject private var runner = Runner()

    var body: some Scene {
        WindowGroup {
            ContentView()
                .environmentObject(runner)
                .task { if ProcessInfo.processInfo.arguments.contains("--autorun") { runner.runAll() } }
        }
    }
}
