import SwiftUI
import UIKit

/// Multi-touch directional pad (8-way sliding thumb support via UIKit touches).
struct TouchDPadView: UIViewRepresentable {
    let onChange: (EBButton, Bool) -> Void

    func makeUIView(context: Context) -> DPadUIView {
        let v = DPadUIView()
        v.onChange = onChange
        return v
    }

    func updateUIView(_ uiView: DPadUIView, context: Context) {
        uiView.onChange = onChange
    }

    final class DPadUIView: UIView {
        var onChange: ((EBButton, Bool) -> Void)?
        private var activeDirs: Set<EBButton> = []
        private var activeTouch: UITouch?
        private let haptics = UIImpactFeedbackGenerator(style: .light)

        override init(frame: CGRect) {
            super.init(frame: frame)
            backgroundColor = .clear
            isMultipleTouchEnabled = false
        }

        required init?(coder: NSCoder) { fatalError() }

        override func draw(_ rect: CGRect) {
            guard let ctx = UIGraphicsGetCurrentContext() else { return }
            let side = min(rect.width, rect.height)
            let origin = CGPoint(x: (rect.width - side) * 0.5, y: (rect.height - side) * 0.5)
            let arm = side * 0.34
            let mid = (side - arm) * 0.5

            // Subtle circular well behind the cross
            let wellRect = CGRect(x: origin.x + 2, y: origin.y + 2, width: side - 4, height: side - 4)
            ctx.setFillColor(UIColor(white: 1.0, alpha: 0.05).cgColor)
            ctx.fillEllipse(in: wellRect)
            ctx.setStrokeColor(UIColor(white: 1.0, alpha: 0.14).cgColor)
            ctx.setLineWidth(1.2)
            ctx.strokeEllipse(in: wellRect)

            // Cross silhouette
            let hBar = CGRect(x: origin.x + side * 0.08, y: origin.y + mid, width: side * 0.84, height: arm)
            let vBar = CGRect(x: origin.x + mid, y: origin.y + side * 0.08, width: arm, height: side * 0.84)
            let radius = arm * 0.22

            ctx.setFillColor(UIColor(red: 0.16, green: 0.17, blue: 0.22, alpha: 0.94).cgColor)
            UIBezierPath(roundedRect: hBar, cornerRadius: radius).fill()
            UIBezierPath(roundedRect: vBar, cornerRadius: radius).fill()

            // Active directional highlights
            let highlight = UIColor(red: 0.96, green: 0.77, blue: 0.26, alpha: 0.42)
            ctx.setFillColor(highlight.cgColor)
            if activeDirs.contains(.up) {
                UIBezierPath(roundedRect: CGRect(x: vBar.minX + 2, y: vBar.minY + 2, width: arm - 4, height: mid - side * 0.08),
                             cornerRadius: radius * 0.7).fill()
            }
            if activeDirs.contains(.down) {
                UIBezierPath(roundedRect: CGRect(x: vBar.minX + 2, y: origin.y + mid + arm, width: arm - 4, height: mid - side * 0.08),
                             cornerRadius: radius * 0.7).fill()
            }
            if activeDirs.contains(.left) {
                UIBezierPath(roundedRect: CGRect(x: hBar.minX + 2, y: hBar.minY + 2, width: mid - side * 0.08, height: arm - 4),
                             cornerRadius: radius * 0.7).fill()
            }
            if activeDirs.contains(.right) {
                UIBezierPath(roundedRect: CGRect(x: origin.x + mid + arm, y: hBar.minY + 2, width: mid - side * 0.08, height: arm - 4),
                             cornerRadius: radius * 0.7).fill()
            }

            // Center dimple
            let dimple = arm * 0.52
            let dimpleRect = CGRect(x: rect.midX - dimple * 0.5, y: rect.midY - dimple * 0.5, width: dimple, height: dimple)
            ctx.setFillColor(UIColor(white: 0.08, alpha: 0.7).cgColor)
            ctx.fillEllipse(in: dimpleRect)
        }

        private func updateDirs(for point: CGPoint?) {
            var next: Set<EBButton> = []
            if let p = point {
                let cx = bounds.midX
                let cy = bounds.midY
                let dx = p.x - cx
                let dy = p.y - cy
                let dead = min(bounds.width, bounds.height) * 0.11
                if hypot(dx, dy) > dead {
                    let angle = atan2(dy, dx) // -pi..pi
                    // 8-way sectors (22.5° deadband per cardinal / 45° diagonals)
                    if angle > -2.7489 && angle < -0.3927 { next.insert(.up) }
                    if angle > 0.3927 && angle < 2.7489 { next.insert(.down) }
                    if abs(angle) < 1.1781 { next.insert(.right) }
                    if abs(angle) > 1.9635 { next.insert(.left) }
                }
            }

            let added = next.subtracting(activeDirs)
            let removed = activeDirs.subtracting(next)
            if !added.isEmpty || !removed.isEmpty {
                for b in removed { onChange?(b, false) }
                for b in added { onChange?(b, true) }
                if !added.isEmpty { haptics.impactOccurred(intensity: 0.45) }
                activeDirs = next
                setNeedsDisplay()
            }
        }

        override func touchesBegan(_ touches: Set<UITouch>, with event: UIEvent?) {
            guard activeTouch == nil, let t = touches.first else { return }
            activeTouch = t
            haptics.prepare()
            updateDirs(for: t.location(in: self))
        }

        override func touchesMoved(_ touches: Set<UITouch>, with event: UIEvent?) {
            guard let t = activeTouch, touches.contains(t) else { return }
            updateDirs(for: t.location(in: self))
        }

        override func touchesEnded(_ touches: Set<UITouch>, with event: UIEvent?) {
            guard let t = activeTouch, touches.contains(t) else { return }
            activeTouch = nil
            updateDirs(for: nil)
        }

        override func touchesCancelled(_ touches: Set<UITouch>, with event: UIEvent?) {
            activeTouch = nil
            updateDirs(for: nil)
        }
    }
}

/// Tactile A/B/X/Y diamond supporting rolling thumb presses across adjacent buttons.
struct TouchFaceButtonsView: UIViewRepresentable {
    let onChange: (EBButton, Bool) -> Void

    func makeUIView(context: Context) -> FaceDiamondUIView {
        let v = FaceDiamondUIView()
        v.onChange = onChange
        return v
    }

    func updateUIView(_ uiView: FaceDiamondUIView, context: Context) {
        uiView.onChange = onChange
    }

    final class FaceDiamondUIView: UIView {
        var onChange: ((EBButton, Bool) -> Void)?
        private var touchButtons: [ObjectIdentifier: EBButton] = [:]
        private var pressed: Set<EBButton> = []
        private let haptics = UIImpactFeedbackGenerator(style: .light)

        private struct Spec {
            let button: EBButton
            let label: String
            let tint: UIColor
            let offset: CGPoint // normalized from center (-1..1)
        }

        private let specs: [Spec] = [
            Spec(button: .X, label: "X", tint: UIColor(red: 0.42, green: 0.56, blue: 0.92, alpha: 1), offset: CGPoint(x: 0, y: -1)),
            Spec(button: .A, label: "A", tint: UIColor(red: 0.92, green: 0.34, blue: 0.36, alpha: 1), offset: CGPoint(x: 1, y: 0)),
            Spec(button: .B, label: "B", tint: UIColor(red: 0.95, green: 0.74, blue: 0.24, alpha: 1), offset: CGPoint(x: 0, y: 1)),
            Spec(button: .Y, label: "Y", tint: UIColor(red: 0.36, green: 0.78, blue: 0.52, alpha: 1), offset: CGPoint(x: -1, y: 0)),
        ]

        override init(frame: CGRect) {
            super.init(frame: frame)
            backgroundColor = .clear
            isMultipleTouchEnabled = true
        }

        required init?(coder: NSCoder) { fatalError() }

        private func center(for spec: Spec) -> CGPoint {
            let side = min(bounds.width, bounds.height)
            let dist = side * 0.30
            return CGPoint(x: bounds.midX + spec.offset.x * dist,
                           y: bounds.midY + spec.offset.y * dist)
        }

        private var buttonRadius: CGFloat {
            min(bounds.width, bounds.height) * 0.185
        }

        override func draw(_ rect: CGRect) {
            guard let ctx = UIGraphicsGetCurrentContext() else { return }
            let r = buttonRadius
            for spec in specs {
                let c = center(for: spec)
                let frame = CGRect(x: c.x - r, y: c.y - r, width: r * 2, height: r * 2)
                let isDown = pressed.contains(spec.button)

                let fill = isDown
                    ? spec.tint.withAlphaComponent(0.92)
                    : UIColor(red: 0.16, green: 0.17, blue: 0.22, alpha: 0.94)
                ctx.setFillColor(fill.cgColor)
                ctx.fillEllipse(in: frame)

                ctx.setStrokeColor(spec.tint.withAlphaComponent(isDown ? 1.0 : 0.65).cgColor)
                ctx.setLineWidth(isDown ? 2.2 : 1.5)
                ctx.strokeEllipse(in: frame.insetBy(dx: 1, dy: 1))

                let attrs: [NSAttributedString.Key: Any] = [
                    .font: UIFont.systemFont(ofSize: max(12, r * 0.78), weight: .bold),
                    .foregroundColor: isDown ? UIColor.black : UIColor.white.withAlphaComponent(0.92)
                ]
                let text = spec.label as NSString
                let sz = text.size(withAttributes: attrs)
                text.draw(at: CGPoint(x: c.x - sz.width * 0.5, y: c.y - sz.height * 0.5), withAttributes: attrs)
            }
        }

        private func hitButton(at p: CGPoint) -> EBButton? {
            let maxDist = buttonRadius * 1.38
            var best: (EBButton, CGFloat)? = nil
            for spec in specs {
                let d = hypot(p.x - center(for: spec).x, p.y - center(for: spec).y)
                if d <= maxDist, best == nil || d < best!.1 {
                    best = (spec.button, d)
                }
            }
            return best?.0
        }

        private func syncPressed() {
            let next = Set(touchButtons.values)
            let added = next.subtracting(pressed)
            let removed = pressed.subtracting(next)
            if !added.isEmpty || !removed.isEmpty {
                for b in removed { onChange?(b, false) }
                for b in added { onChange?(b, true) }
                if !added.isEmpty { haptics.impactOccurred(intensity: 0.55) }
                pressed = next
                setNeedsDisplay()
            }
        }

        override func touchesBegan(_ touches: Set<UITouch>, with event: UIEvent?) {
            haptics.prepare()
            for t in touches {
                if let b = hitButton(at: t.location(in: self)) {
                    touchButtons[ObjectIdentifier(t)] = b
                }
            }
            syncPressed()
        }

        override func touchesMoved(_ touches: Set<UITouch>, with event: UIEvent?) {
            for t in touches {
                touchButtons[ObjectIdentifier(t)] = hitButton(at: t.location(in: self))
            }
            syncPressed()
        }

        override func touchesEnded(_ touches: Set<UITouch>, with event: UIEvent?) {
            for t in touches {
                touchButtons.removeValue(forKey: ObjectIdentifier(t))
            }
            syncPressed()
        }

        override func touchesCancelled(_ touches: Set<UITouch>, with event: UIEvent?) {
            for t in touches {
                touchButtons.removeValue(forKey: ObjectIdentifier(t))
            }
            syncPressed()
        }
    }
}

/// Momentary pill button for L, R, Start, Select (supports hold via UIKit touches).
struct TouchPillButton: UIViewRepresentable {
    let title: String
    let subtitle: String?
    let onChange: (Bool) -> Void

    init(_ title: String, subtitle: String? = nil, onChange: @escaping (Bool) -> Void) {
        self.title = title
        self.subtitle = subtitle
        self.onChange = onChange
    }

    func makeUIView(context: Context) -> PillUIView {
        let v = PillUIView()
        v.title = title
        v.subtitle = subtitle
        v.onChange = onChange
        return v
    }

    func updateUIView(_ uiView: PillUIView, context: Context) {
        uiView.title = title
        uiView.subtitle = subtitle
        uiView.onChange = onChange
        uiView.setNeedsDisplay()
    }

    final class PillUIView: UIView {
        var title = ""
        var subtitle: String?
        var onChange: ((Bool) -> Void)?
        private var isDown = false
        private let haptics = UIImpactFeedbackGenerator(style: .light)

        override init(frame: CGRect) {
            super.init(frame: frame)
            backgroundColor = .clear
        }

        required init?(coder: NSCoder) { fatalError() }

        override func draw(_ rect: CGRect) {
            let path = UIBezierPath(roundedRect: rect.insetBy(dx: 1, dy: 1), cornerRadius: rect.height * 0.45)
            (isDown ? UIColor(red: 0.96, green: 0.77, blue: 0.26, alpha: 0.85)
                    : UIColor(red: 0.16, green: 0.17, blue: 0.22, alpha: 0.92)).setFill()
            path.fill()
            UIColor(white: 1.0, alpha: isDown ? 0.8 : 0.22).setStroke()
            path.lineWidth = 1.2
            path.stroke()

            let label = subtitle != nil ? "\(title) · \(subtitle!)" : title
            let attrs: [NSAttributedString.Key: Any] = [
                .font: UIFont.systemFont(ofSize: 11, weight: .semibold),
                .foregroundColor: isDown ? UIColor.black : UIColor(white: 0.88, alpha: 1)
            ]
            let s = label as NSString
            let sz = s.size(withAttributes: attrs)
            s.draw(at: CGPoint(x: rect.midX - sz.width * 0.5, y: rect.midY - sz.height * 0.5), withAttributes: attrs)
        }

        override func touchesBegan(_ touches: Set<UITouch>, with event: UIEvent?) {
            guard !isDown else { return }
            isDown = true
            haptics.impactOccurred(intensity: 0.4)
            onChange?(true)
            setNeedsDisplay()
        }

        override func touchesEnded(_ touches: Set<UITouch>, with event: UIEvent?) {
            guard isDown else { return }
            isDown = false
            onChange?(false)
            setNeedsDisplay()
        }

        override func touchesCancelled(_ touches: Set<UITouch>, with event: UIEvent?) {
            guard isDown else { return }
            isDown = false
            onChange?(false)
            setNeedsDisplay()
        }
    }
}
