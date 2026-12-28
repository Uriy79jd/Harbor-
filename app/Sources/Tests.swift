import SwiftUI
import UIKit

/// The Tests app: programs that prove what works, and a report to copy.
struct TestsView: View {
    @EnvironmentObject private var runner: Runner
    @State private var copied = false

    private var showsScreen: Bool { runner.tasks.first { $0.id == "graphics" }?.state != .waiting }

    var body: some View {
        AppPage("Tests") {
            ScrollViewReader { proxy in
                PageScroll {
                    Text(summary).foregroundStyle(Color.quiet).padding(.horizontal, 4)
                    if let problem = runner.problem { Text(problem).foregroundStyle(Color.warn).padding(.horizontal, 4) }
                    Card {
                        ForEach(runner.tasks) { task in
                            if task.index > 0 { Divider().overlay(Color.hairline) }
                            TaskRow(task: task)
                        }
                    }
                    if showsScreen {
                        VStack(alignment: .leading, spacing: 10) {
                            Text("Drawn by an OpenHarmony program").font(.headline).padding(.horizontal, 4)
                            HarborScreen()
                                .aspectRatio(CGFloat(HB_SCREEN_W) / CGFloat(HB_SCREEN_H), contentMode: .fit)
                                .frame(maxWidth: .infinity, maxHeight: 420)
                                .background(.black)
                                .clipShape(RoundedRectangle(cornerRadius: 24, style: .continuous))
                        }
                        .id("screen")
                    }
                }
                .onChange(of: showsScreen) { _, shows in
                    if shows { withAnimation { proxy.scrollTo("screen", anchor: .bottom) } }
                }
            }
        } bar: {
            if let report = runner.report {
                WideButton(copied ? "Copied" : "Copy report", strong: true) {
                    UIPasteboard.general.string = report
                    copied = true
                }
            }
            WideButton(runner.isRunning ? "Running" : runner.report == nil ? "Run all tests" : "Run again", strong: runner.report == nil) {
                copied = false
                runner.runAll()
            }
            .disabled(runner.isRunning)
        }
    }

    private var summary: String {
        if runner.isRunning { return "Running" }
        if runner.tasks.allSatisfy({ $0.state == .waiting }) { return "OpenHarmony programs, run directly on this phone." }
        return "\(runner.passed) of \(runner.tasks.count) passed"
    }
}

private struct TaskRow: View {
    let task: ProofTask

    var body: some View {
        HStack(spacing: 14) {
            icon.font(.title3).frame(width: 26)
            VStack(alignment: .leading, spacing: 2) {
                Text(task.title)
                Text(subtitle).font(.footnote).foregroundStyle(Color.quiet)
            }
            Spacer(minLength: 0)
        }
        .padding(.vertical, 11)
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
        case .waiting: Image(systemName: "circle").foregroundStyle(Color.quiet)
        case .running: ProgressView()
        case .passed: Image(systemName: "checkmark.circle.fill").foregroundStyle(Color.accentInk)
        case .failed: Image(systemName: "xmark.circle.fill").foregroundStyle(Color.warn)
        }
    }
}
