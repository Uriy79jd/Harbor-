import SwiftUI

/// A session with HarmonyOS's own shell, /system/bin/sh.
@MainActor
final class Terminal: ObservableObject {
    struct Entry: Identifiable {
        let id = UUID()
        let folder: String
        let command: String
        var output = ""
        var running = true
    }

    @Published private(set) var entries: [Entry] = []
    @Published private(set) var folder = "/data"
    @Published private(set) var isReady = false
    @Published private(set) var problem: String?

    private var pid: Int32 = -1
    private var input: FileHandle?
    private var buffer = Data()
    private static let start = UInt8(0o35), end = UInt8(0o36)
    private static let limit = 60_000       // characters kept for one command

    var isBusy: Bool { entries.last?.running ?? false }

    func open() {
        guard pid < 0 else { return }
        problem = Harbor.problem
        guard problem == nil else { return }
        Harbor.sink.connect { [weak self] data in Task { @MainActor in self?.receive(data) } }
        let pipe = Pipe()
        let reading = dup(pipe.fileHandleForReading.fileDescriptor)
        var error = [CChar](repeating: 0, count: 512)
        pid = "/system/bin/sh".withCString { sh in
            "-i".withCString { flag in
                let arguments: [UnsafePointer<CChar>?] = [sh, flag, nil]
                return arguments.withUnsafeBufferPointer { hb_start(sh, 2, $0.baseAddress, reading, &error, 512) }
            }
        }
        guard pid >= 0 else { problem = String(cString: error); return }
        input = pipe.fileHandleForWriting
        let shell = pid
        Task {
            _ = await Harbor.offMain { hb_wait(shell, 0) }
            ended()
        }
    }

    /// A command when the shell is waiting for one; otherwise a line for the program that is running.
    func send(_ line: String) {
        if isBusy {
            append(line + "\n")
        } else {
            guard !line.trimmingCharacters(in: .whitespaces).isEmpty else { return }
            if line.trimmingCharacters(in: .whitespaces) == "clear" { entries = []; return }
            entries.append(Entry(folder: folder, command: line))
            if entries.count > 100 { entries.removeFirst() }
        }
        try? input?.write(contentsOf: Data((line + "\n").utf8))
    }

    func stop() { hb_interrupt_children(pid) }

    private func ended() {
        if isBusy { entries[entries.count - 1].running = false }
        pid = -1
        input = nil
        buffer = Data()
        isReady = false
        folder = "/data"
        open()
    }

    /// The shell's prompt arrives between two marks: it says that the last command is done, and which folder we are in.
    private func receive(_ data: Data) {
        buffer.append(data)
        while let mark = buffer.firstIndex(of: Self.start) {
            append(String(decoding: buffer[buffer.startIndex..<mark], as: UTF8.self))
            guard let close = buffer[mark...].firstIndex(of: Self.end) else { buffer = Data(buffer[mark...]); return }
            var name = String(decoding: buffer[buffer.index(after: mark)..<close], as: UTF8.self)
            if name.hasSuffix("#") { name.removeLast() }
            folder = name
            buffer = Data(buffer[buffer.index(after: close)...])
            if isReady, isBusy { entries[entries.count - 1].running = false }
            isReady = true
        }
        append(String(decoding: buffer, as: UTF8.self))
        buffer = Data()
    }

    private func append(_ text: String) {
        guard isReady, isBusy, !text.isEmpty else { return }
        var output = entries[entries.count - 1].output + text
        if output.count > Self.limit { output = "…\n" + output.suffix(Self.limit * 3 / 4) }
        entries[entries.count - 1].output = output
    }
}

struct TerminalView: View {
    @EnvironmentObject private var terminal: Terminal
    @State private var line = ""
    @FocusState private var typing: Bool

    private let ideas = ["param get const.product.name", "uname -a", "ls -la /system/bin", "ps -A", "openssl version", "sqlite3 :memory: 'select sqlite_version()'"]
    private var stops: Bool { terminal.isBusy && line.isEmpty }

    var body: some View {
        AppPage("Terminal") {
            ScrollViewReader { proxy in
                PageScroll {
                    if terminal.entries.isEmpty { welcome }
                    ForEach(terminal.entries) { EntryView(entry: $0) }
                    Color.clear.frame(height: 1).id("end")
                }
                .scrollDismissesKeyboard(.interactively)
                .onChange(of: terminal.entries.last?.output) { _, _ in proxy.scrollTo("end") }
                .onChange(of: terminal.entries.count) { _, _ in proxy.scrollTo("end") }
            }
        } bar: {
            HStack(spacing: 10) {
                TextField(terminal.isBusy ? "Input for the program" : terminal.folder, text: $line)
                    .font(.system(.body, design: .monospaced))
                    .textInputAutocapitalization(.never)
                    .autocorrectionDisabled()
                    .submitLabel(.send)
                    .focused($typing)
                    .onSubmit(submit)
                    .padding(.horizontal, 18)
                    .frame(minHeight: 48)
                    .background(Color.card, in: Capsule())
                Button(action: stops ? terminal.stop : submit) {
                    Image(systemName: stops ? "stop.fill" : "arrow.up")
                        .font(.headline)
                        .frame(width: 48, height: 48)
                        .foregroundStyle(Color.onAccent)
                        .background(stops ? Color.warn : Color.accentInk, in: Circle())
                }
                .accessibilityLabel(stops ? "Stop" : "Run")
                .disabled(!terminal.isReady)
            }
        }
        .onAppear { terminal.open() }
    }

    private var welcome: some View {
        VStack(alignment: .leading, spacing: 12) {
            Text(terminal.problem ?? "This is OpenHarmony's own shell. Try one of these, or type a command.")
                .foregroundStyle(Color.quiet)
                .padding(.horizontal, 4)
            Card {
                ForEach(ideas, id: \.self) { idea in
                    if idea != ideas.first { Divider().overlay(Color.hairline) }
                    Button { terminal.send(idea) } label: {
                        Text(idea)
                            .font(.system(.callout, design: .monospaced))
                            .frame(maxWidth: .infinity, minHeight: 50, alignment: .leading)
                            .contentShape(Rectangle())
                    }
                    .buttonStyle(.plain)
                    .disabled(!terminal.isReady)
                }
            }
        }
    }

    private func submit() {
        terminal.send(line)
        line = ""
        typing = true
    }
}

private struct EntryView: View {
    let entry: Terminal.Entry

    var body: some View {
        VStack(alignment: .leading, spacing: 6) {
            Text(entry.folder).font(.caption).foregroundStyle(Color.quiet)
            HStack(alignment: .firstTextBaseline, spacing: 8) {
                Text(entry.command).font(.system(.callout, design: .monospaced).weight(.semibold)).textSelection(.enabled)
                if entry.running { ProgressView().controlSize(.small) }
            }
            if !entry.output.isEmpty {
                Text(entry.output.trimmingCharacters(in: .newlines))
                    .font(.system(.footnote, design: .monospaced))
                    .textSelection(.enabled)
                    .frame(maxWidth: .infinity, alignment: .leading)
            }
        }
        .padding(.horizontal, 4)
    }
}
