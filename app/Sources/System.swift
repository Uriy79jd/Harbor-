import Foundation
import UIKit

/// OpenHarmony: getting it ready, starting it, stopping it, and what it says.
enum System {
    private static let documents = FileManager.default.urls(for: .documentDirectory, in: .userDomainMask)[0]
    private static let root = FileManager.default.urls(for: .applicationSupportDirectory, in: .userDomainMask)[0].appendingPathComponent("root")
    private static let crashNote = documents.appendingPathComponent("harbor-crash.txt")
    private static let marker = documents.appendingPathComponent("harbor-running")
    static let log = SystemLog(inside: root.appendingPathComponent("data/log/harbor/boot.txt"), copy: documents.appendingPathComponent("harbor-boot.txt"))
    static let output = Output()
    nonisolated(unsafe) private static var began = Date()

    static let header: String = {
        let info = Bundle.main.infoDictionary, p = ProcessInfo.processInfo
        return """
        App: \(info?["CFBundleShortVersionString"] ?? "?") (\(info?["CFBundleVersion"] ?? "?"))
        Device: \(Phone.identifier), iOS \(p.operatingSystemVersionString)
        Memory: \(p.physicalMemory / 1_048_576) MB, cores: \(p.activeProcessorCount)

        """
    }()

    /// What Harbor wrote down as it crashed last time, with the system's log up to there; nil if it did not crash.
    static let lastCrash: String? = {
        let files = FileManager.default
        let note = (try? String(contentsOf: crashNote, encoding: .utf8)) ?? ""
        try? files.removeItem(at: crashNote)
        try? files.removeItem(at: marker)
        guard !note.isEmpty else { return nil }
        let text = (try? String(contentsOf: documents.appendingPathComponent("harbor-boot.txt"), encoding: .utf8)) ?? ""
        return "HARBOR LOG\n" + header + "\nHARBOR CLOSED\n" + note + "\n" + text
    }()

    /// Returns what went wrong, if anything.
    private static let problem: String? = {
        let files = FileManager.default
        for folder in ["data/log/harbor", "tmp"] { try? files.createDirectory(at: root.appendingPathComponent(folder), withIntermediateDirectories: true) }
        let system = Bundle.main.bundlePath + "/hos"
        _ = lastCrash              // read it before a new one can be started
        hb_set_crash_note(crashNote.path)
        hb_init(root.path, system, { _, number, text, length in
            guard let text, length > 0 else { return }
            let data = Data(bytes: text, count: length)
            if number == HB_BOOT_LOG { System.log.write(data) } else { System.output.write(data) }
        }, nil)
        return hb_add_list(system + "/list.txt", (Bundle.main.privateFrameworksPath ?? "") + "/%s.framework/%s") ? nil : "The OpenHarmony files are missing from this app."
    }()

    static func prepare() -> String? { problem }

    static func start(failed: @escaping @MainActor (String) -> Void) {
        if let problem { MainActor.assumeIsolated { failed(problem) }; return }
        log.begin()
        began = Date()
        // Starting blocks, and programs need threads of their own, not one of Swift's few.
        Thread.detachNewThread {
            var error = [CChar](repeating: 0, count: 512)
            guard hb_boot(&error, 512) < 0 else { return }
            let why = String(cString: error)
            DispatchQueue.main.async { failed(why + "\n\n" + report()) }
        }
    }

    static func stop(then: @escaping @MainActor () -> Void) {
        Thread.detachNewThread {
            hb_shutdown()
            hb_wait(1, 5000)
            for _ in 0..<60 where hb_services() > 0 { usleep(50_000) }
            hb_gpu_reset()
            DispatchQueue.main.async { then() }
        }
    }

    /// Everything someone needs who wants to find out what is wrong.
    static func report() -> String {
        var missing = [CChar](repeating: 0, count: 1024)
        hb_missing_calls(&missing, 1024)
        var s = hb_stats()
        hb_get_stats(&s)
        let names = String(cString: missing), now = log.now
        return """
        HARBOR LOG
        \(header)Time: \(Int(Date().timeIntervalSince(began))) s
        Reached: \(now.stage.isEmpty ? "nothing" : now.stage)
        Boot scripts: \(now.scripts), services launched: \(now.launched), ended: \(now.ended), still running: \(hb_services())
        Frames drawn: \(hb_frames()), graphics: \(String(cString: hb_gpu_name()))
        System calls: \(s.syscalls), programs: \(s.programs), threads: \(s.threads)
        Missing calls: \(names.isEmpty ? "none" : names)

        \(log.text)
        """
    }
}

/// What OpenHarmony says while it runs, without the lines that repeat or say nothing. It is kept where its own programs can read it
/// (/data/log/harbor/boot.txt), and in a file that survives Harbor closing.
final class SystemLog: @unchecked Sendable {
    struct State { var stage = "", scripts = 0, launched = 0, ended = 0 }
    private let lock = NSLock(), files: [URL]
    private var state = State(), handles: [FileHandle] = [], seen: [String: Int] = [:], written = 0, rest = Data(), all = ""

    init(inside: URL, copy: URL) { files = [inside, copy] }

    var now: State { lock.withLock { state } }
    var text: String { lock.withLock { all } }

    func begin() {
        lock.withLock {
            (state, seen, written, rest, all) = (State(), [:], 0, Data(), "")
            handles.forEach { try? $0.close() }
            handles = files.compactMap { FileManager.default.createFile(atPath: $0.path, contents: nil); return try? FileHandle(forWritingTo: $0) }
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
                                "GetBacktrace fail", "Get stack range error", "failed get gid", "[LoopEvent][INFO]", "Failed to load GLES library"]

    private func line(_ text: String) {
        if let r = text.range(of: "boot job "), text.hasSuffix(" start.") { state.stage = String(text[r.upperBound...].dropLast(7)) }
        if let r = text.range(of: "cfg count ") { state.scripts = Int(text[r.upperBound...].prefix { $0.isNumber }) ?? 0 }
        if text.contains("ServiceStart started info") { state.launched += 1 }
        if text.hasPrefix("[harbor]"), text.contains(" ended with result ") || text.contains(" was ended by signal ") { state.ended += 1 }
        guard !Self.noise.contains(where: text.contains) else { return }
        // The same message with other numbers is still the same message.
        let kind = String(text.filter { !$0.isNumber }.prefix(160)), times = (seen[kind] ?? 0) + 1
        seen[kind] = times
        guard times <= 3, written < 150_000 else { return }
        let short = String(text.prefix(400)) + (times == 3 ? "   (more like this are left out)" : "") + "\n"
        written += short.utf8.count
        all += short
        handles.forEach { try? $0.write(contentsOf: Data(short.utf8)) }
    }
}

/// What programs print that Harbor itself starts.
final class Output: @unchecked Sendable {
    private let lock = NSLock()
    private var pending = Data()
    func write(_ d: Data) { lock.withLock { if pending.count < 400_000 { pending.append(d) } } }
    func take() -> String { lock.withLock { defer { pending = Data() }; return String(decoding: pending, as: UTF8.self) } }
}

/// The checks of runtime/harbor_tasks.c, for the build machine (--autorun). The report goes to a file.
enum Checks {
    static func run() {
        let to = FileManager.default.urls(for: .documentDirectory, in: .userDomainMask)[0].appendingPathComponent("harbor-report.txt")
        Thread.detachNewThread {
            var text = "", passed = 0
            if let problem = System.prepare() { try? problem.write(to: to, atomically: true, encoding: .utf8); return }
            let count = Int(hb_task_count())
            for i in 0..<count {
                guard var task = hb_task_at(Int32(i))?.pointee else { continue }
                _ = System.output.take()
                var error = [CChar](repeating: 0, count: 512)
                let code: Int32 = withUnsafePointer(to: &task.argv) { tuple in
                    tuple.withMemoryRebound(to: UnsafePointer<CChar>?.self, capacity: 8) { argv in
                        var n = 0
                        while n < 8, argv[n] != nil { n += 1 }
                        return hb_run(argv[0], Int32(n), argv, 60_000, &error, 512)
                    }
                }
                let out = System.output.take(), wanted = task.expect.map { String(cString: $0) }
                let ok = code == 0 && (wanted.map(out.contains) ?? true)
                passed += ok ? 1 : 0
                text += "\(ok ? "PASS" : "FAIL")  \(String(cString: task.title))\(ok ? "" : ": code \(code) \(String(cString: error))\n\(out)")\n"
            }
            try? "HARBOR REPORT\n\(System.header)RESULT: \(passed) of \(count) tasks passed\n\n\(text)".write(to: to, atomically: true, encoding: .utf8)
        }
    }
}
