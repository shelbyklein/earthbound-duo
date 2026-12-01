import SwiftUI
import UIKit

/// Subtle bottom-left thumb glide zone overlaid on the bottom companion screen while exploring.
/// - Dragging inside the zone steers Ness 8-way (pulling further out sprints) without reaching up.
/// - Quick taps (< 10 pt drag) pass straight through to the bottom companion screen underneath so
///   no companion button or tab is ever blocked!
struct BottomLeftMoveZone: UIViewRepresentable {
    let onHoldButton: (EBButton, Bool) -> Void
    let onPassthroughTap: (CGPoint) -> Void   // point in this view's local bounds

    func makeUIView(context: Context) -> GlideZoneUIView {
        let v = GlideZoneUIView()
        v.onHoldButton = onHoldButton
        v.onPassthroughTap = onPassthroughTap
        return v
    }

    func updateUIView(_ uiView: GlideZoneUIView, context: Context) {
        uiView.onHoldButton = onHoldButton
        uiView.onPassthroughTap = onPassthroughTap
    }

    final class GlideZoneUIView: UIView {
        var onHoldButton: ((EBButton, Bool) -> Void)?
        var onPassthroughTap: ((CGPoint) -> Void)?

        private var activeTouch: UITouch?
        private var startPoint: CGPoint = .zero
        private var currentPoint: CGPoint = .zero
        private var maxDist: CGFloat = 0
        private var isDragging = false
        private var activeDirs: Set<EBButton> = []
        private var isSprinting = false
        private let haptics = UIImpactFeedbackGenerator(style: .light)

        private let deadzone: CGFloat = 10
        private let sprintRadius: CGFloat = 42

        override init(frame: CGRect) {
            super.init(frame: frame)
            backgroundColor = .clear
            isMultipleTouchEnabled = false
        }

        required init?(coder: NSCoder) { fatalError() }

        override func draw(_ rect: CGRect) {
            guard let ctx = UIGraphicsGetCurrentContext() else { return }
            let insetRect = rect.insetBy(dx: 2, dy: 2)
            let path = UIBezierPath(roundedRect: insetRect, cornerRadius: 24)

            // Whisper-subtle translucent glass zone so the companion stays legible beneath it
            let bgAlpha: CGFloat = isDragging ? 0.34 : 0.18
            ctx.setFillColor(UIColor(red: 0.08, green: 0.09, blue: 0.14, alpha: bgAlpha).cgColor)
            path.fill()

            let borderCol = isSprinting
                ? UIColor(red: 0.96, green: 0.77, blue: 0.26, alpha: 0.75)
                : UIColor(white: 1.0, alpha: isDragging ? 0.38 : 0.16)
            ctx.setStrokeColor(borderCol.cgColor)
            ctx.setLineWidth(isDragging ? 1.6 : 1.0)
            path.lineWidth = isDragging ? 1.6 : 1.0
            path.stroke()

            // Four subtle directional dots when resting; glowing thumb puck while gliding
            let cx = rect.midX
            let cy = rect.midY
            if !isDragging {
                let dotR: CGFloat = 2.2
                let off: CGFloat = min(rect.width, rect.height) * 0.27
                ctx.setFillColor(UIColor(white: 1.0, alpha: 0.26).cgColor)
                for (dx, dy) in [(0, -off), (0, off), (-off, 0), (off, 0)] as [(CGFloat, CGFloat)] {
                    ctx.fillEllipse(in: CGRect(x: cx + dx - dotR, y: cy + dy - dotR, width: dotR * 2, height: dotR * 2))
                }
                let centerR: CGFloat = 6
                ctx.setStrokeColor(UIColor(white: 1.0, alpha: 0.2).cgColor)
                ctx.setLineWidth(1.0)
                ctx.strokeEllipse(in: CGRect(x: cx - centerR, y: cy - centerR, width: centerR * 2, height: centerR * 2))
            } else {
                let dx = currentPoint.x - startPoint.x
                let dy = currentPoint.y - startPoint.y
                let dist = hypot(dx, dy)
                let maxR = min(rect.width, rect.height) * 0.34
                let clamped = min(dist, maxR)
                let px = dist > 0.1 ? cx + (dx / dist) * clamped : cx
                let py = dist > 0.1 ? cy + (dy / dist) * clamped : cy
                let puckR: CGFloat = 15
                let fill = isSprinting
                    ? UIColor(red: 0.96, green: 0.77, blue: 0.26, alpha: 0.65)
                    : UIColor(white: 1.0, alpha: 0.38)
                ctx.setFillColor(fill.cgColor)
                ctx.fillEllipse(in: CGRect(x: px - puckR, y: py - puckR, width: puckR * 2, height: puckR * 2))
            }
        }

        private func releaseAll() {
            if !activeDirs.isEmpty {
                for b in activeDirs { onHoldButton?(b, false) }
                activeDirs.removeAll()
            }
            if isSprinting {
                isSprinting = false
                onHoldButton?(.B, false)
            }
        }

        private func updateMovement(to p: CGPoint) {
            currentPoint = p
            let dx = p.x - startPoint.x
            let dy = p.y - startPoint.y
            let dist = hypot(dx, dy)
            maxDist = max(maxDist, dist)

            if !isDragging && dist > deadzone {
                isDragging = true
                haptics.impactOccurred(intensity: 0.35)
            }
            guard isDragging else { return }

            var next: Set<EBButton> = []
            if dist > deadzone {
                let angle = atan2(dy, dx)
                if angle > -2.7489 && angle < -0.3927 { next.insert(.up) }
                if angle > 0.3927 && angle < 2.7489 { next.insert(.down) }
                if abs(angle) < 1.1781 { next.insert(.right) }
                if abs(angle) > 1.9635 { next.insert(.left) }
            }

            for b in activeDirs.subtracting(next) { onHoldButton?(b, false) }
            for b in next.subtracting(activeDirs) { onHoldButton?(b, true) }
            activeDirs = next

            let wantSprint = dist >= sprintRadius && !next.isEmpty
            if wantSprint != isSprinting {
                isSprinting = wantSprint
                onHoldButton?(.B, wantSprint)
            }
            setNeedsDisplay()
        }

        override func touchesBegan(_ touches: Set<UITouch>, with event: UIEvent?) {
            guard activeTouch == nil, let t = touches.first else { return }
            activeTouch = t
            let p = t.location(in: self)
            startPoint = p
            currentPoint = p
            maxDist = 0
            isDragging = false
            haptics.prepare()
        }

        override func touchesMoved(_ touches: Set<UITouch>, with event: UIEvent?) {
            guard let t = activeTouch, touches.contains(t) else { return }
            updateMovement(to: t.location(in: self))
        }

        override func touchesEnded(_ touches: Set<UITouch>, with event: UIEvent?) {
            guard let t = activeTouch, touches.contains(t) else { return }
            let endPoint = t.location(in: self)
            activeTouch = nil
            let wasDrag = isDragging || maxDist >= deadzone
            isDragging = false
            releaseAll()
            setNeedsDisplay()

            // Quick tap inside the zone passes straight through to the bottom companion screen!
            if !wasDrag {
                onPassthroughTap?(endPoint)
            }
        }

        override func touchesCancelled(_ touches: Set<UITouch>, with event: UIEvent?) {
            activeTouch = nil
            isDragging = false
            releaseAll()
            setNeedsDisplay()
        }
    }
}
