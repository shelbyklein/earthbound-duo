import Foundation
import GameController
import Observation

/// Bridges physical MFi / PlayCase / Bluetooth controllers and hardware keyboards to `EBEngineBridge`.
@Observable
final class GamepadManager {
    private let bridge: EBEngineBridge
    private let onInputActivity: () -> Void

    var connectedControllerName: String? = nil
    var hasPhysicalController: Bool { connectedControllerName != nil }

    private var observers: [NSObjectProtocol] = []
    private var heldCount = Array(repeating: 0, count: 12)
    private var stickDirs = [false, false, false, false] // L, R, U, D
    private var dpadDirs = [false, false, false, false]
    private var ltDown = false
    private var rtDown = false
    private var scrollDir = 0

    init(bridge: EBEngineBridge, onInputActivity: @escaping () -> Void) {
        self.bridge = bridge
        self.onInputActivity = onInputActivity
        startObserving()
    }

    deinit {
        for token in observers {
            NotificationCenter.default.removeObserver(token)
        }
    }

    /// Ref-counted button press so D-pad, analog stick, touch pad, and keyboard can coexist cleanly.
    func setButton(_ button: EBButton, down: Bool) {
        let idx = button.rawValue
        guard idx >= 0 && idx < heldCount.count else { return }
        let was = heldCount[idx]
        heldCount[idx] = max(0, was + (down ? 1 : -1))
        if (was > 0) != (heldCount[idx] > 0) {
            bridge.setButton(button, pressed: heldCount[idx] > 0)
        }
        onInputActivity()
    }

    /// Pulses a button for ~5 frames (80 ms) so the 60 Hz SNES core always registers touch taps.
    func pulseButton(_ button: EBButton, durationMs: Int = 80) {
        setButton(button, down: true)
        DispatchQueue.main.asyncAfter(deadline: .now() + .milliseconds(durationMs)) { [weak self] in
            self?.setButton(button, down: false)
        }
    }

    func releaseAll() {
        for i in 0..<heldCount.count where heldCount[i] > 0 {
            heldCount[i] = 0
            if let b = EBButton(rawValue: i) {
                bridge.setButton(b, pressed: false)
            }
        }
        stickDirs = [false, false, false, false]
        dpadDirs = [false, false, false, false]
        ltDown = false
        rtDown = false
        scrollDir = 0
        bridge.releaseAllButtons()
    }

    private func startObserving() {
        let nc = NotificationCenter.default
        observers.append(
            nc.addObserver(forName: .GCControllerDidConnect, object: nil, queue: .main) { [weak self] note in
                guard let self, let controller = note.object as? GCController else { return }
                self.bind(controller: controller)
                self.refreshConnectedState()
            }
        )
        observers.append(
            nc.addObserver(forName: .GCControllerDidDisconnect, object: nil, queue: .main) { [weak self] _ in
                self?.releaseAll()
                self?.refreshConnectedState()
            }
        )
        observers.append(
            nc.addObserver(forName: .GCKeyboardDidConnect, object: nil, queue: .main) { [weak self] note in
                guard let self, let kb = note.object as? GCKeyboard else { return }
                self.bind(keyboard: kb)
            }
        )

        for controller in GCController.controllers() {
            bind(controller: controller)
        }
        if let kb = GCKeyboard.coalesced {
            bind(keyboard: kb)
        }
        refreshConnectedState()
    }

    private func refreshConnectedState() {
        let primary = GCController.controllers().first(where: { $0.extendedGamepad != nil || $0.microGamepad != nil })
        connectedControllerName = primary?.vendorName ?? (primary != nil ? "Controller" : nil)
    }

    private func bind(controller: GCController) {
        controller.handlerQueue = .main

        guard let pad = controller.extendedGamepad else { return }

        // Positional SNES mapping (matching EarthboundDS's AYN Thor layout):
        // Right = SNES A (confirm/talk), Bottom = SNES B (cancel/run),
        // Top = SNES X (map tab), Left = SNES Y (bicycle / talk in classic).
        pad.buttonB.pressedChangedHandler = { [weak self] _, _, pressed in
            self?.setButton(.A, down: pressed)
        }
        pad.buttonA.pressedChangedHandler = { [weak self] _, _, pressed in
            self?.setButton(.B, down: pressed)
        }
        pad.buttonY.pressedChangedHandler = { [weak self] _, _, pressed in
            self?.setButton(.X, down: pressed)
        }
        pad.buttonX.pressedChangedHandler = { [weak self] _, _, pressed in
            self?.setButton(.Y, down: pressed)
        }

        pad.leftShoulder.pressedChangedHandler = { [weak self] _, _, pressed in
            self?.setButton(.L, down: pressed)
        }
        pad.rightShoulder.pressedChangedHandler = { [weak self] _, _, pressed in
            self?.setButton(.R, down: pressed)
        }
        pad.buttonMenu.pressedChangedHandler = { [weak self] _, _, pressed in
            self?.setButton(.start, down: pressed)
        }
        pad.buttonOptions?.pressedChangedHandler = { [weak self] _, _, pressed in
            self?.setButton(.select, down: pressed)
        }

        pad.dpad.valueChangedHandler = { [weak self] _, x, y in
            guard let self else { return }
            self.updateDirection(&self.dpadDirs, x: x, y: y)
        }
        pad.leftThumbstick.valueChangedHandler = { [weak self] _, x, y in
            guard let self else { return }
            self.updateDirection(&self.stickDirs, x: x, y: y)
        }

        // L2 / R2 switch companion tabs.
        pad.leftTrigger.valueChangedHandler = { [weak self] _, value, pressed in
            guard let self else { return }
            let active = pressed || value > 0.5
            if active && !self.ltDown {
                self.bridge.sendUIAction(.prevTab)
                self.onInputActivity()
            }
            self.ltDown = active
        }
        pad.rightTrigger.valueChangedHandler = { [weak self] _, value, pressed in
            guard let self else { return }
            let active = pressed || value > 0.5
            if active && !self.rtDown {
                self.bridge.sendUIAction(.nextTab)
                self.onInputActivity()
            }
            self.rtDown = active
        }

        // L3 / R3 page within a companion tab (or zoom map).
        pad.leftThumbstickButton?.pressedChangedHandler = { [weak self] _, _, pressed in
            guard let self, pressed else { return }
            self.bridge.sendUIAction(.pageLeft)
            self.onInputActivity()
        }
        pad.rightThumbstickButton?.pressedChangedHandler = { [weak self] _, _, pressed in
            guard let self, pressed else { return }
            self.bridge.sendUIAction(.pageRight)
            self.onInputActivity()
        }

        // Right stick scrolls the companion screen.
        pad.rightThumbstick.valueChangedHandler = { [weak self] _, _, y in
            guard let self else { return }
            let dir = y > 0.6 ? -1 : y < -0.6 ? 1 : 0
            if dir != self.scrollDir {
                self.scrollDir = dir
                if dir != 0 {
                    self.bridge.sendUIAction(dir < 0 ? .scrollUp : .scrollDown)
                    self.onInputActivity()
                }
            }
        }
    }

    private func updateDirection(_ state: inout [Bool], x: Float, y: Float) {
        let next = [x < -0.45, x > 0.45, y > 0.45, y < -0.45]
        let buttons: [EBButton] = [.left, .right, .up, .down]
        for i in 0..<4 where state[i] != next[i] {
            state[i] = next[i]
            setButton(buttons[i], down: next[i])
        }
    }

    private func bind(keyboard: GCKeyboard) {
        keyboard.handlerQueue = .main
        keyboard.keyboardInput?.keyChangedHandler = { [weak self] _, _, keyCode, pressed in
            guard let self else { return }
            switch keyCode {
            case .upArrow: self.setButton(.up, down: pressed)
            case .downArrow: self.setButton(.down, down: pressed)
            case .leftArrow: self.setButton(.left, down: pressed)
            case .rightArrow: self.setButton(.right, down: pressed)
            case .keyZ: self.setButton(.B, down: pressed)
            case .keyX: self.setButton(.A, down: pressed)
            case .keyA: self.setButton(.Y, down: pressed)
            case .keyS: self.setButton(.X, down: pressed)
            case .keyQ: self.setButton(.L, down: pressed)
            case .keyW: self.setButton(.R, down: pressed)
            case .returnOrEnter: self.setButton(.start, down: pressed)
            case .rightShift, .spacebar: self.setButton(.select, down: pressed)
            case .tab:
                if pressed {
                    self.bridge.sendUIAction(.nextTab)
                    self.onInputActivity()
                }
            case .openBracket:
                if pressed {
                    self.bridge.sendUIAction(.prevTab)
                    self.onInputActivity()
                }
            case .closeBracket:
                if pressed {
                    self.bridge.sendUIAction(.nextTab)
                    self.onInputActivity()
                }
            default:
                break
            }
        }
    }
}
