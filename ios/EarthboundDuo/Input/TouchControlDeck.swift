import SwiftUI
import UIKit

/// Dedicated bottom-1/3 touch control deck:
/// - Top utility row: `Menu`, `Run`, `Bike` (non-compact), hold `FF`, and `•••`.
/// - Main row:
///   - In **Hybrid** mode (`showStick == true`): tactile analog thumbstick in the bottom-left area
///     (full tilt on the open field auto-sprints), and `Back` + warm-gold `Talk / OK` on the right.
///   - In **Touch** mode (`showStick == false`): generous `Back` and `Talk / OK` pads side by side.
struct TouchControlDeck: View {
    let compact: Bool
    let showStick: Bool
    let isAutoRun: Bool
    let onHoldButton: (EBButton, Bool) -> Void
    let onPulseButton: (EBButton) -> Void
    let onSwapScreens: () -> Void
    let onOpenMenu: () -> Void

    var body: some View {
        VStack(spacing: compact ? 6 : 8) {
            // Utility pills along the top of the deck
            HStack(spacing: compact ? 5 : 8) {
                DeckPillButton("Menu", icon: "line.3.horizontal", active: false) {
                    onPulseButton(.start)
                }
                DeckPillButton("Run", icon: "figure.run", active: isAutoRun) {
                    onPulseButton(.L)
                }
                if !compact {
                    DeckPillButton("Bike", icon: "bicycle", active: false) {
                        onPulseButton(.Y)
                    }
                }
                DeckMomentaryButton(title: "FF", accent: false, isCompact: true) { down in
                    onHoldButton(.R, down)
                }
                .frame(width: compact ? 40 : 48)

                Button {
                    onSwapScreens()
                } label: {
                    Image(systemName: "arrow.up.arrow.down")
                        .font(.system(size: 12, weight: .bold))
                        .foregroundStyle(Color(white: 0.85))
                        .frame(width: compact ? 28 : 34, height: compact ? 26 : 30)
                        .background(Color.white.opacity(0.10), in: RoundedRectangle(cornerRadius: 8, style: .continuous))
                }
                .buttonStyle(.plain)
                .accessibilityLabel("Swap Game and Menu")

                Button {
                    onOpenMenu()
                } label: {
                    Image(systemName: "ellipsis")
                        .font(.system(size: 13, weight: .bold))
                        .foregroundStyle(Color(white: 0.85))
                        .frame(width: compact ? 28 : 34, height: compact ? 26 : 30)
                        .background(Color.white.opacity(0.10), in: RoundedRectangle(cornerRadius: 8, style: .continuous))
                }
                .buttonStyle(.plain)
            }
            .frame(height: compact ? 26 : 30)

            // Main thumb row — explicit GeometryReader widths so nothing ever collapses
            GeometryReader { geo in
                let gap: CGFloat = compact ? 8 : 12
                if showStick {
                    let stickColW = max(108, geo.size.width * (compact ? 0.36 : 0.32))
                    HStack(spacing: gap) {
                        TouchAnalogStickView(isAutoRun: isAutoRun) { btn, down in
                            onHoldButton(btn, down)
                        }
                        .frame(width: stickColW, height: geo.size.height)

                        HStack(spacing: compact ? 6 : 10) {
                            DeckMomentaryButton(title: "Back", subtitle: "Cancel", accent: false, isCompact: compact) { down in
                                onHoldButton(.B, down)
                            }
                            DeckMomentaryButton(title: "Talk / OK", subtitle: "Check", accent: true, isCompact: compact) { down in
                                onHoldButton(.A, down)
                            }
                        }
                        .frame(maxWidth: .infinity, maxHeight: .infinity)
                    }
                } else {
                    HStack(spacing: gap) {
                        DeckMomentaryButton(title: "Back", subtitle: "Cancel", accent: false, isCompact: compact) { down in
                            onHoldButton(.B, down)
                        }
                        DeckMomentaryButton(title: "Talk / OK", subtitle: "Check", accent: true, isCompact: compact) { down in
                            onHoldButton(.A, down)
                        }
                    }
                    .frame(width: geo.size.width, height: geo.size.height)
                }
            }
            .frame(maxWidth: .infinity, maxHeight: .infinity)
        }
        .padding(.horizontal, compact ? 10 : 14)
        .padding(.top, compact ? 8 : 10)
        .padding(.bottom, compact ? 14 : 18)
        .background(
            Color(red: 0.06, green: 0.06, blue: 0.09)
                .overlay(alignment: .top) {
                    Rectangle()
                        .fill(Color.white.opacity(0.10))
                        .frame(height: 1)
                }
        )
    }
}

/// Floating-origin tactile analog thumbstick for Hybrid mode.
/// Anywhere the touch begins inside the bottom-left zone becomes (0, 0) for the X/Y axes.
/// Walking vs. running is controlled cleanly by the Run toggle (never silently forces sprint).
struct TouchAnalogStickView: UIViewRepresentable {
    let isAutoRun: Bool
    let onChange: (EBButton, Bool) -> Void

    func makeUIView(context: Context) -> AnalogStickUIView {
        let v = AnalogStickUIView()
        v.isAutoRun = isAutoRun
        v.onChange = onChange
        return v
    }

    func updateUIView(_ uiView: AnalogStickUIView, context: Context) {
        if uiView.isAutoRun != isAutoRun {
            uiView.isAutoRun = isAutoRun
            uiView.setNeedsDisplay()
        }
        uiView.onChange = onChange
    }

    final class AnalogStickUIView: UIView {
        var isAutoRun = false
        var onChange: ((EBButton, Bool) -> Void)?

        private var activeTouch: UITouch?
        private var stickCenter: CGPoint = .zero   // (0, 0) origin set wherever touchdown lands
        private var stickOffset: CGPoint = .zero   // normalized (-1..1, -1..1)
        private var activeDirs: Set<EBButton> = []
        private let lightHaptic = UIImpactFeedbackGenerator(style: .light)

        override init(frame: CGRect) {
            super.init(frame: frame)
            backgroundColor = .clear
            isMultipleTouchEnabled = false
        }

        required init?(coder: NSCoder) { fatalError() }

        deinit {
            for b in activeDirs { onChange?(b, false) }
        }

        private var wellRadius: CGFloat {
            let minDim = min(bounds.width, bounds.height)
            return min(minDim * 0.46, max(20, minDim * 0.40))
        }

        private var knobRadius: CGFloat {
            wellRadius * 0.48
        }

        private var maxTravel: CGFloat {
            max(18, wellRadius * 0.85)
        }

        override func draw(_ rect: CGRect) {
            guard let ctx = UIGraphicsGetCurrentContext() else { return }

            let gold = UIColor(red: 0.96, green: 0.77, blue: 0.26, alpha: 1.0)
            let engaged = activeTouch != nil
            let highlightRun = engaged && isAutoRun

            // Subtle touch zone plate so the active bottom-left area is clear at a glance
            let plate = UIBezierPath(roundedRect: rect.insetBy(dx: 1, dy: 1), cornerRadius: 16)
            UIColor.white.withAlphaComponent(engaged ? 0.06 : 0.04).setFill()
            plate.fill()
            UIColor.white.withAlphaComponent(engaged ? 0.16 : 0.10).setStroke()
            plate.lineWidth = 1.0
            plate.stroke()

            let cx = engaged ? stickCenter.x : rect.midX
            let cy = engaged ? stickCenter.y : rect.midY
            let r = wellRadius
            let wellRect = CGRect(x: cx - r, y: cy - r, width: r * 2, height: r * 2)

            // Recessed stick well (centered at touchdown origin while active)
            ctx.setFillColor(UIColor(red: 0.11, green: 0.12, blue: 0.17, alpha: engaged ? 0.92 : 0.65).cgColor)
            ctx.fillEllipse(in: wellRect)

            // Outer rim
            let rimColor = highlightRun
                ? gold.withAlphaComponent(0.85)
                : UIColor.white.withAlphaComponent(engaged ? 0.36 : 0.16)
            ctx.setStrokeColor(rimColor.cgColor)
            ctx.setLineWidth(highlightRun ? 2.0 : 1.2)
            ctx.strokeEllipse(in: wellRect.insetBy(dx: 1, dy: 1))

            // Subtle inner cardinal ticks
            let tickOuter = r - 5
            let tickInner = r - 10
            ctx.setStrokeColor(UIColor.white.withAlphaComponent(engaged ? 0.22 : 0.12).cgColor)
            ctx.setLineWidth(1.2)
            for angle in [0.0, .pi * 0.5, .pi, .pi * 1.5] as [CGFloat] {
                ctx.move(to: CGPoint(x: cx + cos(angle) * tickInner, y: cy + sin(angle) * tickInner))
                ctx.addLine(to: CGPoint(x: cx + cos(angle) * tickOuter, y: cy + sin(angle) * tickOuter))
            }
            ctx.strokePath()

            // Thumb cap position
            let travel = maxTravel
            let kx = cx + stickOffset.x * travel
            let ky = cy + stickOffset.y * travel
            let kr = knobRadius

            // Subtle stalk shadow connecting (0,0) origin to deflected knob
            if hypot(stickOffset.x, stickOffset.y) > 0.08 {
                ctx.setStrokeColor(UIColor.black.withAlphaComponent(0.45).cgColor)
                ctx.setLineWidth(kr * 0.65)
                ctx.setLineCap(.round)
                ctx.move(to: CGPoint(x: cx, y: cy))
                ctx.addLine(to: CGPoint(x: kx, y: ky))
                ctx.strokePath()
            }

            // Thumb cap outer body
            let knobRect = CGRect(x: kx - kr, y: ky - kr, width: kr * 2, height: kr * 2)
            let capFill = highlightRun
                ? UIColor(red: 0.28, green: 0.24, blue: 0.14, alpha: 0.98)
                : UIColor(red: 0.20, green: 0.21, blue: 0.28, alpha: engaged ? 0.98 : 0.72)
            ctx.setFillColor(capFill.cgColor)
            ctx.fillEllipse(in: knobRect)

            // Cap rim highlight
            let capRim = highlightRun
                ? gold
                : UIColor.white.withAlphaComponent(engaged ? 0.58 : 0.22)
            ctx.setStrokeColor(capRim.cgColor)
            ctx.setLineWidth(highlightRun ? 2.0 : 1.4)
            ctx.strokeEllipse(in: knobRect.insetBy(dx: 0.8, dy: 0.8))

            // Concave thumb dimple ring inside the cap
            let innerR = kr * 0.62
            let innerRect = CGRect(x: kx - innerR, y: ky - innerR, width: innerR * 2, height: innerR * 2)
            ctx.setFillColor(UIColor(white: 0.07, alpha: 0.45).cgColor)
            ctx.fillEllipse(in: innerRect)
            ctx.setStrokeColor(UIColor.white.withAlphaComponent(0.10).cgColor)
            ctx.setLineWidth(1.0)
            ctx.strokeEllipse(in: innerRect)
        }

        private func updateStick(for point: CGPoint?) {
            var nextDirs: Set<EBButton> = []

            if let p = point {
                var dx = p.x - stickCenter.x
                var dy = p.y - stickCenter.y
                let travel = max(1, maxTravel)
                var rawDist = hypot(dx, dy)

                // Gently drag (0, 0) origin along if thumb stretches far past the rim so reversing is instant
                let followLimit = travel + (wellRadius < 28 ? 14 : 22)
                if rawDist > followLimit {
                    let pull = rawDist - followLimit
                    let padX = min(12, bounds.width * 0.20)
                    let padY = min(12, bounds.height * 0.25)
                    stickCenter.x = max(padX, min(bounds.width - padX, stickCenter.x + (dx / rawDist) * pull))
                    stickCenter.y = max(padY, min(bounds.height - padY, stickCenter.y + (dy / rawDist) * pull))
                    dx = p.x - stickCenter.x
                    dy = p.y - stickCenter.y
                    rawDist = hypot(dx, dy)
                }

                let normDist = min(1.0, rawDist / travel)
                if rawDist > 0.1 {
                    stickOffset = CGPoint(x: (dx / rawDist) * normDist, y: (dy / rawDist) * normDist)
                } else {
                    stickOffset = .zero
                }

                // Tight 18% deadzone (~7-9 pt) from touchdown (0,0) for crisp 8-way control
                if normDist >= 0.18 {
                    let angle = atan2(dy, dx)
                    if angle > -2.7489 && angle < -0.3927 { nextDirs.insert(.up) }
                    if angle > 0.3927 && angle < 2.7489 { nextDirs.insert(.down) }
                    if abs(angle) < 1.1781 { nextDirs.insert(.right) }
                    if abs(angle) > 1.9635 { nextDirs.insert(.left) }
                }
            } else {
                stickOffset = .zero
            }

            let removed = activeDirs.subtracting(nextDirs)
            let added = nextDirs.subtracting(activeDirs)
            for b in removed { onChange?(b, false) }
            for b in added { onChange?(b, true) }
            if !added.isEmpty && activeDirs.isEmpty {
                lightHaptic.impactOccurred(intensity: 0.35)
            }
            activeDirs = nextDirs
            setNeedsDisplay()
        }

        override func touchesBegan(_ touches: Set<UITouch>, with event: UIEvent?) {
            guard activeTouch == nil, let t = touches.first else { return }
            activeTouch = t
            let p = t.location(in: self)
            // Touchdown point becomes (0, 0) immediately — zero unintended drift on contact.
            stickCenter = p
            stickOffset = .zero
            lightHaptic.prepare()
            setNeedsDisplay()
        }

        override func touchesMoved(_ touches: Set<UITouch>, with event: UIEvent?) {
            guard let t = activeTouch, touches.contains(t) else { return }
            updateStick(for: t.location(in: self))
        }

        override func touchesEnded(_ touches: Set<UITouch>, with event: UIEvent?) {
            guard let t = activeTouch, touches.contains(t) else { return }
            activeTouch = nil
            updateStick(for: nil)
        }

        override func touchesCancelled(_ touches: Set<UITouch>, with event: UIEvent?) {
            activeTouch = nil
            updateStick(for: nil)
        }
    }
}

private struct DeckPillButton: View {
    let title: String
    let icon: String
    let active: Bool
    let action: () -> Void

    init(_ title: String, icon: String, active: Bool = false, action: @escaping () -> Void) {
        self.title = title
        self.icon = icon
        self.active = active
        self.action = action
    }

    var body: some View {
        let gold = Color(red: 0.96, green: 0.77, blue: 0.26)
        Button {
            action()
        } label: {
            HStack(spacing: 4) {
                Image(systemName: icon)
                    .font(.system(size: 10, weight: .semibold))
                Text(title)
                    .font(.system(size: 11, weight: .semibold))
                    .lineLimit(1)
            }
            .foregroundStyle(active ? Color.black : Color(white: 0.90))
            .frame(maxWidth: .infinity, maxHeight: .infinity)
            .background(active ? gold : Color.white.opacity(0.10),
                        in: RoundedRectangle(cornerRadius: 8, style: .continuous))
            .overlay(
                RoundedRectangle(cornerRadius: 8, style: .continuous)
                    .stroke(active ? gold : Color.white.opacity(0.14), lineWidth: 0.8)
            )
        }
        .buttonStyle(.plain)
    }
}

/// Multi-touch UIKit button with zero-latency press and a 75 ms minimum hold floor so quick taps
/// always register cleanly on the 60 Hz SNES emulator.
struct DeckMomentaryButton: UIViewRepresentable {
    let title: String
    var subtitle: String? = nil
    let accent: Bool
    let isCompact: Bool
    let onChange: (Bool) -> Void

    func makeUIView(context: Context) -> MomentaryUIView {
        let v = MomentaryUIView()
        v.title = title
        v.subtitle = subtitle
        v.accent = accent
        v.isCompact = isCompact
        v.onChange = onChange
        return v
    }

    func updateUIView(_ uiView: MomentaryUIView, context: Context) {
        uiView.title = title
        uiView.subtitle = subtitle
        uiView.accent = accent
        uiView.isCompact = isCompact
        uiView.onChange = onChange
        uiView.setNeedsDisplay()
    }

    final class MomentaryUIView: UIView {
        var title = ""
        var subtitle: String?
        var accent = false
        var isCompact = false
        var onChange: ((Bool) -> Void)?

        private var isDown = false
        private var pressedAt: TimeInterval = 0
        private var pendingRelease: DispatchWorkItem?
        private let haptics = UIImpactFeedbackGenerator(style: .light)

        override init(frame: CGRect) {
            super.init(frame: frame)
            backgroundColor = .clear
            isMultipleTouchEnabled = false
        }

        required init?(coder: NSCoder) { fatalError() }

        deinit {
            pendingRelease?.cancel()
            if isDown { onChange?(false) }
        }

        override func draw(_ rect: CGRect) {
            let corner: CGFloat = subtitle == nil ? 8 : (rect.height < 64 ? 12 : 16)
            let path = UIBezierPath(roundedRect: rect.insetBy(dx: 1, dy: 1), cornerRadius: corner)

            let gold = UIColor(red: 0.96, green: 0.77, blue: 0.26, alpha: 1.0)
            let fill: UIColor
            let stroke: UIColor
            let fg: UIColor

            if accent {
                fill = isDown ? gold : gold.withAlphaComponent(0.18)
                stroke = gold.withAlphaComponent(isDown ? 1.0 : 0.65)
                fg = isDown ? .black : gold
            } else {
                fill = isDown ? UIColor.white.withAlphaComponent(0.28) : UIColor.white.withAlphaComponent(0.09)
                stroke = UIColor.white.withAlphaComponent(isDown ? 0.65 : 0.18)
                fg = UIColor(white: 0.92, alpha: 1.0)
            }

            fill.setFill()
            path.fill()
            stroke.setStroke()
            path.lineWidth = isDown ? 1.8 : 1.1
            path.stroke()

            let titleFont = UIFont.systemFont(
                ofSize: subtitle == nil ? 11 : (rect.height < 64 ? 13 : (isCompact ? 14 : 17)),
                weight: .bold
            )
            let titleAttrs: [NSAttributedString.Key: Any] = [.font: titleFont, .foregroundColor: fg]
            let titleStr = title as NSString
            let tSize = titleStr.size(withAttributes: titleAttrs)

            if let sub = subtitle, rect.height >= 48 {
                let subFont = UIFont.systemFont(ofSize: rect.height < 64 ? 9.5 : (isCompact ? 10 : 11), weight: .medium)
                let subColor = isDown && accent ? UIColor.black.withAlphaComponent(0.7) : fg.withAlphaComponent(0.65)
                let subAttrs: [NSAttributedString.Key: Any] = [.font: subFont, .foregroundColor: subColor]
                let subStr = sub as NSString
                let sSize = subStr.size(withAttributes: subAttrs)
                let gap: CGFloat = rect.height < 64 ? 1 : 2
                let totalH = tSize.height + sSize.height + gap
                let topY = rect.midY - totalH * 0.5
                titleStr.draw(at: CGPoint(x: rect.midX - tSize.width * 0.5, y: topY), withAttributes: titleAttrs)
                subStr.draw(at: CGPoint(x: rect.midX - sSize.width * 0.5, y: topY + tSize.height + gap), withAttributes: subAttrs)
            } else {
                titleStr.draw(at: CGPoint(x: rect.midX - tSize.width * 0.5, y: rect.midY - tSize.height * 0.5), withAttributes: titleAttrs)
            }
        }

        override func touchesBegan(_ touches: Set<UITouch>, with event: UIEvent?) {
            pendingRelease?.cancel()
            pendingRelease = nil
            if !isDown {
                isDown = true
                pressedAt = CACurrentMediaTime()
                haptics.impactOccurred(intensity: accent ? 0.55 : 0.4)
                onChange?(true)
                setNeedsDisplay()
            }
        }

        private func scheduleRelease() {
            guard isDown else { return }
            let elapsed = CACurrentMediaTime() - pressedAt
            let minHold: TimeInterval = 0.075
            if elapsed >= minHold {
                isDown = false
                onChange?(false)
                setNeedsDisplay()
            } else {
                let delay = minHold - elapsed
                let item = DispatchWorkItem { [weak self] in
                    guard let self, self.isDown else { return }
                    self.isDown = false
                    self.onChange?(false)
                    self.setNeedsDisplay()
                }
                pendingRelease = item
                DispatchQueue.main.asyncAfter(deadline: .now() + delay, execute: item)
            }
        }

        override func touchesEnded(_ touches: Set<UITouch>, with event: UIEvent?) {
            scheduleRelease()
        }

        override func touchesCancelled(_ touches: Set<UITouch>, with event: UIEvent?) {
            scheduleRelease()
        }
    }
}

/// Ultra-slim zero-overlap bottom rail for closed-screen / compact landscape.
/// Sits strictly inside the natural letterbox strip below the full-width 16:9 game screen;
/// movement is handled directly via touch + hold anywhere on the game screen, freeing the
/// entire rail for generous utility and Back / Talk buttons.
struct CompactLandscapeRail: View {
    let controllerOnly: Bool
    let controllerName: String?
    let isAutoRun: Bool
    let companionOpen: Bool
    let leadingInset: CGFloat
    let trailingInset: CGFloat
    let onHoldButton: (EBButton, Bool) -> Void
    let onPulseButton: (EBButton) -> Void
    let onToggleCompanion: () -> Void
    let onOpenMenu: () -> Void

    var body: some View {
        Group {
            if controllerOnly {
                HStack(spacing: 8) {
                    DeckPillButton(
                        companionOpen ? "Game" : "Companion",
                        icon: companionOpen ? "gamecontroller" : "square.grid.2x2",
                        active: companionOpen
                    ) {
                        onToggleCompanion()
                    }
                    .frame(width: 112)

                    DeckPillButton("Run", icon: "figure.run", active: isAutoRun) {
                        onPulseButton(.L)
                    }
                    .frame(width: 72)

                    Spacer(minLength: 8)

                    if let name = controllerName {
                        Label(name, systemImage: "gamecontroller.fill")
                            .font(.system(size: 10, weight: .semibold))
                            .foregroundStyle(Color(red: 0.96, green: 0.77, blue: 0.26))
                            .lineLimit(1)
                    }

                    Button {
                        onOpenMenu()
                    } label: {
                        Image(systemName: "ellipsis")
                            .font(.system(size: 13, weight: .bold))
                            .foregroundStyle(Color(white: 0.85))
                            .frame(width: 34, height: 26)
                            .background(Color.white.opacity(0.10), in: RoundedRectangle(cornerRadius: 8, style: .continuous))
                    }
                    .buttonStyle(.plain)
                }
                .padding(.vertical, 6)
            } else {
                GeometryReader { geo in
                    let h = geo.size.height
                    let w = geo.size.width
                    let gap: CGFloat = 10
                    let actionsW: CGFloat = round(w * 0.50)

                    HStack(spacing: gap) {
                        // Left half: expanded 2-row utility cluster
                        VStack(spacing: 6) {
                            HStack(spacing: 6) {
                                DeckPillButton(
                                    companionOpen ? "Game" : "Companion",
                                    icon: companionOpen ? "gamecontroller" : "square.grid.2x2",
                                    active: companionOpen
                                ) {
                                    onToggleCompanion()
                                }
                                DeckPillButton("Run", icon: "figure.run", active: isAutoRun) {
                                    onPulseButton(.L)
                                }
                                .frame(width: max(84, w * 0.14))
                            }
                            .frame(maxHeight: .infinity)

                            HStack(spacing: 6) {
                                DeckPillButton("Menu", icon: "line.3.horizontal", active: false) {
                                    onPulseButton(.start)
                                }
                                DeckMomentaryButton(title: "FF", accent: false, isCompact: true) { down in
                                    onHoldButton(.R, down)
                                }
                                .frame(width: max(58, w * 0.10))
                                Button {
                                    onOpenMenu()
                                } label: {
                                    Image(systemName: "ellipsis")
                                        .font(.system(size: 13, weight: .bold))
                                        .foregroundStyle(Color(white: 0.88))
                                        .frame(width: max(46, w * 0.08))
                                        .frame(maxHeight: .infinity)
                                        .background(Color.white.opacity(0.10), in: RoundedRectangle(cornerRadius: 8, style: .continuous))
                                }
                                .buttonStyle(.plain)
                            }
                            .frame(maxHeight: .infinity)
                        }
                        .frame(maxWidth: .infinity, maxHeight: h)

                        // Right half: generous Back + Talk / OK action pads
                        HStack(spacing: 8) {
                            DeckMomentaryButton(title: "Back", subtitle: "Cancel", accent: false, isCompact: true) { down in
                                onHoldButton(.B, down)
                            }
                            .frame(width: round(actionsW * 0.45), height: h)

                            DeckMomentaryButton(title: "Talk / OK", subtitle: "Check", accent: true, isCompact: true) { down in
                                onHoldButton(.A, down)
                            }
                            .frame(maxWidth: .infinity, maxHeight: h)
                        }
                        .frame(width: actionsW, height: h)
                    }
                }
                .padding(.vertical, 6)
            }
        }
        .padding(.leading, max(12, leadingInset))
        .padding(.trailing, max(12, trailingInset))
        .background(
            Color(red: 0.05, green: 0.05, blue: 0.08)
                .overlay(alignment: .top) {
                    Rectangle()
                        .fill(Color.white.opacity(0.10))
                        .frame(height: 0.5)
                }
        )
    }
}
