import SwiftUI
import UIKit

/// Transparent direct-touch layer placed over the top game screen for 100% touch play (zero fake buttons).
///
/// Gestures:
/// - **On open field (`isFieldIdle == true`):**
///   - Touch & drag anywhere: invisible floating 8-way thumb stick (ephemeral ring shown only while dragging).
///     Pulling past the sprint radius automatically holds Run (`B`) for smooth skipping-speed travel.
///   - Quick 1-finger tap: Talk / Check (`A`).
///   - Quick 2-finger tap: Open field menu (`Start`) straight onto the bottom touch companion.
/// - **In dialogue, title, file select, or cutscenes (`isFieldIdle == false`):**
///   - Tap anywhere: Confirm / Advance dialogue (`A`).
///   - Swipe Up / Down / Left / Right: Step cursor in menus or file select.
///   - 2-finger tap: Back / Cancel (`B`).
struct DirectTouchSurface: UIViewRepresentable {
    let isFieldIdle: Bool
    let onHoldButton: (EBButton, Bool) -> Void
    let onPulseButton: (EBButton) -> Void

    func makeUIView(context: Context) -> DirectTouchUIView {
        let v = DirectTouchUIView()
        v.isFieldIdle = isFieldIdle
        v.onHoldButton = onHoldButton
        v.onPulseButton = onPulseButton
        return v
    }

    func updateUIView(_ uiView: DirectTouchUIView, context: Context) {
        uiView.isFieldIdle = isFieldIdle
        uiView.onHoldButton = onHoldButton
        uiView.onPulseButton = onPulseButton
    }

    final class DirectTouchUIView: UIView {
        var isFieldIdle: Bool = false {
            didSet {
                // If we leave the open field while sprinting (e.g. an enemy encounter or door cutscene starts),
                // release the sprint B hold immediately so it doesn't accidentally cancel a prompt.
                if !isFieldIdle && isSprinting {
                    isSprinting = false
                    onHoldButton?(.B, false)
                    setNeedsDisplay()
                }
            }
        }
        var onHoldButton: ((EBButton, Bool) -> Void)?
        var onPulseButton: ((EBButton) -> Void)?

        private var activeTouches: Set<UITouch> = []
        private var primaryTouch: UITouch?
        private var stickOrigin: CGPoint = .zero
        private var currentPoint: CGPoint = .zero
        private var touchStartTime: TimeInterval = 0
        private var maxMovement: CGFloat = 0
        private var isDragging = false
        private var startedOnField = false
        private var peakTouchCount = 0

        private var activeDirs: Set<EBButton> = []
        private var isSprinting = false

        // Brief visual tap ripple
        private var rippleCenter: CGPoint?
        private var rippleColor: UIColor = UIColor(red: 0.96, green: 0.77, blue: 0.26, alpha: 0.65)
        private var rippleWorkItem: DispatchWorkItem?

        private let lightHaptic = UIImpactFeedbackGenerator(style: .light)
        private let softHaptic = UIImpactFeedbackGenerator(style: .soft)

        private let deadzone: CGFloat = 13
        private let sprintRadius: CGFloat = 56
        private let followRadius: CGFloat = 86
        private let menuStepDistance: CGFloat = 34

        override init(frame: CGRect) {
            super.init(frame: frame)
            backgroundColor = .clear
            isMultipleTouchEnabled = true
        }

        required init?(coder: NSCoder) { fatalError() }

        override func draw(_ rect: CGRect) {
            guard let ctx = UIGraphicsGetCurrentContext() else { return }

            if let rc = rippleCenter {
                let r: CGFloat = 22
                let ring = CGRect(x: rc.x - r, y: rc.y - r, width: r * 2, height: r * 2)
                ctx.setFillColor(rippleColor.withAlphaComponent(0.18).cgColor)
                ctx.fillEllipse(in: ring)
                ctx.setStrokeColor(rippleColor.cgColor)
                ctx.setLineWidth(1.8)
                ctx.strokeEllipse(in: ring)
            }

            // Ephemeral floating stick ring — ONLY visible while actively dragging on the field
            guard isDragging, startedOnField else { return }

            let outerR: CGFloat = 44
            let outerRect = CGRect(x: stickOrigin.x - outerR, y: stickOrigin.y - outerR,
                                   width: outerR * 2, height: outerR * 2)
            let accent = isSprinting
                ? UIColor(red: 0.96, green: 0.77, blue: 0.26, alpha: 0.72)
                : UIColor(white: 1.0, alpha: 0.32)

            ctx.setFillColor(UIColor(white: 0.0, alpha: 0.16).cgColor)
            ctx.fillEllipse(in: outerRect)
            ctx.setStrokeColor(accent.cgColor)
            ctx.setLineWidth(isSprinting ? 2.0 : 1.3)
            ctx.strokeEllipse(in: outerRect)

            // Thumb puck clamped inside outer ring
            let dx = currentPoint.x - stickOrigin.x
            let dy = currentPoint.y - stickOrigin.y
            let dist = hypot(dx, dy)
            let clamped = min(dist, outerR - 6)
            let px = dist > 0.1 ? stickOrigin.x + (dx / dist) * clamped : stickOrigin.x
            let py = dist > 0.1 ? stickOrigin.y + (dy / dist) * clamped : stickOrigin.y
            let puckR: CGFloat = 14
            let puckRect = CGRect(x: px - puckR, y: py - puckR, width: puckR * 2, height: puckR * 2)

            ctx.setFillColor(accent.withAlphaComponent(isSprinting ? 0.85 : 0.45).cgColor)
            ctx.fillEllipse(in: puckRect)
        }

        private func showRipple(at point: CGPoint, gold: Bool = true) {
            rippleCenter = point
            rippleColor = gold
                ? UIColor(red: 0.96, green: 0.77, blue: 0.26, alpha: 0.75)
                : UIColor(red: 0.52, green: 0.74, blue: 1.0, alpha: 0.75)
            setNeedsDisplay()
            rippleWorkItem?.cancel()
            let item = DispatchWorkItem { [weak self] in
                self?.rippleCenter = nil
                self?.setNeedsDisplay()
            }
            rippleWorkItem = item
            DispatchQueue.main.asyncAfter(deadline: .now() + 0.16, execute: item)
        }

        private func releaseFieldMovement() {
            if !activeDirs.isEmpty {
                for b in activeDirs { onHoldButton?(b, false) }
                activeDirs.removeAll()
            }
            if isSprinting {
                isSprinting = false
                onHoldButton?(.B, false)
            }
        }

        private func updateFieldStick(to point: CGPoint) {
            currentPoint = point
            let dx = point.x - stickOrigin.x
            let dy = point.y - stickOrigin.y
            let dist = hypot(dx, dy)

            // Gently drag anchor along if thumb drifts far, so reversing direction is always instant
            if dist > followRadius {
                let pull = dist - followRadius
                stickOrigin.x += (dx / dist) * pull
                stickOrigin.y += (dy / dist) * pull
            }

            var nextDirs: Set<EBButton> = []
            if dist > deadzone {
                let angle = atan2(dy, dx)
                if angle > -2.7489 && angle < -0.3927 { nextDirs.insert(.up) }
                if angle > 0.3927 && angle < 2.7489 { nextDirs.insert(.down) }
                if abs(angle) < 1.1781 { nextDirs.insert(.right) }
                if abs(angle) > 1.9635 { nextDirs.insert(.left) }
            }

            let added = nextDirs.subtracting(activeDirs)
            let removed = activeDirs.subtracting(nextDirs)
            for b in removed { onHoldButton?(b, false) }
            for b in added { onHoldButton?(b, true) }
            activeDirs = nextDirs

            let wantSprint = isFieldIdle && dist >= sprintRadius && !nextDirs.isEmpty
            if wantSprint != isSprinting {
                isSprinting = wantSprint
                onHoldButton?(.B, wantSprint)
                if wantSprint { softHaptic.impactOccurred(intensity: 0.5) }
            }

            setNeedsDisplay()
        }

        private func handleNonFieldSwipe(to point: CGPoint) {
            let dx = point.x - stickOrigin.x
            let dy = point.y - stickOrigin.y
            if hypot(dx, dy) < menuStepDistance { return }

            let button: EBButton
            if abs(dx) > abs(dy) {
                button = dx > 0 ? .right : .left
            } else {
                button = dy > 0 ? .down : .up
            }
            stickOrigin = point
            lightHaptic.impactOccurred(intensity: 0.4)
            onPulseButton?(button)
        }

        override func touchesBegan(_ touches: Set<UITouch>, with event: UIEvent?) {
            activeTouches.formUnion(touches)
            peakTouchCount = max(peakTouchCount, activeTouches.count)

            if activeTouches.count >= 2 {
                // Multi-touch gesture (e.g. 2-finger tap) cancels single-finger walk
                releaseFieldMovement()
                isDragging = false
                setNeedsDisplay()
                return
            }

            if primaryTouch == nil, let t = touches.first {
                primaryTouch = t
                let p = t.location(in: self)
                stickOrigin = p
                currentPoint = p
                touchStartTime = t.timestamp
                maxMovement = 0
                isDragging = false
                startedOnField = isFieldIdle
                lightHaptic.prepare()
            }
        }

        override func touchesMoved(_ touches: Set<UITouch>, with event: UIEvent?) {
            guard activeTouches.count == 1,
                  let t = primaryTouch,
                  touches.contains(t) else { return }

            let p = t.location(in: self)
            let dist = hypot(p.x - stickOrigin.x, p.y - stickOrigin.y)
            maxMovement = max(maxMovement, dist)

            if !startedOnField && isFieldIdle {
                startedOnField = true
            }

            if startedOnField {
                if !isDragging && dist > deadzone {
                    isDragging = true
                }
                if isDragging {
                    updateFieldStick(to: p)
                }
            } else {
                if dist >= menuStepDistance {
                    isDragging = true
                    handleNonFieldSwipe(to: p)
                }
            }
        }

        override func touchesEnded(_ touches: Set<UITouch>, with event: UIEvent?) {
            let lastPoint = touches.first?.location(in: self) ?? currentPoint
            let elapsed = (touches.first?.timestamp ?? CACurrentMediaTime()) - touchStartTime

            for t in touches {
                activeTouches.remove(t)
                if t == primaryTouch {
                    primaryTouch = nil
                }
            }

            releaseFieldMovement()

            if activeTouches.isEmpty {
                let wasQuickTap = !isDragging && maxMovement < 16 && elapsed < 0.35
                if wasQuickTap {
                    if peakTouchCount >= 2 {
                        // Two-finger tap: open Menu on field, or Back/Cancel in menus & dialogue
                        lightHaptic.impactOccurred(intensity: 0.65)
                        showRipple(at: lastPoint, gold: false)
                        onPulseButton?(isFieldIdle ? .start : .B)
                    } else {
                        // Single tap: Talk / Check on field, or Confirm / Advance dialogue everywhere else
                        lightHaptic.impactOccurred(intensity: 0.45)
                        showRipple(at: lastPoint, gold: true)
                        onPulseButton?(.A)
                    }
                }
                isDragging = false
                peakTouchCount = 0
                setNeedsDisplay()
            }
        }

        override func touchesCancelled(_ touches: Set<UITouch>, with event: UIEvent?) {
            activeTouches.subtract(touches)
            if let p = primaryTouch, touches.contains(p) {
                primaryTouch = nil
            }
            releaseFieldMovement()
            if activeTouches.isEmpty {
                isDragging = false
                peakTouchCount = 0
                setNeedsDisplay()
            }
        }
    }
}
