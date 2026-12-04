import Foundation
import Observation
import QuartzCore
import SwiftUI
import UIKit

enum ControlMode: String, CaseIterable, Identifiable {
    case hybrid         // Touch-to-move on top + reserved bottom-1/3 deck with bottom-left D-pad & right actions
    case touchScreen    // Pure 100% touch: touch-to-move on top + action deck (no D-pad)
    case touchPad       // Classic flanking D-pad + A/B/X/Y
    case controllerOnly // Physical gamepad only (no on-screen controls)

    var id: String { rawValue }

    var label: String {
        switch self {
        case .hybrid: return "Hybrid"
        case .touchScreen: return "Touch"
        case .touchPad: return "Pad"
        case .controllerOnly: return "Controller"
        }
    }
}

/// Coordinates the EarthboundDS engine lifecycle, 60 Hz display link pacing, audio, controls,
/// OLED idle care, ROM/save file management, and RetroAchievements login.
@Observable
final class EmulatorSession {
    let bridge = EBEngineBridge()
    let hinge = HingeObserver()
    let haptics = HapticEngine()
    let audio: AudioPlayer
    let gamepad: GamepadManager
    let retroAchievements: RetroAchievementsClient

    var isRunning = false
    var isPaused = false
    var romError: String? = nil
    var topWidth: Int = 400
    var topHeight: Int = 224
    var bottomScreenKind: EBBottomScreenKind = .companion
    var isFieldIdle = false
    var isAutoRun = false
    var isFastForward = false
    var walkTarget: CGPoint? = nil

    /// Saved input preference — defaults to Hybrid (touch-to-move + bottom-left D-pad + RPG actions).
    var controlMode: ControlMode {
        didSet {
            UserDefaults.standard.set(controlMode.rawValue, forKey: "EarthboundControlModeV2")
            gamepad.releaseAll()
        }
    }

    /// When true, places the companion menu on top and the EarthBound game screen on the bottom (right above touch controls).
    var swapScreens: Bool {
        didSet {
            UserDefaults.standard.set(swapScreens, forKey: "EarthboundSwapScreens")
        }
    }

    /// True when the classic flanking SNES D-pad / A-B-X-Y overlay should be shown.
    var showTouchPad: Bool {
        controlMode == .touchPad && !gamepad.hasPhysicalController
    }

    /// True when the top game screen accepts direct touch-to-move / tap-to-talk gestures.
    var directTouchEnabled: Bool {
        controlMode == .hybrid || controlMode == .touchScreen
    }

    // Modal triggers driven by the engine or quick menu.
    var presentRomPicker = false
    var presentSaveImporter = false
    var presentRALogin = false
    var presentQuickMenu = false
    var statusBanner: String? = nil

    private var displayLink: CADisplayLink?
    private var lastInputTime = CACurrentMediaTime()
    private var idleDimmed = false
    private var idleSleepAllowed = false
    private var bannerTask: Task<Void, Never>?

    private var documentsDir: URL {
        FileManager.default.urls(for: .documentDirectory, in: .userDomainMask)[0]
    }
    private var savesDir: URL {
        documentsDir.appendingPathComponent("Saves", isDirectory: true)
    }
    private var storedRomURL: URL {
        documentsDir.appendingPathComponent("EarthBound.sfc")
    }

    init() {
        if let raw = UserDefaults.standard.string(forKey: "EarthboundControlModeV2"),
           let saved = ControlMode(rawValue: raw) {
            self.controlMode = saved
        } else {
            self.controlMode = .hybrid
        }
        self.swapScreens = UserDefaults.standard.bool(forKey: "EarthboundSwapScreens")
        self.audio = AudioPlayer(bridge: bridge)
        self.retroAchievements = RetroAchievementsClient(bridge: bridge)
        // Temporary closure replaced right after init via self reference.
        var activityHook: () -> Void = {}
        self.gamepad = GamepadManager(bridge: bridge, onInputActivity: { activityHook() })
        activityHook = { [weak self] in self?.noteInputActivity() }

        ensureDirectories()
        attemptAutoStart()
    }

    deinit {
        stopDisplayLink()
        audio.stop()
        bridge.stop()
    }

    var topAspectRatio: CGFloat {
        CGFloat(max(1, topWidth)) / CGFloat(max(1, topHeight))
    }

    var bottomAspectRatio: CGFloat {
        CGFloat(max(1, bridge.bottomWidth)) / CGFloat(max(1, bridge.bottomHeight))
    }

    func ensureDirectories() {
        try? FileManager.default.createDirectory(at: savesDir, withIntermediateDirectories: true)
    }

    private func attemptAutoStart() {
        // Optional dev/simulator launch argument: -EarthboundDuoRom /abs/path/to/rom.sfc
        if let argPath = UserDefaults.standard.string(forKey: "EarthboundDuoRom"),
           FileManager.default.fileExists(atPath: argPath) {
            if startWithROM(at: URL(fileURLWithPath: argPath)) {
                return
            }
        }

        if FileManager.default.fileExists(atPath: storedRomURL.path) {
            if !startWithROM(at: storedRomURL) {
                try? FileManager.default.removeItem(at: storedRomURL)
                romError = "The stored ROM file is not an unmodified EarthBound (USA) ROM."
            }
            return
        }

        // Also check if the user copied a .sfc / .smc ROM into the app's Files folder.
        if let items = try? FileManager.default.contentsOfDirectory(at: documentsDir, includingPropertiesForKeys: nil) {
            if let candidate = items.first(where: {
                let ext = $0.pathExtension.lowercased()
                return ext == "sfc" || ext == "smc"
            }) {
                if startWithROM(at: candidate) {
                    return
                }
            }
        }
    }

    @discardableResult
    func importAndStartROM(from pickedURL: URL) -> Bool {
        let accessed = pickedURL.startAccessingSecurityScopedResource()
        defer { if accessed { pickedURL.stopAccessingSecurityScopedResource() } }

        ensureDirectories()
        do {
            let data = try Data(contentsOf: pickedURL)
            if isRunning {
                stopEmulation()
            }
            try data.write(to: storedRomURL, options: .atomic)
        } catch {
            romError = "Could not read that file (\(error.localizedDescription))."
            return false
        }

        if !startWithROM(at: storedRomURL) {
            try? FileManager.default.removeItem(at: storedRomURL)
            romError = "That file is not the EarthBound (USA) ROM this app needs. It must be the original, unmodified US release (3 MB .sfc or .smc — not Mother 2, a PAL copy, or a ROM hack)."
            return false
        }
        romError = nil
        return true
    }

    @discardableResult
    private func startWithROM(at url: URL) -> Bool {
        ensureDirectories()
        let ok = bridge.start(withROMPath: url.path, saveDirectory: savesDir.path)
        guard ok else { return false }

        #if DEBUG
        bridge.setDebugTools(true)
        #endif

        topWidth = bridge.topWidth
        topHeight = bridge.topHeight
        bottomScreenKind = bridge.currentBottomScreen
        if let fontData = bridge.copyROMFontData() {
            EBPixelFont.shared.load(from: fontData)
        }
        isRunning = true
        isPaused = false
        romError = nil
        noteInputActivity()
        UIApplication.shared.isIdleTimerDisabled = true
        audio.start()
        startDisplayLink()
        return true
    }

    func stopEmulation() {
        stopDisplayLink()
        gamepad.releaseAll()
        audio.stop()
        bridge.stop()
        isRunning = false
        isPaused = false
        UIApplication.shared.isIdleTimerDisabled = false
    }

    func handleScenePhase(_ phase: ScenePhase) {
        guard isRunning else { return }
        switch phase {
        case .active:
            setPaused(false)
            noteInputActivity()
        case .inactive, .background:
            setPaused(true)
        @unknown default:
            break
        }
    }

    func setPaused(_ paused: Bool) {
        guard isRunning, isPaused != paused else { return }
        isPaused = paused
        if paused {
            gamepad.releaseAll()
            audio.pause()
            bridge.setPaused(true)
            UIApplication.shared.isIdleTimerDisabled = false
        } else {
            bridge.setPaused(false)
            audio.resume()
            UIApplication.shared.isIdleTimerDisabled = !idleSleepAllowed
        }
    }

    func importBatterySave(from pickedURL: URL) {
        let accessed = pickedURL.startAccessingSecurityScopedResource()
        defer { if accessed { pickedURL.stopAccessingSecurityScopedResource() } }

        let data: Data?
        if let raw = try? Data(contentsOf: pickedURL), raw.count <= 65_536 {
            data = raw
        } else {
            data = nil
        }
        let code = bridge.importSave(data)
        switch code {
        case 0: showBanner("Save imported — restarted at file select.")
        case 1: showBanner("That file isn't a valid EarthBound (USA) save.")
        case 2: showBanner("Could not write the imported save.")
        default: showBanner("Could not read that save file.")
        }
    }

    func loginRetroAchievements(username: String, password: String) {
        let trimmed = username.trimmingCharacters(in: .whitespacesAndNewlines)
        guard !trimmed.isEmpty, !password.isEmpty else { return }
        bridge.loginRetroAchievementsUser(trimmed, password: password)
        showBanner("Signing in to RetroAchievements…")
    }

    func toggleFastForward() {
        bridge.toggleFastForward()
        isFastForward = bridge.isFastForward
        noteInputActivity()
    }

    func noteInputActivity() {
        lastInputTime = CACurrentMediaTime()
        if idleDimmed || idleSleepAllowed {
            idleDimmed = false
            idleSleepAllowed = false
            bridge.setBottomDimmed(false)
            if isRunning && !isPaused {
                UIApplication.shared.isIdleTimerDisabled = true
            }
        }
    }

    func showBanner(_ text: String) {
        statusBanner = text
        bannerTask?.cancel()
        bannerTask = Task { @MainActor in
            try? await Task.sleep(for: .seconds(3.0))
            if !Task.isCancelled {
                statusBanner = nil
            }
        }
    }

    // MARK: - 60 Hz Display Link

    private func startDisplayLink() {
        stopDisplayLink()
        let link = CADisplayLink(target: DisplayLinkProxy(self), selector: #selector(DisplayLinkProxy.tick(_:)))
        link.preferredFrameRateRange = CAFrameRateRange(minimum: 60, maximum: 60, preferred: 60)
        link.add(to: .main, forMode: .common)
        displayLink = link
    }

    private func stopDisplayLink() {
        displayLink?.invalidate()
        displayLink = nil
    }

    fileprivate func onDisplayLink(_ link: CADisplayLink) {
        guard isRunning else { return }
        let nanos = Int64(link.timestamp * 1_000_000_000.0)
        bridge.vsync(withTimestampNanos: nanos)

        let h = bridge.takeHaptic()
        if h != .none {
            haptics.play(h)
        }

        retroAchievements.pump()

        if bridge.takeImportRequest() {
            presentSaveImporter = true
        }
        if bridge.takeLoginRequest() {
            presentRALogin = true
        }

        if bridge.topWidth != topWidth || bridge.topHeight != topHeight {
            topWidth = bridge.topWidth
            topHeight = bridge.topHeight
        }
        let kind = bridge.currentBottomScreen
        if kind != bottomScreenKind {
            bottomScreenKind = kind
        }
        let idle = bridge.isFieldIdle
        if idle != isFieldIdle {
            isFieldIdle = idle
        }
        let run = bridge.isAutoRun
        if run != isAutoRun {
            isAutoRun = run
        }
        let ff = bridge.isFastForward
        if ff != isFastForward {
            isFastForward = ff
        }
        let nextTarget: CGPoint? = bridge.hasWalkTarget
            ? CGPoint(x: bridge.walkTargetNormX, y: bridge.walkTargetNormY)
            : nil
        if nextTarget != walkTarget {
            walkTarget = nextTarget
        }

        updateIdleCare()
    }

    private func updateIdleCare() {
        guard !isPaused else { return }
        let idleSeconds = Int(CACurrentMediaTime() - lastInputTime)
        let still = bridge.stillSeconds >= 60
        let shouldDim = (idleSeconds >= 5 * 60 && still) || idleSeconds >= 10 * 60
        let shouldSleep = (idleSeconds >= 15 * 60 && still) || idleSeconds >= 30 * 60
        if shouldDim != idleDimmed {
            idleDimmed = shouldDim
            bridge.setBottomDimmed(shouldDim)
        }
        if shouldSleep != idleSleepAllowed {
            idleSleepAllowed = shouldSleep
            UIApplication.shared.isIdleTimerDisabled = !shouldSleep
        }
    }

    private final class DisplayLinkProxy: NSObject {
        weak var owner: EmulatorSession?
        init(_ owner: EmulatorSession) { self.owner = owner }
        @objc func tick(_ link: CADisplayLink) { owner?.onDisplayLink(link) }
    }
}
