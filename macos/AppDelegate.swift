import AppKit
import Foundation

final class AppDelegate: NSObject, NSApplicationDelegate {
    private let lastRepoDefaultsKey = "CrossPointSimulator.lastRepoPath"
    private let maxLogLines = 3000
    private let trimBatchLines = 200
    private let logFont = NSFont.monospacedSystemFont(ofSize: 12, weight: .regular)

    private var window: NSWindow!
    private var repoPathLabel: NSTextField!
    private var chooseRepoButton: NSButton!
    private var buildButton: NSButton!
    private var stopButton: NSButton!
    private var clearButton: NSButton!
    private var statusLabel: NSTextField!
    private var logTextView: NSTextView!

    private var repoRoot: URL?
    private var activeRunID = UUID()
    private var buildProcess: RunningProcess?
    private var simulatorProcess: RunningProcess?
    private var buildCancelled = false
    private var simulatorStopRequested = false
    private var terminationInProgress = false
    private var logLineCount = 0

    func applicationDidFinishLaunching(_ notification: Notification) {
        setupWindow()
        window.makeKeyAndOrderFront(nil)
        NSApp.activate(ignoringOtherApps: true)
        DispatchQueue.main.async { [weak self] in
            self?.resolveInitialRepo()
        }
    }

    func applicationShouldTerminateAfterLastWindowClosed(_ sender: NSApplication) -> Bool {
        true
    }

    func applicationShouldTerminate(_ sender: NSApplication) -> NSApplication.TerminateReply {
        let build = buildProcess
        let simulator = simulatorProcess
        if build == nil && simulator == nil {
            return .terminateNow
        }
        if terminationInProgress {
            return .terminateLater
        }
        terminationInProgress = true
        buildCancelled = true
        simulatorStopRequested = true
        stopButton.isEnabled = false
        DispatchQueue.global(qos: .userInitiated).async {
            build?.stopAndWait()
            simulator?.stopAndWait()
            DispatchQueue.main.async {
                sender.reply(toApplicationShouldTerminate: true)
            }
        }
        return .terminateLater
    }

    private func setupWindow() {
        let window = NSWindow(
            contentRect: NSRect(x: 0, y: 0, width: 960, height: 680),
            styleMask: [.titled, .closable, .miniaturizable, .resizable],
            backing: .buffered,
            defer: false
        )
        window.title = "CrossPoint Simulator"
        window.minSize = NSSize(width: 720, height: 480)
        window.center()
        self.window = window

        let content = NSView()
        window.contentView = content

        let repoCaption = NSTextField(labelWithString: "Repository:")
        repoCaption.font = NSFont.systemFont(ofSize: 13, weight: .semibold)
        repoCaption.setContentHuggingPriority(.required, for: .horizontal)
        repoCaption.setContentCompressionResistancePriority(.required, for: .horizontal)

        let repoPathLabel = NSTextField(labelWithString: "No repository selected")
        repoPathLabel.lineBreakMode = .byTruncatingMiddle
        repoPathLabel.usesSingleLineMode = true
        repoPathLabel.isSelectable = true
        repoPathLabel.setContentHuggingPriority(.defaultLow, for: .horizontal)
        repoPathLabel.setContentCompressionResistancePriority(.defaultLow, for: .horizontal)
        self.repoPathLabel = repoPathLabel

        let chooseButton = NSButton(
            title: "Choose Repo…",
            target: self,
            action: #selector(chooseRepoPressed)
        )
        chooseButton.bezelStyle = .rounded
        chooseButton.setContentHuggingPriority(.required, for: .horizontal)
        self.chooseRepoButton = chooseButton

        let repoRow = NSStackView(views: [repoCaption, repoPathLabel, chooseButton])
        repoRow.orientation = .horizontal
        repoRow.alignment = .centerY
        repoRow.spacing = 8
        repoRow.translatesAutoresizingMaskIntoConstraints = false

        let buildButton = NSButton(
            title: "Build & Run",
            target: self,
            action: #selector(buildAndRunPressed)
        )
        buildButton.bezelStyle = .rounded
        buildButton.isEnabled = false
        self.buildButton = buildButton

        let stopButton = NSButton(
            title: "Stop",
            target: self,
            action: #selector(stopPressed)
        )
        stopButton.bezelStyle = .rounded
        stopButton.isEnabled = false
        self.stopButton = stopButton

        let clearButton = NSButton(
            title: "Clear Log",
            target: self,
            action: #selector(clearLogPressed)
        )
        clearButton.bezelStyle = .rounded
        self.clearButton = clearButton

        let statusLabel = NSTextField(labelWithString: "Ready")
        statusLabel.lineBreakMode = .byTruncatingTail
        statusLabel.usesSingleLineMode = true
        statusLabel.setContentHuggingPriority(.defaultLow, for: .horizontal)
        statusLabel.setContentCompressionResistancePriority(.defaultLow, for: .horizontal)
        self.statusLabel = statusLabel

        let controlsRow = NSStackView(views: [buildButton, stopButton, clearButton, statusLabel])
        controlsRow.orientation = .horizontal
        controlsRow.alignment = .centerY
        controlsRow.spacing = 8
        controlsRow.translatesAutoresizingMaskIntoConstraints = false

        let scrollView = NSScrollView()
        scrollView.translatesAutoresizingMaskIntoConstraints = false
        scrollView.hasVerticalScroller = true
        scrollView.hasHorizontalScroller = false
        scrollView.autohidesScrollers = true
        scrollView.borderType = .bezelBorder

        let textView = NSTextView(frame: NSRect(x: 0, y: 0, width: 800, height: 500))
        textView.isEditable = false
        textView.isSelectable = true
        textView.isRichText = false
        textView.usesFontPanel = false
        textView.font = logFont
        textView.textColor = NSColor.textColor
        textView.backgroundColor = NSColor.textBackgroundColor
        textView.drawsBackground = true
        textView.isVerticallyResizable = true
        textView.isHorizontallyResizable = false
        textView.autoresizingMask = [.width]
        textView.minSize = NSSize(width: 0, height: 0)
        textView.maxSize = NSSize(width: CGFloat.greatestFiniteMagnitude, height: CGFloat.greatestFiniteMagnitude)
        textView.textContainerInset = NSSize(width: 6, height: 6)
        textView.textContainer?.widthTracksTextView = true
        textView.textContainer?.containerSize = NSSize(width: 800, height: CGFloat.greatestFiniteMagnitude)
        textView.isAutomaticQuoteSubstitutionEnabled = false
        textView.isAutomaticDashSubstitutionEnabled = false
        textView.isAutomaticTextReplacementEnabled = false
        textView.isAutomaticSpellingCorrectionEnabled = false
        textView.isContinuousSpellCheckingEnabled = false
        textView.isGrammarCheckingEnabled = false
        textView.isAutomaticLinkDetectionEnabled = false
        textView.isAutomaticDataDetectionEnabled = false
        textView.layoutManager?.allowsNonContiguousLayout = true
        self.logTextView = textView

        scrollView.documentView = textView

        content.addSubview(repoRow)
        content.addSubview(controlsRow)
        content.addSubview(scrollView)

        NSLayoutConstraint.activate([
            repoRow.topAnchor.constraint(equalTo: content.topAnchor, constant: 16),
            repoRow.leadingAnchor.constraint(equalTo: content.leadingAnchor, constant: 16),
            repoRow.trailingAnchor.constraint(equalTo: content.trailingAnchor, constant: -16),
            controlsRow.topAnchor.constraint(equalTo: repoRow.bottomAnchor, constant: 8),
            controlsRow.leadingAnchor.constraint(equalTo: content.leadingAnchor, constant: 16),
            controlsRow.trailingAnchor.constraint(equalTo: content.trailingAnchor, constant: -16),
            scrollView.topAnchor.constraint(equalTo: controlsRow.bottomAnchor, constant: 10),
            scrollView.leadingAnchor.constraint(equalTo: content.leadingAnchor, constant: 16),
            scrollView.trailingAnchor.constraint(equalTo: content.trailingAnchor, constant: -16),
            scrollView.bottomAnchor.constraint(equalTo: content.bottomAnchor, constant: -16),
            scrollView.heightAnchor.constraint(greaterThanOrEqualToConstant: 200),
        ])
    }

    // MARK: - Repository resolution

    private func isValidRepo(_ path: String) -> Bool {
        let expanded = (path as NSString).expandingTildeInPath
        let url = URL(fileURLWithPath: expanded).standardizedFileURL
        var isDirectory: ObjCBool = false
        guard
            FileManager.default.fileExists(atPath: url.path, isDirectory: &isDirectory),
            isDirectory.boolValue
        else {
            return false
        }
        return FileManager.default.fileExists(
            atPath: url.appendingPathComponent("platformio.sim.ini").path
        )
    }

    private func normalizedRepoURL(_ path: String) -> URL? {
        let expanded = (path as NSString).expandingTildeInPath
        let url = URL(fileURLWithPath: expanded).standardizedFileURL
        return isValidRepo(url.path) ? url : nil
    }

    private func resolveInitialRepo() {
        let env = ProcessInfo.processInfo.environment
        if let raw = env["CROSSPOINT_ROOT"], !raw.isEmpty {
            if let url = normalizedRepoURL(raw) {
                setRepo(url, persist: false)
                return
            }
            appendLog(
                "Warning: CROSSPOINT_ROOT=\(raw) is not a CrossPoint repository "
                    + "(platformio.sim.ini not found); ignoring.\n"
            )
        }

        if let saved = UserDefaults.standard.string(forKey: lastRepoDefaultsKey), !saved.isEmpty {
            if let url = normalizedRepoURL(saved) {
                setRepo(url, persist: false)
                return
            }
            appendLog(
                "Warning: saved repository \(saved) is no longer valid "
                    + "(platformio.sim.ini not found); ignoring.\n"
            )
            UserDefaults.standard.removeObject(forKey: lastRepoDefaultsKey)
        }

        if let url = findRepoFromBundle() {
            setRepo(url, persist: false)
            return
        }

        promptForRepo(initial: true)
    }

    private func findRepoFromBundle() -> URL? {
        var starts = [Bundle.main.bundleURL.standardizedFileURL]
        if let executable = Bundle.main.executableURL {
            starts.append(executable.standardizedFileURL.deletingLastPathComponent())
        }
        for start in starts {
            var current = start
            while true {
                if let repo = normalizedRepoURL(current.path) {
                    return repo
                }
                let parent = current.deletingLastPathComponent()
                if parent.path == current.path || parent.path.isEmpty {
                    break
                }
                current = parent
            }
        }
        return nil
    }

    private func setRepo(_ url: URL, persist: Bool) {
        repoRoot = url
        repoPathLabel.stringValue = url.path
        repoPathLabel.toolTip = url.path
        if persist {
            UserDefaults.standard.set(url.path, forKey: lastRepoDefaultsKey)
        }
        appendLog("Repository: \(url.path)\n")
        if buildProcess == nil && simulatorProcess == nil {
            statusLabel.stringValue = "Ready"
            buildButton.isEnabled = true
            chooseRepoButton.isEnabled = true
            stopButton.isEnabled = false
        }
    }

    private func promptForRepo(initial: Bool) {
        let panel = NSOpenPanel()
        panel.canChooseDirectories = true
        panel.canChooseFiles = false
        panel.allowsMultipleSelection = false
        panel.canCreateDirectories = false
        panel.prompt = "Choose"
        panel.message = "Select the CrossPoint repository folder containing platformio.sim.ini"
        panel.directoryURL = repoRoot ?? URL(fileURLWithPath: NSHomeDirectory())

        guard panel.runModal() == .OK, let url = panel.url else {
            if repoRoot == nil {
                statusLabel.stringValue = "No repository selected"
                appendLog(
                    "No repository selected. Click Choose Repo… to select a CrossPoint "
                        + "checkout containing platformio.sim.ini.\n"
                )
            }
            return
        }

        let path = url.standardizedFileURL.path
        guard let validURL = normalizedRepoURL(path) else {
            let message = "\(path) is not a CrossPoint repository (platformio.sim.ini was not found)."
            appendLog("Error: \(message)\n")
            statusLabel.stringValue = "Invalid repository"
            let alert = NSAlert()
            alert.messageText = "Invalid repository"
            alert.informativeText = message
            alert.alertStyle = .warning
            alert.addButton(withTitle: "OK")
            alert.runModal()
            return
        }

        setRepo(validURL, persist: true)
    }

    // MARK: - Process discovery and environment

    private func envPathWithHomebrew(_ original: String) -> String {
        let homebrew = ["/opt/homebrew/bin", "/usr/local/bin"]
        let fallback = ["/usr/bin", "/bin", "/usr/sbin", "/sbin"]
        let base = original.isEmpty ? fallback.joined(separator: ":") : original
        let existing = base
            .split(separator: ":")
            .map(String.init)
            .filter { !$0.isEmpty && !homebrew.contains($0) }
        return (homebrew + existing).joined(separator: ":")
    }

    private func processPath() -> String {
        let env = ProcessInfo.processInfo.environment
        return envPathWithHomebrew(env["PATH"] ?? "/usr/bin:/bin:/usr/sbin:/sbin")
    }

    private func isExecutableFile(_ path: String) -> Bool {
        var isDirectory: ObjCBool = false
        guard FileManager.default.fileExists(atPath: path, isDirectory: &isDirectory),
            !isDirectory.boolValue
        else {
            return false
        }
        return FileManager.default.isExecutableFile(atPath: path)
    }

    private func findExecutableOnPath(_ name: String, path: String) -> URL? {
        for entry in path.split(separator: ":") {
            let directory = String(entry).trimmingCharacters(in: .whitespacesAndNewlines)
            if directory.isEmpty { continue }
            let candidate = (directory as NSString).appendingPathComponent(name)
            if isExecutableFile(candidate) {
                return URL(fileURLWithPath: candidate)
            }
        }
        return nil
    }

    private func resolvePio(for root: URL) -> URL? {
        let env = ProcessInfo.processInfo.environment
        let searchPath = processPath()

        if let raw = env["CROSSPOINT_PIO"], !raw.isEmpty {
            let expanded = (raw as NSString).expandingTildeInPath
            if expanded.contains("/") {
                let url = URL(fileURLWithPath: expanded, relativeTo: root).standardizedFileURL
                if isExecutableFile(url.path) {
                    return url
                }
            } else if let found = findExecutableOnPath(expanded, path: searchPath) {
                return found
            }
        }

        let candidates = [
            root.appendingPathComponent(".venv/bin/pio").path,
            "/opt/homebrew/bin/pio",
            "/usr/local/bin/pio",
        ]
        for candidate in candidates where isExecutableFile(candidate) {
            return URL(fileURLWithPath: candidate)
        }

        return findExecutableOnPath("pio", path: searchPath)
    }

    private func childEnvironment() -> [String: String] {
        var env = ProcessInfo.processInfo.environment
        let basePath = env["PATH"] ?? "/usr/bin:/bin:/usr/sbin:/sbin"
        env["PATH"] = envPathWithHomebrew(basePath)
        if env["PYTHONUNBUFFERED"] == nil {
            env["PYTHONUNBUFFERED"] = "1"
        }
        return env
    }

    private func simulatorEnvironment() -> [String: String] {
        var env = childEnvironment()
        if env["CROSSPOINT_SIM_SCREEN_TEXT"] == nil {
            env["CROSSPOINT_SIM_SCREEN_TEXT"] = "1"
        }
        return env
    }

    // MARK: - Build and run

    @objc private func buildAndRunPressed() {
        guard buildProcess == nil, simulatorProcess == nil else { return }
        guard let root = repoRoot else {
            appendLog(
                "Error: no repository selected. Click Choose Repo… to select a CrossPoint "
                    + "checkout containing platformio.sim.ini.\n"
            )
            statusLabel.stringValue = "No repository selected"
            return
        }
        guard let pio = resolvePio(for: root) else {
            let message =
                "pio was not found. Checked CROSSPOINT_PIO, \(root.path)/.venv/bin/pio, "
                + "/opt/homebrew/bin/pio, /usr/local/bin/pio and PATH. Install PlatformIO/pioarduino "
                + "(see docs/contributing/getting-started.md) or set CROSSPOINT_PIO."
            appendLog("Error: \(message)\n")
            statusLabel.stringValue = "Error: pio not found"
            return
        }

        let runID = UUID()
        activeRunID = runID
        buildCancelled = false
        simulatorStopRequested = false
        buildButton.isEnabled = false
        chooseRepoButton.isEnabled = false
        stopButton.isEnabled = true
        statusLabel.stringValue = "Building simulator_x4_pro…"
        appendLog("\n$ \(pio.path) run -e simulator_x4_pro\n")
        appendLog("Working directory: \(root.path)\n")

        let process = RunningProcess(
            executableURL: pio,
            arguments: ["run", "-e", "simulator_x4_pro"],
            environment: childEnvironment(),
            currentDirectoryURL: root,
            outputHandler: { [weak self] text in
                self?.appendLog(text)
            },
            exitHandler: { [weak self] status, reason in
                self?.buildDidExit(runID: runID, status: status, reason: reason)
            }
        )
        buildProcess = process

        do {
            try process.start()
        } catch {
            buildProcess = nil
            appendLog("Error: failed to launch pio at \(pio.path): \(error.localizedDescription)\n")
            statusLabel.stringValue = "Error: could not start build"
            restoreIdleControls()
        }
    }

    private func buildDidExit(runID: UUID, status: Int32, reason: Process.TerminationReason) {
        guard activeRunID == runID, buildProcess != nil else { return }
        buildProcess = nil
        let cancelled = buildCancelled
        buildCancelled = false

        if cancelled {
            appendLog("Build cancelled.\n")
            statusLabel.stringValue = "Build cancelled"
            restoreIdleControls()
            return
        }

        if reason == .uncaughtSignal || status != 0 {
            let detail = reason == .uncaughtSignal ? "signal \(status)" : "exit code \(status)"
            appendLog("Error: build failed (\(detail)).\n")
            statusLabel.stringValue = "Build failed (\(detail))"
            restoreIdleControls()
            return
        }

        appendLog("Build succeeded.\n")
        guard let root = repoRoot else {
            appendLog("Error: no repository selected after build.\n")
            statusLabel.stringValue = "Error: no repository selected"
            restoreIdleControls()
            return
        }

        let programURL = root.appendingPathComponent(".pio/build/simulator_x4_pro/program")
        guard isExecutableFile(programURL.path) else {
            let message = "simulator binary is missing or not executable at \(programURL.path)."
            appendLog("Error: \(message)\n")
            statusLabel.stringValue = "Error: simulator binary missing"
            restoreIdleControls()
            return
        }

        launchSimulator(programURL: programURL, root: root, runID: runID)
    }

    private func launchSimulator(programURL: URL, root: URL, runID: UUID) {
        let env = simulatorEnvironment()
        let screenText = env["CROSSPOINT_SIM_SCREEN_TEXT"] ?? "1"
        statusLabel.stringValue = "Starting simulator…"
        appendLog("\n$ \(programURL.path)\n")
        appendLog(
            "Working directory: \(root.path) (CROSSPOINT_SIM_SCREEN_TEXT=\(screenText))\n"
        )

        let process = RunningProcess(
            executableURL: programURL,
            arguments: [],
            environment: env,
            currentDirectoryURL: root,
            outputHandler: { [weak self] text in
                self?.appendLog(text)
            },
            exitHandler: { [weak self] status, reason in
                self?.simulatorDidExit(runID: runID, status: status, reason: reason)
            }
        )
        simulatorProcess = process

        do {
            try process.start()
        } catch {
            simulatorProcess = nil
            appendLog(
                "Error: failed to launch simulator at \(programURL.path): "
                    + "\(error.localizedDescription)\n"
            )
            statusLabel.stringValue = "Error: simulator failed to launch"
            restoreIdleControls()
            return
        }

        buildButton.isEnabled = false
        chooseRepoButton.isEnabled = false
        stopButton.isEnabled = true
        statusLabel.stringValue = "Simulator running"
    }

    private func simulatorDidExit(runID: UUID, status: Int32, reason: Process.TerminationReason) {
        guard activeRunID == runID, simulatorProcess != nil else { return }
        simulatorProcess = nil
        let stopped = simulatorStopRequested
        simulatorStopRequested = false

        let detail: String
        if reason == .uncaughtSignal {
            detail = stopped ? "stopped (signal \(status))" : "terminated by signal \(status)"
        } else {
            detail = stopped ? "stopped (exit code \(status))" : "exited with code \(status)"
        }
        let message = "Simulator \(detail)."
        appendLog("\(message)\n")
        statusLabel.stringValue = message
        restoreIdleControls()
    }

    @objc private func stopPressed() {
        if let build = buildProcess {
            buildCancelled = true
            if build.isRunning {
                build.stop()
            }
            stopButton.isEnabled = false
            statusLabel.stringValue = "Cancelling build…"
            appendLog("Stop requested: cancelling build…\n")
            return
        }

        if let simulator = simulatorProcess {
            if simulator.isRunning {
                simulatorStopRequested = true
                simulator.stop()
                stopButton.isEnabled = false
                statusLabel.stringValue = "Stopping simulator…"
                appendLog("Stop requested: terminating simulator…\n")
            }
        }
    }

    private func restoreIdleControls() {
        buildButton.isEnabled = (repoRoot != nil)
        chooseRepoButton.isEnabled = true
        stopButton.isEnabled = false
    }

    @objc private func chooseRepoPressed() {
        guard buildProcess == nil, simulatorProcess == nil else { return }
        promptForRepo(initial: false)
    }

    // MARK: - Log pane

    @objc private func clearLogPressed() {
        logTextView.string = ""
        logLineCount = 0
    }

    private func appendLog(_ text: String) {
        guard !text.isEmpty, let storage = logTextView.textStorage else { return }
        let attributed = NSAttributedString(
            string: text,
            attributes: [
                .font: logFont,
                .foregroundColor: NSColor.textColor,
            ]
        )
        storage.beginEditing()
        storage.append(attributed)
        logLineCount += text.utf8.reduce(0) { $0 + ($1 == 0x0A ? 1 : 0) }
        trimLog(storage: storage)
        storage.endEditing()
        let endRange = NSRange(location: storage.length, length: 0)
        logTextView.scrollRangeToVisible(endRange)
    }

    private func trimLog(storage: NSTextStorage) {
        guard logLineCount > maxLogLines else { return }
        let target = max(0, maxLogLines - trimBatchLines)
        var remaining = logLineCount - target
        let nsString = storage.string as NSString
        var location = 0
        var removedLines = 0

        while remaining > 0 && location < nsString.length {
            let lineRange = nsString.lineRange(for: NSRange(location: location, length: 0))
            if lineRange.length == 0 { break }
            location = NSMaxRange(lineRange)
            removedLines += 1
            remaining -= 1
        }

        if location > 0 {
            storage.deleteCharacters(in: NSRange(location: 0, length: location))
            logLineCount -= removedLines
        }
    }
}
