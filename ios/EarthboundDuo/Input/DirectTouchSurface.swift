import SwiftUI
import UIKit

/// True touch-to-move layer placed directly over the top game screen — zero fake joystick!
///
/// - **On open field (`isFieldIdle == true`):**
///   - **Tap a spot on the ground/door/NPC:** Ness walks directly to that exact world position,
///     with a subtle golden destination ring tracked in world space until arrival.
///   - **Tap on/near Ness:** Immediate Talk / Check (`A`).
///   - **Touch & hold / glide finger:** Continuous follow-the-finger (*Phantom Hourglass* style —
///     Ness walks smoothly toward wherever your finger points; hold further out to run).
///   - **2-finger tap:** Opens the field menu onto the bottom touch screen.
/// - **In dialogue, title, file select, or cutscenes (`isFieldIdle == false`):**
///   - **Tap anywhere:** Confirm / Advance dialogue (`A`).
///   - **Swipe Up / Down / Left / Right:** Step cursor in title / file select / menus.
///   - **2-finger tap:** Back / Cancel (`B`).
struct DirectTouchSurface: UIViewRepresentable {
    let bridge: EBEngineBridge
    let isFieldIdle: Bool
    var isAutoRun: Bool = false
    var holdJoystickMode: Bool = false
    var gameAspect: CGFloat? = nil
    let walkTarget: CGPoint?   // normalized (0..1, 0..1) live world-tracked target beacon
    var onHoldButton: ((EBButton, Bool) -> Void)? = nil
    let onPulseButton: (EBButton) -> Void
    let onInputActivity: () -> Void

    func makeUIView(context: Context) -> TouchToMoveUIView {
        let v = TouchToMoveUIView()
        v.bridge = bridge
        v.isFieldIdle = isFieldIdle
        v.isAutoRun = isAutoRun
        v.holdJoystickMode = holdJoystickMode
        v.gameAspect = gameAspect
        v.walkTarget = walkTarget
        v.onHoldButton = onHoldButton
        v.onPulseButton = onPulseButton
        v.onInputActivity = onInputActivity
        return v
    }

    func updateUIView(_ uiView: TouchToMoveUIView, context: Context) {
        uiView.bridge = bridge
        uiView.isFieldIdle = isFieldIdle
        if uiView.isAutoRun != isAutoRun {
            uiView.isAutoRun = isAutoRun
            uiView.setNeedsDisplay()
        }
        if uiView.holdJoystickMode != holdJoystickMode {
            uiView.holdJoystickMode = holdJoystickMode
            if !holdJoystickMode {
                uiView.releaseHoldJoystick()
            }
        }
        uiView.gameAspect = gameAspect
        if uiView.walkTarget != walkTarget {
            uiView.walkTarget = walkTarget
            uiView.setNeedsDisplay()
        }
        uiView.onHoldButton = onHoldButton
        uiView.onPulseButton = onPulseButton
        uiView.onInputActivity = onInputActivity
    }

    final class TouchToMoveUIView: UIView {
        weak var bridge: EBEngineBridge?
        var isFieldIdle = false
        var isAutoRun = false
        var holdJoystickMode = false
        var gameAspect: CGFloat? = nil
        var walkTarget: CGPoint?
        var onHoldButton: ((EBButton, Bool) -> Void)?
        var onPulseButton: ((EBButton) -> Void)?
        var onInputActivity: (() -> Void)?

        private var activeTouches: Set<UITouch> = []
        private var primaryTouch: UITouch?
        private var startPoint: CGPoint = .zero
        private var swipeOrigin: CGPoint = .zero
        private var currentPoint: CGPoint = .zero
        private var touchStartTime: TimeInterval = 0
        private var maxMovement: CGFloat = 0
        private var peakTouchCount = 0
        private var isFollowingFinger = false
        private var didMenuSwipe = false
        private var startedOnField = false
        private var followTimer: DispatchWorkItem?

        // Touch-and-hold floating joystick state (used in closed landscape single-screen mode)
        private var isJoystickActive = false
        private var stickOrigin: CGPoint = .zero
        private var stickOffset: CGPoint = .zero
        private var activeStickDirs: Set<EBButton> = []
        private let stickWellRadius: CGFloat = 44
        private let stickMaxTravel: CGFloat = 36

        // Brief visual tap ripple
        private var rippleCenter: CGPoint?
        private var rippleColor: UIColor = UIColor(red: 0.96, green: 0.77, blue: 0.26, alpha: 0.75)
        private var rippleWorkItem: DispatchWorkItem?

        private let lightHaptic = UIImpactFeedbackGenerator(style: .light)
        private let menuStepDistance: CGFloat = 32

        override init(frame: CGRect) {
            super.init(frame: frame)
            backgroundColor = .clear
            isMultipleTouchEnabled = true
        }

        required init?(coder: NSCoder) { fatalError() }

        deinit {
            followTimer?.cancel()
            for b in activeStickDirs {
                onHoldButton?(b, false)
            }
        }

        func releaseHoldJoystick() {
            if !activeStickDirs.isEmpty {
                for b in activeStickDirs {
                    onHoldButton?(b, false)
                }
                activeStickDirs.removeAll()
            }
            if isJoystickActive {
                isJoystickActive = false
                stickOffset = .zero
                setNeedsDisplay()
            }
        }

        private func gameFrameRect() -> CGRect {
            guard let aspect = gameAspect, aspect > 0, bounds.width > 1, bounds.height > 1 else {
                return bounds
            }
            let viewAspect = bounds.width / bounds.height
            if viewAspect > aspect {
                let w = bounds.height * aspect
                return CGRect(x: (bounds.width - w) * 0.5, y: 0, width: w, height: bounds.height)
            } else {
                let h = bounds.width / aspect
                return CGRect(x: 0, y: (bounds.height - h) * 0.5, width: bounds.width, height: h)
            }
        }

        override func draw(_ rect: CGRect) {
            guard let ctx = UIGraphicsGetCurrentContext() else { return }

            // World-tracked destination ring while Ness is walking to a tapped spot
            if let wt = walkTarget, isFieldIdle, bounds.width > 1, bounds.height > 1 {
                let gf = gameFrameRect()
                let p = CGPoint(x: gf.minX + wt.x * gf.width, y: gf.minY + wt.y * gf.height)
                let outerR: CGFloat = 15
                let innerR: CGFloat = 4
                let gold = UIColor(red: 0.96, green: 0.77, blue: 0.26, alpha: 0.85)
                ctx.setFillColor(gold.withAlphaComponent(0.18).cgColor)
                ctx.fillEllipse(in: CGRect(x: p.x - outerR, y: p.y - outerR, width: outerR * 2, height: outerR * 2))
                ctx.setStrokeColor(gold.cgColor)
                ctx.setLineWidth(2.0)
                ctx.strokeEllipse(in: CGRect(x: p.x - outerR, y: p.y - outerR, width: outerR * 2, height: outerR * 2))
                ctx.setFillColor(gold.cgColor)
                ctx.fillEllipse(in: CGRect(x: p.x - innerR, y: p.y - innerR, width: innerR * 2, height: innerR * 2))
            }

            // Ghosted translucent floating joystick while holding/dragging anywhere in holdJoystickMode
            if isJoystickActive {
                let gold = UIColor(red: 0.96, green: 0.77, blue: 0.26, alpha: 1.0)
                let accent = isAutoRun && isFieldIdle
                let cx = stickOrigin.x
                let cy = stickOrigin.y
                let r = stickWellRadius
                let wellRect = CGRect(x: cx - r, y: cy - r, width: r * 2, height: r * 2)

                ctx.setFillColor(UIColor.black.withAlphaComponent(0.26).cgColor)
                ctx.fillEllipse(in: wellRect)
                let rimColor = accent ? gold.withAlphaComponent(0.75) : UIColor.white.withAlphaComponent(0.38)
                ctx.setStrokeColor(rimColor.cgColor)
                ctx.setLineWidth(accent ? 1.8 : 1.3)
                ctx.strokeEllipse(in: wellRect.insetBy(dx: 0.8, dy: 0.8))

                // Subtle cardinal ticks
                let tickOuter = r - 4
                let tickInner = r - 9
                ctx.setStrokeColor(UIColor.white.withAlphaComponent(0.24).cgColor)
                ctx.setLineWidth(1.2)
                for angle in [0.0, .pi * 0.5, .pi, .pi * 1.5] as [CGFloat] {
                    ctx.move(to: CGPoint(x: cx + cos(angle) * tickInner, y: cy + sin(angle) * tickInner))
                    ctx.addLine(to: CGPoint(x: cx + cos(angle) * tickOuter, y: cy + sin(angle) * tickOuter))
                }
                ctx.strokePath()

                // Translucent thumb cap
                let kx = cx + stickOffset.x * stickMaxTravel
                let ky = cy + stickOffset.y * stickMaxTravel
                let kr: CGFloat = 20
                let knobRect = CGRect(x: kx - kr, y: ky - kr, width: kr * 2, height: kr * 2)
                ctx.setFillColor((accent ? gold : UIColor.white).withAlphaComponent(0.24).cgColor)
                ctx.fillEllipse(in: knobRect)
                ctx.setStrokeColor((accent ? gold : UIColor.white).withAlphaComponent(0.72).cgColor)
                ctx.setLineWidth(1.6)
                ctx.strokeEllipse(in: knobRect.insetBy(dx: 0.8, dy: 0.8))
            }

            // Subtle target dot under finger while leading Ness (non-joystick follow mode)
            if isFollowingFinger && isFieldIdle {
                let r: CGFloat = 11
                let p = currentPoint
                let ring = CGRect(x: p.x - r, y: p.y - r, width: r * 2, height: r * 2)
                ctx.setFillColor(UIColor(red: 0.96, green: 0.77, blue: 0.26, alpha: 0.25).cgColor)
                ctx.fillEllipse(in: ring)
                ctx.setStrokeColor(UIColor(red: 0.96, green: 0.77, blue: 0.26, alpha: 0.8).cgColor)
                ctx.setLineWidth(1.6)
                ctx.strokeEllipse(in: ring)
            }

            // Brief tap feedback ripple
            if let rc = rippleCenter {
                let r: CGFloat = 20
                let ring = CGRect(x: rc.x - r, y: rc.y - r, width: r * 2, height: r * 2)
                ctx.setFillColor(rippleColor.withAlphaComponent(0.18).cgColor)
                ctx.fillEllipse(in: ring)
                ctx.setStrokeColor(rippleColor.cgColor)
                ctx.setLineWidth(1.8)
                ctx.strokeEllipse(in: ring)
            }
        }

        private func normalized(_ p: CGPoint) -> (CGFloat, CGFloat) {
            let gf = gameFrameRect()
            let nx = gf.width > 1 ? max(0, min(1, (p.x - gf.minX) / gf.width)) : 0.5
            let ny = gf.height > 1 ? max(0, min(1, (p.y - gf.minY) / gf.height)) : 0.5
            return (nx, ny)
        }

        private func showRipple(at point: CGPoint, gold: Bool = true) {
            rippleCenter = point
            rippleColor = gold
                ? UIColor(red: 0.96, green: 0.77, blue: 0.26, alpha: 0.8)
                : UIColor(red: 0.52, green: 0.74, blue: 1.0, alpha: 0.8)
            setNeedsDisplay()
            rippleWorkItem?.cancel()
            let item = DispatchWorkItem { [weak self] in
                self?.rippleCenter = nil
                self?.setNeedsDisplay()
            }
            rippleWorkItem = item
            DispatchQueue.main.asyncAfter(deadline: .now() + 0.16, execute: item)
        }

        private func beginFollowing(at p: CGPoint) {
            guard !isFollowingFinger, isFieldIdle else { return }
            isFollowingFinger = true
            currentPoint = p
            let (nx, ny) = normalized(p)
            bridge?.setFollowFingerNormX(nx, y: ny)
            onInputActivity?()
            setNeedsDisplay()
        }

        private func beginHoldJoystick(at origin: CGPoint, current: CGPoint) {
            guard !isJoystickActive else { return }
            bridge?.clearWalkTarget()
            isJoystickActive = true
            stickOrigin = origin
            stickOffset = .zero
            lightHaptic.impactOccurred(intensity: 0.28)
            updateHoldJoystick(to: current)
        }

        private func updateHoldJoystick(to p: CGPoint) {
            var dx = p.x - stickOrigin.x
            var dy = p.y - stickOrigin.y
            let travel = max(1, stickMaxTravel)
            var rawDist = hypot(dx, dy)

            // Gently drag (0, 0) origin along if thumb stretches past the rim so reversing is instant
            let followLimit = travel + 20
            if rawDist > followLimit {
                let pull = rawDist - followLimit
                stickOrigin.x = max(16, min(bounds.width - 16, stickOrigin.x + (dx / rawDist) * pull))
                stickOrigin.y = max(16, min(bounds.height - 16, stickOrigin.y + (dy / rawDist) * pull))
                dx = p.x - stickOrigin.x
                dy = p.y - stickOrigin.y
                rawDist = hypot(dx, dy)
            }

            let normDist = min(1.0, rawDist / travel)
            if rawDist > 0.1 {
                stickOffset = CGPoint(x: (dx / rawDist) * normDist, y: (dy / rawDist) * normDist)
            } else {
                stickOffset = .zero
            }

            var nextDirs: Set<EBButton> = []
            if normDist >= 0.20 {
                if isFieldIdle {
                    // Crisp 8-way analog movement on the open field
                    let angle = atan2(dy, dx)
                    if angle > -2.7489 && angle < -0.3927 { nextDirs.insert(.up) }
                    if angle > 0.3927 && angle < 2.7489 { nextDirs.insert(.down) }
                    if abs(angle) < 1.1781 { nextDirs.insert(.right) }
                    if abs(angle) > 1.9635 { nextDirs.insert(.left) }
                } else {
                    // Crisp 4-way cardinal navigation in battle & menus (prevents stray diagonal inputs)
                    if abs(dx) >= abs(dy) {
                        nextDirs.insert(dx >= 0 ? .right : .left)
                    } else {
                        nextDirs.insert(dy >= 0 ? .down : .up)
                    }
                }
            }

            let removed = activeStickDirs.subtracting(nextDirs)
            let added = nextDirs.subtracting(activeStickDirs)
            for b in removed { onHoldButton?(b, false) }
            for b in added { onHoldButton?(b, true) }
            if !added.isEmpty && activeStickDirs.isEmpty {
                lightHaptic.impactOccurred(intensity: 0.32)
            }
            activeStickDirs = nextDirs
            onInputActivity?()
            setNeedsDisplay()
        }

        private func handleNonFieldSwipe(to p: CGPoint) {
            let dx = p.x - swipeOrigin.x
            let dy = p.y - swipeOrigin.y
            if hypot(dx, dy) < menuStepDistance { return }
            let btn: EBButton = abs(dx) > abs(dy) ? (dx > 0 ? .right : .left) : (dy > 0 ? .down : .up)
            swipeOrigin = p
            didMenuSwipe = true
            lightHaptic.impactOccurred(intensity: 0.4)
            onPulseButton?(btn)
        }

        override func touchesBegan(_ touches: Set<UITouch>, with event: UIEvent?) {
            activeTouches.formUnion(touches)
            peakTouchCount = max(peakTouchCount, activeTouches.count)
            onInputActivity?()

            if activeTouches.count >= 2 {
                followTimer?.cancel()
                followTimer = nil
                if isFollowingFinger {
                    isFollowingFinger = false
                    bridge?.clearWalkTarget()
                }
                releaseHoldJoystick()
                setNeedsDisplay()
                return
            }

            if primaryTouch == nil, let t = touches.first {
                primaryTouch = t
                let p = t.location(in: self)
                startPoint = p
                swipeOrigin = p
                currentPoint = p
                touchStartTime = t.timestamp
                maxMovement = 0
                isFollowingFinger = false
                isJoystickActive = false
                didMenuSwipe = false
                startedOnField = isFieldIdle
                lightHaptic.prepare()

                followTimer?.cancel()
                if holdJoystickMode {
                    // Touch + hold anywhere (> 130 ms) pops the floating-origin joystick under your thumb
                    let item = DispatchWorkItem { [weak self] in
                        guard let self, self.primaryTouch != nil, self.activeTouches.count == 1 else { return }
                        self.beginHoldJoystick(at: self.startPoint, current: self.currentPoint)
                    }
                    followTimer = item
                    DispatchQueue.main.asyncAfter(deadline: .now() + 0.13, execute: item)
                } else if isFieldIdle {
                    // Standard dual-screen mode: hold > 160ms switches into follow-the-finger
                    let item = DispatchWorkItem { [weak self] in
                        guard let self, self.primaryTouch != nil, self.activeTouches.count == 1 else { return }
                        self.beginFollowing(at: self.currentPoint)
                    }
                    followTimer = item
                    DispatchQueue.main.asyncAfter(deadline: .now() + 0.16, execute: item)
                }
            }
        }

        override func touchesMoved(_ touches: Set<UITouch>, with event: UIEvent?) {
            guard activeTouches.count == 1,
                  let t = primaryTouch,
                  touches.contains(t) else { return }

            let p = t.location(in: self)
            currentPoint = p
            let dist = hypot(p.x - startPoint.x, p.y - startPoint.y)
            maxMovement = max(maxMovement, dist)

            if holdJoystickMode {
                if !isJoystickActive && dist >= 10 {
                    followTimer?.cancel()
                    followTimer = nil
                    beginHoldJoystick(at: startPoint, current: p)
                } else if isJoystickActive {
                    updateHoldJoystick(to: p)
                }
                return
            }

            if !startedOnField && isFieldIdle {
                startedOnField = true
            }

            if startedOnField && isFieldIdle {
                if !isFollowingFinger && dist > 12 {
                    followTimer?.cancel()
                    followTimer = nil
                    beginFollowing(at: p)
                } else if isFollowingFinger {
                    let (nx, ny) = normalized(p)
                    bridge?.setFollowFingerNormX(nx, y: ny)
                    onInputActivity?()
                    setNeedsDisplay()
                }
            } else {
                handleNonFieldSwipe(to: p)
            }
        }

        override func touchesEnded(_ touches: Set<UITouch>, with event: UIEvent?) {
            let lastPoint = touches.first?.location(in: self) ?? currentPoint
            let elapsed = (touches.first?.timestamp ?? CACurrentMediaTime()) - touchStartTime

            for t in touches {
                activeTouches.remove(t)
                if t == primaryTouch { primaryTouch = nil }
            }

            guard activeTouches.isEmpty else { return }

            followTimer?.cancel()
            followTimer = nil

            if isJoystickActive {
                releaseHoldJoystick()
                peakTouchCount = 0
                didMenuSwipe = false
                return
            }

            if isFollowingFinger {
                isFollowingFinger = false
                bridge?.clearWalkTarget()
                setNeedsDisplay()
                peakTouchCount = 0
                return
            }

            let wasQuickTap = !didMenuSwipe && maxMovement < 16 && elapsed < 0.35
            if wasQuickTap {
                if peakTouchCount >= 2 {
                    // Two-finger tap: open field menu on field, or Back/Cancel in menus & dialogue
                    bridge?.clearWalkTarget()
                    lightHaptic.impactOccurred(intensity: 0.65)
                    showRipple(at: lastPoint, gold: false)
                    onPulseButton?(isFieldIdle ? .start : .B)
                } else if isFieldIdle {
                    // Single tap on open field: walk straight to the tapped ground spot,
                    // or Talk/Check immediately if tapped right on Ness!
                    let (nx, ny) = normalized(lastPoint)
                    let walking = bridge?.setWalkTargetNormX(nx, y: ny) ?? false
                    lightHaptic.impactOccurred(intensity: walking ? 0.35 : 0.55)
                    showRipple(at: lastPoint, gold: true)
                    if !walking {
                        onPulseButton?(.A)
                    }
                } else {
                    // Single tap in dialogue / cutscene / title / file select: Confirm / Advance
                    lightHaptic.impactOccurred(intensity: 0.45)
                    showRipple(at: lastPoint, gold: true)
                    onPulseButton?(.A)
                }
            }

            peakTouchCount = 0
            didMenuSwipe = false
            setNeedsDisplay()
        }

        override func touchesCancelled(_ touches: Set<UITouch>, with event: UIEvent?) {
            activeTouches.subtract(touches)
            if let p = primaryTouch, touches.contains(p) { primaryTouch = nil }
            if activeTouches.isEmpty {
                followTimer?.cancel()
                followTimer = nil
                releaseHoldJoystick()
                if isFollowingFinger {
                    isFollowingFinger = false
                    bridge?.clearWalkTarget()
                }
                peakTouchCount = 0
                didMenuSwipe = false
                setNeedsDisplay()
            }
        }
    }
}
