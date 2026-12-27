import SwiftUI
import UIKit

struct ContentView: View {
    @SceneStorage("tab") private var tab = "boot"

    var body: some View {
        TabView(selection: $tab) {
            BootView().tabItem { Label("Boot", systemImage: "power") }.tag("boot")
            TerminalView().tabItem { Label("Terminal", systemImage: "terminal") }.tag("terminal")
            TestsView().tabItem { Label("Tests", systemImage: "checklist") }.tag("tests")
        }
        .onAppear { if ProcessInfo.processInfo.arguments.contains("--tests") { tab = "tests" }
            if ProcessInfo.processInfo.arguments.contains("--boot") { tab = "boot" } }
    }
}

struct TestsView: View {
    @EnvironmentObject private var runner: Runner
    @State private var copied = false

    private var showsScreen: Bool { runner.tasks.first { $0.id == "graphics" }?.state != .waiting }

    var body: some View {
        NavigationStack {
            ScrollViewReader { proxy in
                List {
                    Section {
                        ForEach(runner.tasks) { task in TaskRow(task: task) }
                    } header: {
                        Text(summary).textCase(nil)
                    } footer: {
                        if let problem = runner.problem { Text(problem).foregroundStyle(.orange) }
                    }
                    if showsScreen {
                        Section("Drawn by HarmonyOS code") {
                            HarborScreen()
                                .aspectRatio(CGFloat(HB_SCREEN_W) / CGFloat(HB_SCREEN_H), contentMode: .fit)
                                .frame(maxWidth: .infinity, maxHeight: 420)
                                .listRowInsets(EdgeInsets())
                                .listRowBackground(Color.black)
                        }
                        .id("screen")
                    }
                }
                .onChange(of: showsScreen) { _, shows in
                    if shows { withAnimation { proxy.scrollTo("screen", anchor: .bottom) } }
                }
            }
            .navigationTitle("Tests")
            .safeAreaInset(edge: .bottom) { buttons }
        }
    }

    private var summary: String {
        if runner.isRunning { return "Running" }
        if runner.tasks.allSatisfy({ $0.state == .waiting }) { return "Real HarmonyOS programs, run directly on this iPhone" }
        return "\(runner.passed) of \(runner.tasks.count) passed"
    }

    private var buttons: some View {
        VStack(spacing: 10) {
            if let report = runner.report {
                Button {
                    UIPasteboard.general.string = report
                    copied = true
                } label: {
                    Label(copied ? "Copied" : "Copy report", systemImage: copied ? "checkmark" : "doc.on.doc")
                        .font(.headline)
                        .frame(maxWidth: .infinity, minHeight: 34)
                }
                .buttonStyle(.borderedProminent)
                .sensoryFeedback(.success, trigger: copied) { _, now in now }
            }
            runButton
        }
        .controlSize(.large)
        .buttonBorderShape(.capsule)
        .padding(.horizontal, 20)
        .padding(.vertical, 12)
        .background(.bar)
    }

    @ViewBuilder private var runButton: some View {
        let button = Button {
            copied = false
            runner.runAll()
        } label: {
            HStack(spacing: 8) {
                if runner.isRunning { ProgressView() }
                Text(runner.isRunning ? "Running tasks" : runner.report == nil ? "Run all tasks" : "Run again")
            }
            .font(.headline)
            .frame(maxWidth: .infinity, minHeight: 34)
        }
        .disabled(runner.isRunning)
        if runner.report == nil { button.buttonStyle(.borderedProminent) } else { button.buttonStyle(.bordered) }
    }
}

private struct TaskRow: View {
    let task: ProofTask

    var body: some View {
        HStack(spacing: 14) {
            icon.font(.title3).frame(width: 28)
            VStack(alignment: .leading, spacing: 2) {
                Text(task.title)
                Text(subtitle).font(.footnote).foregroundStyle(.secondary)
            }
        }
        .padding(.vertical, 4)
        .accessibilityElement(children: .combine)
    }

    private var subtitle: String {
        switch task.state {
        case .failed(let why): return "Failed: \(why)"
        case .passed: return "Passed in \(String(format: "%.2f", task.seconds)) s"
        default: return task.detail
        }
    }

    @ViewBuilder private var icon: some View {
        switch task.state {
        case .waiting: Image(systemName: "circle").foregroundStyle(.tertiary)
        case .running: ProgressView()
        case .passed: Image(systemName: "checkmark.circle.fill").foregroundStyle(.green)
        case .failed: Image(systemName: "xmark.circle.fill").foregroundStyle(.red)
        }
    }
}
