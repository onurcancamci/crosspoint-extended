import Foundation
import Darwin

final class RunningProcess {
    private let process = Process()
    private let pipe = Pipe()
    private let outputHandler: (String) -> Void
    private let exitHandler: (Int32, Process.TerminationReason) -> Void
    private let exitSemaphore = DispatchSemaphore(value: 0)
    private let readQueue = DispatchQueue(label: "CrossPointSimulator.RunningProcess", qos: .userInitiated)

    init(
        executableURL: URL,
        arguments: [String],
        environment: [String: String],
        currentDirectoryURL: URL,
        outputHandler: @escaping (String) -> Void,
        exitHandler: @escaping (Int32, Process.TerminationReason) -> Void
    ) {
        self.outputHandler = outputHandler
        self.exitHandler = exitHandler
        process.executableURL = executableURL
        process.arguments = arguments
        process.environment = environment
        process.currentDirectoryURL = currentDirectoryURL
        process.standardInput = FileHandle.nullDevice
        process.standardOutput = pipe
        process.standardError = pipe
    }

    var isRunning: Bool {
        process.isRunning
    }

    func start() throws {
        try process.run()
        readQueue.async { [self] in
            readUntilEOF()
        }
    }

    /// Sends SIGTERM and escalates to SIGKILL if the child does not exit.
    func stop() {
        guard process.isRunning else { return }
        process.terminate()
        let pid = process.processIdentifier
        DispatchQueue.global(qos: .utility).asyncAfter(deadline: .now() + 2.0) { [weak self] in
            guard let self = self, self.process.isRunning else { return }
            kill(pid, SIGKILL)
        }
    }

    /// Terminates the child and waits until it has exited (escalating to SIGKILL).
    func stopAndWait(timeout: TimeInterval = 3.0) {
        let pid = process.processIdentifier
        if process.isRunning {
            process.terminate()
        }
        if exitSemaphore.wait(timeout: .now() + timeout) == .timedOut {
            if process.isRunning {
                kill(pid, SIGKILL)
            }
            _ = exitSemaphore.wait(timeout: .now() + 2.0)
        }
    }

    private func readUntilEOF() {
        let handle = pipe.fileHandleForReading
        let descriptor = handle.fileDescriptor
        let output = outputHandler
        let exit = exitHandler
        var buffer = [UInt8](repeating: 0, count: 4096)
        var pending = Data()

        func emit(_ text: String) {
            guard !text.isEmpty else { return }
            DispatchQueue.main.async {
                output(text)
            }
        }

        while true {
            let count = buffer.withUnsafeMutableBytes { bytes in
                Darwin.read(descriptor, bytes.baseAddress, bytes.count)
            }
            if count > 0 {
                pending.append(contentsOf: buffer[0..<count])
            } else if count == 0 {
                break
            } else if errno == EINTR {
                continue
            } else {
                break
            }

            var chunk = ""
            while let newlineIndex = pending.firstIndex(of: 0x0A) {
                var lineData = Data(pending[pending.startIndex..<newlineIndex])
                if let last = lineData.last, last == 0x0D {
                    lineData.removeLast()
                }
                pending.removeSubrange(pending.startIndex...newlineIndex)
                chunk.append(String(decoding: lineData, as: UTF8.self))
                chunk.append("\n")
            }
            if !chunk.isEmpty {
                emit(chunk)
            }
        }

        if !pending.isEmpty {
            if let last = pending.last, last == 0x0D {
                pending.removeLast()
            }
            emit(String(decoding: pending, as: UTF8.self))
        }

        handle.closeFile()
        process.waitUntilExit()
        let status = process.terminationStatus
        let reason = process.terminationReason
        exitSemaphore.signal()
        DispatchQueue.main.async {
            exit(status, reason)
        }
    }
}
