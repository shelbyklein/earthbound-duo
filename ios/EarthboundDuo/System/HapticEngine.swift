import CoreHaptics
import UIKit

/// Plays all 9 EarthboundDS haptic events using CoreHaptics (with UIImpactFeedbackGenerator fallback).
final class HapticEngine {
    private var engine: CHHapticEngine?
    private let supportsHaptics: Bool
    private let lightImpact = UIImpactFeedbackGenerator(style: .light)
    private let mediumImpact = UIImpactFeedbackGenerator(style: .medium)
    private let heavyImpact = UIImpactFeedbackGenerator(style: .heavy)

    init() {
        supportsHaptics = CHHapticEngine.capabilitiesForHardware().supportsHaptics
        if supportsHaptics {
            createEngine()
        }
    }

    private func createEngine() {
        do {
            let e = try CHHapticEngine()
            e.playsHapticsOnly = true
            e.resetHandler = { [weak self] in
                try? self?.engine?.start()
            }
            e.stoppedHandler = { _ in }
            try e.start()
            engine = e
        } catch {
            engine = nil
        }
    }

    func play(_ haptic: EBHaptic) {
        guard haptic != .none else { return }
        guard supportsHaptics, let engine else {
            playFallback(haptic)
            return
        }

        let events: [CHHapticEvent]
        switch haptic {
        case .none:
            return
        case .tick:
            events = [transient(time: 0, intensity: 0.4, sharpness: 0.8)]
        case .click:
            events = [transient(time: 0, intensity: 0.65, sharpness: 0.7)]
        case .win: // YOU WON!
            events = [
                transient(time: 0, intensity: 0.75, sharpness: 0.6),
                transient(time: 0.09, intensity: 0.95, sharpness: 0.8)
            ]
        case .hit: // Party member hit
            events = [transient(time: 0, intensity: 0.9, sharpness: 0.5)]
        case .encounter: // Battle swirl: rising swell
            events = [
                continuous(time: 0, duration: 0.06, intensity: 0.3, sharpness: 0.4),
                continuous(time: 0.10, duration: 0.12, intensity: 0.7, sharpness: 0.7)
            ]
        case .smash: // SMAAAASH!!
            events = [
                continuous(time: 0, duration: 0.07, intensity: 1.0, sharpness: 0.9),
                continuous(time: 0.12, duration: 0.11, intensity: 1.0, sharpness: 1.0)
            ]
        case .mortal: // Mortal damage
            events = [continuous(time: 0, duration: 0.18, intensity: 0.85, sharpness: 0.3)]
        case .levelUp: // Level up ascending 3-beat
            events = [
                continuous(time: 0, duration: 0.04, intensity: 0.35, sharpness: 0.5),
                continuous(time: 0.11, duration: 0.04, intensity: 0.6, sharpness: 0.7),
                continuous(time: 0.22, duration: 0.09, intensity: 0.95, sharpness: 0.9)
            ]
        case .defeat: // Party defeated decay
            events = [
                continuous(time: 0, duration: 0.15, intensity: 0.85, sharpness: 0.3),
                continuous(time: 0.15, duration: 0.15, intensity: 0.6, sharpness: 0.25),
                continuous(time: 0.30, duration: 0.15, intensity: 0.35, sharpness: 0.2),
                continuous(time: 0.45, duration: 0.15, intensity: 0.18, sharpness: 0.15)
            ]
        @unknown default:
            return
        }

        do {
            try engine.start()
            let pattern = try CHHapticPattern(events: events, parameters: [])
            let player = try engine.makePlayer(with: pattern)
            try player.start(atTime: CHHapticTimeImmediate)
        } catch {
            playFallback(haptic)
        }
    }

    private func transient(time: TimeInterval, intensity: Float, sharpness: Float) -> CHHapticEvent {
        CHHapticEvent(
            eventType: .hapticTransient,
            parameters: [
                CHHapticEventParameter(parameterID: .hapticIntensity, value: intensity),
                CHHapticEventParameter(parameterID: .hapticSharpness, value: sharpness)
            ],
            relativeTime: time
        )
    }

    private func continuous(time: TimeInterval, duration: TimeInterval, intensity: Float, sharpness: Float) -> CHHapticEvent {
        CHHapticEvent(
            eventType: .hapticContinuous,
            parameters: [
                CHHapticEventParameter(parameterID: .hapticIntensity, value: intensity),
                CHHapticEventParameter(parameterID: .hapticSharpness, value: sharpness)
            ],
            relativeTime: time,
            duration: duration
        )
    }

    private func playFallback(_ haptic: EBHaptic) {
        switch haptic {
        case .tick: lightImpact.impactOccurred()
        case .click, .win: mediumImpact.impactOccurred()
        default: heavyImpact.impactOccurred()
        }
    }
}
