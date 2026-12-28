import SwiftUI
import UIKit

/// One thing a build has to prove. The list itself is in runtime/harbor_tasks.c.
struct ProofTask: Identifiable {
    enum State: Equatable { case waiting, running, passed, failed(String) }

    let index: Int
    let id: String
    let title: String
    let detail: String
    let expected: String?
    var state = State.waiting
    var output = ""
    var seconds = 0.0

    static var all: [ProofTask] {
        (0..<Int(hb_task_count())).map { i in
            let t = hb_task_at(Int32(i))!.pointee
            return ProofTask(index: i, id: String(cString: t.id), title: String(cString: t.title), detail: String(cString: t.detail),
                             expected: t.expect.map { String(cString: $0) })
        }
    }
}

/// The one place Harbor is set up, and where everything programs print arrives.
enum Harbor {
    static let sink = Sink()
    static let documents = FileManager.default.urls(for: .documentDirectory, in: .userDomainMask)[0]

    static let crashNote = documents.appendingPathComponent("harbor-crash.txt")
    /// What Harbor wrote down as it crashed last time, if it did.
    static let lastCrash: String? = {
        let text = try? String(contentsOf: crashNote, encoding: .utf8)
        try? FileManager.default.removeItem(at: crashNote)
        return text.flatMap { $0.isEmpty ? nil : $0 }
    }()

    static var header: String {
        let info = Bundle.main.infoDictionary
        var u = utsname()
        uname(&u)
        let model = withUnsafeBytes(of: &u.machine) { String(decoding: $0.prefix { $0 != 0 }, as: UTF8.self) }
        let p = ProcessInfo.processInfo
        return """
        App: \(info?["CFBundleShortVersionString"] ?? "?") (\(info?["CFBundleVersion"] ?? "?"))
        Device: \(model), iOS \(p.operatingSystemVersionString)
        Memory: \(p.physicalMemory / 1_048_576) MB, cores: \(p.activeProcessorCount)

        """
    }

    /// Returns what went wrong, if anything.
    static let problem: String? = {
        let files = FileManager.default
        let root = files.urls(for: .applicationSupportDirectory, in: .userDomainMask)[0].appendingPathComponent("root")
        for folder in ["data", "tmp"] {
            try? files.createDirectory(at: root.appendingPathComponent(folder), withIntermediateDirectories: true)
        }
        let system = Bundle.main.bundlePath + "/hos"
        _ = lastCrash              // read it before a new one can be started
        hb_set_crash_note(crashNote.path)
        hb_init(root.path, system, { user, number, text, length in
            guard let user, let text, length > 0 else { return }
            Unmanaged<Sink>.fromOpaque(user).takeUnretainedValue().write(Data(bytes: text, count: length), number)
        }, Unmanaged.passUnretained(sink).toOpaque())
        let frameworks = (Bundle.main.privateFrameworksPath ?? "") + "/%s.framework/%s"
        return hb_add_list(system + "/list.txt", frameworks) ? nil : "The OpenHarmony files are missing from this app."
    }()

    /// The kernel stand-in blocks while a program runs, so it gets a thread of its own rather than one of Swift's few.
    static func offMain<T: Sendable>(_ work: @escaping @Sendable () -> T) async -> T {
        await withCheckedContinuation { done in
            Thread.detachNewThread { done.resume(returning: work()) }
        }
    }
}

/// Runs the tasks in order and writes the report.
@MainActor
final class Runner: ObservableObject {
    @Published private(set) var tasks = ProofTask.all
    @Published private(set) var isRunning = false
    @Published private(set) var report: String?
    @Published private(set) var problem: String?

    private let sink = Harbor.sink
    private let reportFile: URL
    private let journal: URL        // what was happening, in case the app is closed in the middle of it

    var passed: Int { tasks.filter { $0.state == .passed }.count }

    init() {
        let files = FileManager.default
        reportFile = Harbor.documents.appendingPathComponent("harbor-report.txt")
        journal = Harbor.documents.appendingPathComponent("harbor-journal.txt")
        problem = Harbor.problem
        if let last = try? String(contentsOf: journal, encoding: .utf8), !last.isEmpty {
            problem = "Harbor closed during the last run. The report shows how far it got."
            report = Self.header() + "HARBOR CLOSED DURING THIS RUN\n\n" + last + (Harbor.lastCrash ?? "")
            try? files.removeItem(at: journal)
        } else {
            report = try? String(contentsOf: reportFile, encoding: .utf8)
        }
    }

    func runAll() {
        guard !isRunning else { return }
        isRunning = true
        problem = nil
        report = nil
        tasks = ProofTask.all
        sink.startJournal(journal)
        Task {
            let started = Date()
            sink.capture(true)
            for i in tasks.indices { await run(i) }
            sink.capture(false)
            let native = await Harbor.offMain { Self.nativePrimes() }
            let text = makeReport(seconds: Date().timeIntervalSince(started), native: native)
            try? text.write(to: reportFile, atomically: true, encoding: .utf8)
            sink.endJournal()
            report = text
            isRunning = false
        }
    }

    private func run(_ i: Int) async {
        let id = tasks[i].id, index = tasks[i].index
        tasks[i].state = .running
        sink.note("== \(id)\n")
        _ = sink.take()
        let began = Date()
        let (code, message) = await Harbor.offMain { Self.execute(index) }
        tasks[i].seconds = Date().timeIntervalSince(began)
        tasks[i].output = sink.take()
        if code == 0, tasks[i].expected.map(tasks[i].output.contains) ?? true {
            tasks[i].state = .passed
        } else if code == 0 {
            tasks[i].state = .failed("the answer was not the expected one")
        } else {
            let failed = tasks[i].output.split(separator: "\n").first { $0.contains("[FAILED]") }
                .map { $0.replacingOccurrences(of: "[FAILED]", with: "").trimmingCharacters(in: .whitespaces) }
            let reason = !message.isEmpty ? message : failed ?? "ended with code \(code)"
            tasks[i].state = .failed(reason)
        }
        sink.note("-> code \(code) \(message)\n")
    }

    // MARK: Off the main thread

    nonisolated private static func execute(_ index: Int) -> (Int32, String) {
        var error = [CChar](repeating: 0, count: 512)
        guard let task = hb_task_at(Int32(index)) else { return (-1, "no such task") }
        var copy = task.pointee
        let code = withUnsafePointer(to: &copy.argv) { tuple in
            tuple.withMemoryRebound(to: UnsafePointer<CChar>?.self, capacity: 8) { argv in
                var count = 0
                while count < 8, argv[count] != nil { count += 1 }
                return hb_run(argv[0], Int32(count), argv, 60_000, &error, 512)
            }
        }
        return (code, String(cString: error))
    }

    nonisolated private static func nativePrimes() -> Double {
        let start = DispatchTime.now().uptimeNanoseconds
        guard hb_native_primes(5_000_000) == 348_513 else { return 0 }
        return Double(DispatchTime.now().uptimeNanoseconds - start) / 1e6
    }

    // MARK: Report

    nonisolated private static func header() -> String {
        let info = Bundle.main.infoDictionary ?? [:]
        let version = info["CFBundleShortVersionString"] as? String ?? "?"
        let build = info["CFBundleVersion"] as? String ?? "?"
        var system = utsname()
        uname(&system)
        let model = withUnsafeBytes(of: &system.machine) { String(decoding: $0.prefix { $0 != 0 }, as: UTF8.self) }
        let os = ProcessInfo.processInfo.operatingSystemVersionString
        let memory = ProcessInfo.processInfo.physicalMemory / 1_048_576
        return """
        HARBOR REPORT
        App: \(version) (\(build))
        Device: \(model), iOS \(os)
        Memory: \(memory) MB, cores: \(ProcessInfo.processInfo.activeProcessorCount)
        Date: \(ISO8601DateFormatter().string(from: Date()))


        """
    }

    /// Programs print facts as "name=value".
    private func value(_ name: String) -> Double? {
        for task in tasks {
            for line in task.output.split(separator: "\n") {
                let parts = line.trimmingCharacters(in: .whitespaces).split(separator: "=")
                if parts.count == 2, parts[0] == name { return Double(parts[1]) }
            }
        }
        return nil
    }

    private func makeReport(seconds: Double, native: Double) -> String {
        var stats = hb_stats()
        hb_get_stats(&stats)
        var missing = [CChar](repeating: 0, count: 512)
        hb_missing_calls(&missing, missing.count)
        let missingText = String(cString: missing)

        var text = Self.header()
        text += "RESULT: \(passed) of \(tasks.count) tasks passed in \(String(format: "%.1f", seconds)) s\n\n"
        for task in tasks {
            switch task.state {
            case .passed: text += "PASS  \(task.title) (\(String(format: "%.2f", task.seconds)) s)\n"
            case .failed(let why): text += "FAIL  \(task.title): \(why)\n"
            default: text += "----  \(task.title): did not run\n"
            }
        }
        text += "\nSPEED\n"
        if let harmony = value("primes_ms"), harmony > 0, native > 0 {
            text += "OpenHarmony code \(String(format: "%.1f", harmony)) ms, same code as iOS app \(String(format: "%.1f", native)) ms\n"
        }
        if let v = value("start_ms") { text += "Starting a program: \(v) ms\n" }
        if let v = value("parallel_speedup") { text += "4 threads: \(v)x the speed of 1\n" }
        if let v = value("frames_per_second") { text += "Graphics: \(v) frames per second\n" }
        text += "\nKERNEL\n"
        text += "System calls: \(stats.syscalls), programs: \(stats.programs) (\(stats.peak_programs) at once), threads: \(stats.threads), files loaded: \(stats.libraries)\n"
        text += "Still running: \(stats.live_programs)\n"
        text += "Missing system calls: \(missingText.isEmpty ? "none" : missingText)\n"
        text += "\nDETAILS\n"
        for task in tasks { text += "== \(task.id)\n\(task.output)\n" }
        return text
    }
}

/// Collects what programs print, on whichever thread they print it.
final class Sink: @unchecked Sendable {
    private let lock = NSLock()
    private var pending = Data()
    private var file: FileHandle?
    private var url: URL?
    private var capturing = false
    private var terminal: (@Sendable (Data) -> Void)?
    private var boot: (@Sendable (Data) -> Void)?

    /// While tasks run, what programs print belongs to them; otherwise it goes to the terminal.
    func capture(_ on: Bool) { lock.withLock { capturing = on; pending = Data() } }
    func connect(_ terminal: @escaping @Sendable (Data) -> Void) { lock.withLock { self.terminal = terminal } }

    func connectBoot(_ boot: @escaping @Sendable (Data) -> Void) { lock.withLock { self.boot = boot } }

    func startJournal(_ url: URL) {
        lock.withLock {
            FileManager.default.createFile(atPath: url.path, contents: nil)
            file = try? FileHandle(forWritingTo: url)
            self.url = url
        }
    }

    func endJournal() {
        lock.withLock {
            try? file?.close()
            file = nil
            if let url { try? FileManager.default.removeItem(at: url) }
        }
    }

    func write(_ data: Data, _ number: Int32) {
        if number == HB_BOOT_LOG { return (lock.withLock { boot })?(data) ?? () }
        let show: (@Sendable (Data) -> Void)? = lock.withLock {
            guard capturing else { return terminal }
            if pending.count < 200_000 { pending.append(data) }
            try? file?.write(contentsOf: data)
            return nil
        }
        show?(data)
    }

    func note(_ text: String) { lock.withLock { try? file?.write(contentsOf: Data(text.utf8)) } }

    func take() -> String {
        lock.withLock {
            defer { pending = Data() }
            return String(decoding: pending, as: UTF8.self)
        }
    }
}
