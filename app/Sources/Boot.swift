import SwiftUI
import UIKit

/// Everything HarmonyOS says while it boots: kept in a file line by line, so that it survives the app closing in the middle of it.
final class BootLog: @unchecked Sendable {
    struct State {
        var stage = ""
        var scripts = 0
        var launched = 0
        var ended = 0
        var errors = 0
        var tail: [String] = []
        var lastLine = Date()
    }

    static let file = Harbor.documents.appendingPathComponent("harbor-boot.txt")
    private let lock = NSLock()
    private var state = State()
    private var handle: FileHandle?
    private var seen: [String: Int] = [:]
    private var written = 0
    private var rest = Data()

    var now: State { lock.withLock { state } }

    func begin() {
        lock.withLock {
            state = State()
            seen = [:]
            written = 0
            rest = Data()
            FileManager.default.createFile(atPath: Self.file.path, contents: nil)
            handle = try? FileHandle(forWritingTo: Self.file)
        }
    }

    func write(_ data: Data) {
        lock.withLock {
            rest.append(data)
            while let end = rest.firstIndex(of: 10) {
                line(String(decoding: rest[rest.startIndex..<end], as: UTF8.self))
                rest = Data(rest[rest.index(after: end)...])
            }
        }
    }

    /// Lines that say nothing about why something does not work: tracing files, the label of every setting, this phone's lack of a token chip.
    private static let noise = ["/tracing/", "[PARAM][INFO]", "TrySpmAddEntries", "TryAddPermissionToKernel", "le_epoll.c", "starttime:", "PrintParcelData",
                                "GetBacktrace fail", "Get stack range error", "failed get gid", "[LoopEvent][INFO]"]

    private func line(_ text: String) {
        state.lastLine = Date()
        if let r = text.range(of: "boot job "), text.hasSuffix(" start.") { state.stage = String(text[r.upperBound...].dropLast(7)) }
        if let r = text.range(of: "cfg count ") { state.scripts = Int(text[r.upperBound...].prefix { $0.isNumber }) ?? 0 }
        if text.contains("ServiceStart started info") { state.launched += 1 }
        if text.hasPrefix("[harbor]"), text.contains(" ended with result ") || text.contains(" was ended by signal ") { state.ended += 1 }
        guard !Self.noise.contains(where: text.contains) else { return }
        // The same message with other numbers is still the same message.
        let kind = String(text.filter { !$0.isNumber }.prefix(160))
        let times = (seen[kind] ?? 0) + 1
        seen[kind] = times
        guard times <= 3 else { return }
        let error = text.contains("[ERROR]") || text.hasPrefix("[E]") || text.hasPrefix("[F]") || text.contains("by signal")
        if error { state.errors += 1 }
        let short = String(text.prefix(400)) + (times == 3 ? "   (more like this are left out)" : "")
        state.tail.append(short)
        if state.tail.count > 250 { state.tail.removeFirst(50) }
        guard written < 150_000 else { return }
        written += short.utf8.count + 1
        try? handle?.write(contentsOf: Data((short + "\n").utf8))
    }
}

@MainActor
final class Boot: ObservableObject {
    enum Phase { case off, booting, settled, stopping }

    @Published private(set) var phase = Phase.off
    @Published private(set) var log = BootLog.State()
    @Published private(set) var running = 0
    @Published private(set) var problem: String?
    @Published private(set) var report: String?

    /// Whether it is far enough to be used.
    var isUp: Bool { phase == .settled && running > 0 }

    /// A number and what it counts, for the home screen.
    var summary: (String, String) {
        switch phase {
        case .off: return ("Off", Harbor.problem != nil ? "System files are missing" : problem != nil ? "It closed Harbor last time. Tap for the log." : "Not running")
        case .booting: return ("\(running)", "services, starting up")
        case .settled: return running > 0 ? ("\(running)", "services running") : ("0", "services left")
        case .stopping: return ("\(running)", "services, shutting down")
        }
    }

    private let writer = BootLog()
    private var began = Date()
    private static let marker = Harbor.documents.appendingPathComponent("harbor-booting")

    init() {
        guard let text = try? String(contentsOf: BootLog.file, encoding: .utf8), !text.isEmpty else { return }
        if FileManager.default.fileExists(atPath: Self.marker.path) {
            try? FileManager.default.removeItem(at: Self.marker)
            problem = "Harbor closed during the last boot. The log shows how far it got and where it stopped."
            report = "HARBOR BOOT LOG\n" + Harbor.header + "\nHARBOR CLOSED DURING THIS BOOT\n" + (Harbor.lastCrash ?? "iOS closed it without a reason.\n") + "\n" + text
        }
    }

    func start() {
        guard phase == .off else { return }
        problem = Harbor.problem
        guard problem == nil else { return }
        report = nil
        writer.begin()
        FileManager.default.createFile(atPath: Self.marker.path, contents: nil)
        Harbor.sink.connectBoot { [writer] in writer.write($0) }
        began = Date()
        phase = .booting
        Task {
            let failure: String? = await Harbor.offMain {
                var error = [CChar](repeating: 0, count: 512)
                return hb_boot(&error, 512) < 0 ? String(cString: error) : nil
            }
            if let failure {
                problem = failure
                finish()
                return
            }
            while phase != .off, hb_booted() {
                refresh()
                if phase == .booting, log.launched > 0, Date().timeIntervalSince(log.lastLine) > 12 || Date().timeIntervalSince(began) > 90 {
                    phase = .settled
                    try? FileManager.default.removeItem(at: Self.marker)
                }
                try? await Task.sleep(for: .milliseconds(250))
            }
            if phase != .off { finish() }
        }
    }

    func stop() {
        phase = .stopping
        makeReport()
        hb_shutdown()
    }

    private func finish() {
        makeReport()
        Task { _ = await Harbor.offMain { hb_wait(1, 5000) } }
        try? FileManager.default.removeItem(at: Self.marker)
        phase = .off
    }

    private func refresh() {
        log = writer.now
        running = Int(hb_services())
    }

    func makeReport() {
        if phase != .off { refresh() }
        guard phase != .off || report == nil else { return }
        var missing = [CChar](repeating: 0, count: 1024)
        hb_missing_calls(&missing, 1024)
        let text = (try? String(contentsOf: BootLog.file, encoding: .utf8)) ?? ""
        report = """
        HARBOR BOOT LOG
        \(Harbor.header)Time: \(Int(Date().timeIntervalSince(began))) s
        Reached: \(log.stage.isEmpty ? "nothing" : log.stage)
        Boot scripts: \(log.scripts), services launched: \(log.launched), ended: \(log.ended), still running: \(running)
        Missing calls: \(String(cString: missing).isEmpty ? "none" : String(cString: missing))

        \(text)
        """
    }
}

/// The System log app: how the system is doing, and what it says about itself.
struct LogView: View {
    @EnvironmentObject private var boot: Boot
    @State private var copied = false
    @State private var errorsOnly = false

    var body: some View {
        AppPage("System log") {
            ScrollViewReader { proxy in
                PageScroll {
                    status
                    if !lines.isEmpty { log }
                    Color.clear.frame(height: 1).id("end")
                }
                .onChange(of: boot.log.tail.last) { _, _ in if boot.phase == .booting { proxy.scrollTo("end") } }
            }
        } bar: {
            if boot.phase != .off || boot.report != nil {
                WideButton(copied ? "Copied" : "Copy log", strong: true) {
                    boot.makeReport()
                    UIPasteboard.general.string = boot.report
                    copied = true
                    Task { try? await Task.sleep(for: .seconds(2)); copied = false }
                }
            }
            WideButton(boot.phase == .off ? "Start" : "Shut down", strong: boot.phase == .off && boot.report == nil) {
                boot.phase == .off ? boot.start() : boot.stop()
            }
            .disabled(boot.phase == .stopping)
        }
    }

    private var title: String {
        switch boot.phase {
        case .off: return boot.report == nil ? "Not running" : "Stopped"
        case .booting: return "Starting up"
        case .settled: return boot.running > 0 ? "Running" : "Running, without services"
        case .stopping: return "Shutting down"
        }
    }

    private var status: some View {
        Card {
            HStack(spacing: 10) {
                Text(title).font(.title3.weight(.semibold))
                if boot.phase == .booting || boot.phase == .stopping { ProgressView() }
            }
            .padding(.vertical, 14)
            if let problem = boot.problem {
                Text(problem).foregroundStyle(Color.warn).padding(.bottom, 14)
            }
            if boot.log.launched > 0 || boot.phase == .booting {
                FactRow("Stage", boot.log.stage.isEmpty ? "init" : boot.log.stage)
                FactRow("Boot scripts read", "\(boot.log.scripts)")
                FactRow("Services launched", "\(boot.log.launched)")
                FactRow("Services running", "\(boot.running)")
                FactRow("Errors", "\(boot.log.errors)")
            }
        }
    }

    private var lines: [String] {
        let all = boot.log.tail
        return errorsOnly ? all.filter { $0.contains("[ERROR]") || $0.hasPrefix("[E]") || $0.hasPrefix("[F]") || $0.contains("by signal") } : all
    }

    private var log: some View {
        Card {
            Toggle("Errors only", isOn: $errorsOnly).tint(.accentInk).padding(.vertical, 10)
            Divider().overlay(Color.hairline)
            Text(lines.suffix(120).joined(separator: "\n"))
                .font(.system(size: 11, design: .monospaced))
                .textSelection(.enabled)
                .frame(maxWidth: .infinity, alignment: .leading)
                .padding(.vertical, 12)
        }
    }
}
