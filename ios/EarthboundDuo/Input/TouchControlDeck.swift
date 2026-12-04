import SwiftUI
import UIKit

/// Pixel-exact EarthBound indigo checkerboard backdrop matching the game's native 2 pt pixel grid.
struct EBCheckerBackground: View {
    var topBorder: Bool = true
    var bottomBorder: Bool = false

    var body: some View {
        EBPixelSurface(pixelSize: 2.0, fontRevision: 0) { c in
            c.checker(EBTheme.hexBg, EBTheme.hexBg2, cell: 8)
            if topBorder {
                c.fill(0, 0, c.width, 1, color: EBTheme.hexBarBg)
                c.fill(0, 1, c.width, 1, color: EBTheme.hexDim)
            }
            if bottomBorder && c.height >= 2 {
                c.fill(0, c.height - 2, c.width, 1, color: EBTheme.hexDim)
                c.fill(0, c.height - 1, c.width, 1, color: EBTheme.hexBarBg)
            }
        }
    }
}

/// Pixelated EarthBound utility bar (`Menu`, `Run`, `Bike`, `FF`, `⇅`, `•••`) placed directly above the Companion.
struct TouchUtilityBar: View {
    let compact: Bool
    var topPad: CGFloat = 0
    let isAutoRun: Bool
    let isFastForward: Bool
    let onPulseButton: (EBButton) -> Void
    let onToggleFastForward: () -> Void
    let onSwapScreens: () -> Void
    let onOpenMenu: () -> Void

    var body: some View {
        let pillPx: CGFloat = compact ? 1.50 : 1.75
        HStack(spacing: compact ? 5 : 7) {
            DeckPillButton("Menu", icon: .menu, active: false, pixelSize: pillPx) {
                onPulseButton(.start)
            }
            DeckPillButton("Run", icon: .run, active: isAutoRun, pixelSize: pillPx) {
                onPulseButton(.L)
            }
            if !compact {
                DeckPillButton("Bike", icon: .bike, active: false, pixelSize: pillPx) {
                    onPulseButton(.Y)
                }
            }
            DeckPillButton("FF", icon: .ff, active: isFastForward, pixelSize: pillPx) {
                onToggleFastForward()
            }
            .frame(width: compact ? 56 : 68)

            EBIconButton(icon: .swap, accessibilityLabel: "Swap Game and Menu", pixelSize: pillPx) {
                onSwapScreens()
            }
            .frame(width: compact ? 34 : 40)

            EBIconButton(icon: .more, accessibilityLabel: "Options", pixelSize: pillPx) {
                onOpenMenu()
            }
            .frame(width: compact ? 34 : 40)
        }
        .frame(height: compact ? 28 : 32)
        .padding(.horizontal, compact ? 10 : 16)
        .padding(.top, topPad > 0 ? topPad : (compact ? 5 : 6))
        .padding(.bottom, compact ? 5 : 6)
        .background(EBCheckerBackground(topBorder: false, bottomBorder: false))
    }
}

/// Dedicated bottom pixelated EarthBound thumb control deck:
/// - In **Hybrid** mode (`showStick == true`): pixelated floating-origin analog thumbstick in the bottom-left area,
///   and pixelated `Back` + EarthBound gold-framed `Talk / OK` on the right.
/// - In **Touch** mode (`showStick == false`): generous pixelated `Back` and `Talk / OK` pads side by side.
struct TouchControlDeck: View {
    let compact: Bool
    let showStick: Bool
    let isAutoRun: Bool
    let onHoldButton: (EBButton, Bool) -> Void

    var body: some View {
        GeometryReader { geo in
            let gap: CGFloat = compact ? 8 : 10
            if showStick {
                let stickColW = max(120, geo.size.width * (compact ? 0.40 : 0.38))
                HStack(spacing: gap) {
                    TouchAnalogStickView(isAutoRun: isAutoRun) { btn, down in
                        onHoldButton(btn, down)
                    }
                    .frame(width: stickColW, height: geo.size.height)

                    HStack(spacing: compact ? 6 : 10) {
                        DeckMomentaryButton(title: "Back / Run", subtitle: nil, accent: false, isCompact: compact) { down in
                            onHoldButton(.B, down)
                        }
                        DeckMomentaryButton(title: "Talk / OK", subtitle: nil, accent: true, isCompact: compact, rounded: true) { down in
                            onHoldButton(.A, down)
                        }
                    }
                    .frame(maxWidth: .infinity, maxHeight: .infinity)
                }
            } else {
                HStack(spacing: gap) {
                    DeckMomentaryButton(title: "Back / Run", subtitle: nil, accent: false, isCompact: compact) { down in
                        onHoldButton(.B, down)
                    }
                    DeckMomentaryButton(title: "Talk / OK", subtitle: nil, accent: true, isCompact: compact, rounded: true) { down in
                        onHoldButton(.A, down)
                    }
                }
                .frame(width: geo.size.width, height: geo.size.height)
            }
        }
        .frame(maxWidth: .infinity, maxHeight: .infinity)
        .padding(.horizontal, compact ? 10 : 14)
        .padding(.top, compact ? 7 : 9)
        .padding(.bottom, compact ? 12 : 16)
        .background(EBCheckerBackground(topBorder: false, bottomBorder: false))
    }
}

/// Pixel-art floating-origin tactile analog thumbstick rendered on an integer SNES pixel grid.
/// Anywhere the touch begins inside the bottom-left zone becomes (0, 0) for the X/Y axes.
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
            guard let ctx = UIGraphicsGetCurrentContext(), rect.width > 4, rect.height > 4 else { return }

            let pixelSize: CGFloat = 2.0
            let pw = max(12, Int((rect.width / pixelSize).rounded()))
            let ph = max(12, Int((rect.height / pixelSize).rounded()))
            let sx = CGFloat(pw) / rect.width
            let sy = CGFloat(ph) / rect.height

            let engaged = activeTouch != nil
            let highlightRun = engaged && isAutoRun

            var c = EBPixelCanvas(width: pw, height: ph)

            let cx = Int(((engaged ? stickCenter.x : rect.midX) * sx).rounded())
            let cy = Int(((engaged ? stickCenter.y : rect.midY) * sy).rounded())
            let r = max(8, Int((wellRadius * min(sx, sy)).rounded()))

            // Pixelated circular recessed well
            c.fillCircle(cx: cx, cy: cy, r: r, color: EBTheme.hexBarBg)
            let rimColor = highlightRun ? EBTheme.hexAccent : (engaged ? EBTheme.hexBorder : EBTheme.hexDim)
            c.strokeCircle(cx: cx, cy: cy, r: r, thickness: 1, color: rimColor)

            // Crisp 1-px cardinal tick marks
            let tickOuter = max(2, r - 2)
            let tickInner = max(1, r - 5)
            let tickCol = engaged ? EBTheme.hexBorder : EBTheme.hexDim
            c.drawLine(x0: cx, y0: cy - tickOuter, x1: cx, y1: cy - tickInner, thickness: 1, color: tickCol)
            c.drawLine(x0: cx, y0: cy + tickInner, x1: cx, y1: cy + tickOuter, thickness: 1, color: tickCol)
            c.drawLine(x0: cx - tickOuter, y0: cy, x1: cx - tickInner, y1: cy, thickness: 1, color: tickCol)
            c.drawLine(x0: cx + tickInner, y0: cy, x1: cx + tickOuter, y1: cy, thickness: 1, color: tickCol)

            // Thumb cap coordinates in pixel space
            let travelPx = maxTravel * min(sx, sy)
            let kx = cx + Int((stickOffset.x * travelPx).rounded())
            let ky = cy + Int((stickOffset.y * travelPx).rounded())
            let kr = max(4, Int((knobRadius * min(sx, sy)).rounded()))

            // Pixelated stalk connecting (0,0) origin to deflected cap
            if hypot(stickOffset.x, stickOffset.y) > 0.08 {
                c.drawLine(x0: cx, y0: cy, x1: kx, y1: ky, thickness: max(2, kr / 2), color: EBTheme.hexBg)
            }

            // Pixelated thumb cap + cream/gold pixel rim + dark concave dimple
            let capFill = (engaged || highlightRun) ? EBTheme.hexPanelHi : EBTheme.hexPanel
            let capRim = highlightRun ? EBTheme.hexAccent : (engaged ? EBTheme.hexBorder : EBTheme.hexDim)
            c.fillCircle(cx: kx, cy: ky, r: kr + 1, color: EBTheme.hexBarBg)
            c.fillCircle(cx: kx, cy: ky, r: kr, color: capFill)
            c.strokeCircle(cx: kx, cy: ky, r: kr, thickness: 1, color: capRim)

            let innerR = max(2, (kr * 55) / 100)
            c.fillCircle(cx: kx, cy: ky, r: innerR, color: EBTheme.hexBg)
            c.strokeCircle(cx: kx, cy: ky, r: innerR, thickness: 1, color: EBTheme.hexDim)

            if let cg = c.makeCGImage() {
                ctx.interpolationQuality = .none
                UIImage(cgImage: cg).draw(in: rect)
            }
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

/// Pixel-art EarthBound utility button rendered with EarthBound's real ROM pixel font & stepped pixel corners.
struct DeckPillButton: View {
    let title: String
    let icon: EBPixelIcon
    let active: Bool
    let pixelSize: CGFloat
    let action: () -> Void

    init(_ title: String, icon: EBPixelIcon, active: Bool = false, pixelSize: CGFloat = 1.6, action: @escaping () -> Void) {
        self.title = title
        self.icon = icon
        self.active = active
        self.pixelSize = pixelSize
        self.action = action
    }

    var body: some View {
        let font = EBPixelFont.shared
        Button {
            action()
        } label: {
            EBPixelSurface(pixelSize: pixelSize, fontRevision: font.revision) { c in
                let bg = active ? EBTheme.hexPanelHi : EBTheme.hexPanel
                let border = active ? EBTheme.hexAccent : EBTheme.hexBorder
                let fg = active ? EBTheme.hexAccent : EBTheme.hexText
                c.panel(0, 0, c.width, c.height, bg: bg, border: border, doubleEdge: false)

                let textW = font.measure(title, scale: 1)
                let gap = 3
                let showIcon = (icon.width + gap + textW + 6) <= c.width
                let totalW = showIcon ? (icon.width + gap + textW) : textW
                let startX = max(2, (c.width - totalW) / 2)

                if showIcon {
                    let iy = max(2, (c.height - icon.height) / 2)
                    c.drawIcon(icon, x: startX, y: iy, color: fg, shadow: nil)
                }
                let tx = showIcon ? (startX + icon.width + gap) : startX
                let ty = max(1, (c.height - font.lineHeight) / 2)
                font.draw(title, at: tx, y: ty, color: fg, shadow: nil, scale: 1, into: &c)
            }
        }
        .buttonStyle(.plain)
    }
}

/// Square pixel-art EarthBound icon button (`⇅`, `•••`).
struct EBIconButton: View {
    let icon: EBPixelIcon
    let accessibilityLabel: String
    let pixelSize: CGFloat
    let action: () -> Void

    init(icon: EBPixelIcon, accessibilityLabel: String, pixelSize: CGFloat = 1.6, action: @escaping () -> Void) {
        self.icon = icon
        self.accessibilityLabel = accessibilityLabel
        self.pixelSize = pixelSize
        self.action = action
    }

    var body: some View {
        Button {
            action()
        } label: {
            EBPixelSurface(pixelSize: pixelSize, fontRevision: 0) { c in
                c.panel(0, 0, c.width, c.height, bg: EBTheme.hexPanel, border: EBTheme.hexBorder, doubleEdge: false)
                let ix = max(2, (c.width - icon.width) / 2)
                let iy = max(2, (c.height - icon.height) / 2)
                c.drawIcon(icon, x: ix, y: iy, color: EBTheme.hexText, shadow: nil)
            }
        }
        .buttonStyle(.plain)
        .accessibilityLabel(accessibilityLabel)
    }
}

/// Multi-touch UIKit action pad rendered strictly on an integer pixel grid with EarthBound's real ROM font
/// and stepped double-bevel window borders. Includes a 75 ms hold floor so quick taps register cleanly at 60 Hz.
struct DeckMomentaryButton: UIViewRepresentable {
    let title: String
    var subtitle: String? = nil
    let accent: Bool
    let isCompact: Bool
    var rounded: Bool = false
    let onChange: (Bool) -> Void

    func makeUIView(context: Context) -> MomentaryUIView {
        let v = MomentaryUIView()
        v.title = title
        v.subtitle = subtitle
        v.accent = accent
        v.isCompact = isCompact
        v.rounded = rounded
        v.fontRevision = EBPixelFont.shared.revision
        v.onChange = onChange
        return v
    }

    func updateUIView(_ uiView: MomentaryUIView, context: Context) {
        let rev = EBPixelFont.shared.revision
        let changed = uiView.title != title
            || uiView.subtitle != subtitle
            || uiView.accent != accent
            || uiView.isCompact != isCompact
            || uiView.rounded != rounded
            || uiView.fontRevision != rev
        uiView.title = title
        uiView.subtitle = subtitle
        uiView.accent = accent
        uiView.isCompact = isCompact
        uiView.rounded = rounded
        uiView.fontRevision = rev
        uiView.onChange = onChange
        if changed {
            uiView.setNeedsDisplay()
        }
    }

    final class MomentaryUIView: UIView {
        var title = ""
        var subtitle: String?
        var accent = false
        var isCompact = false
        var rounded = false
        var fontRevision = 0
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
            guard let ctx = UIGraphicsGetCurrentContext(), rect.width > 4, rect.height > 4 else { return }

            // Match the exact pixel grid and crisp single-stroke 2x ROM font of Bash / Goods / PSI / Defend
            let pixelSize: CGFloat = 1.25
            let pw = max(12, Int((rect.width / pixelSize).rounded()))
            let ph = max(12, Int((rect.height / pixelSize).rounded()))

            let fillHex = isDown ? EBTheme.hexPanelHi : EBTheme.hexPanel
            let borderHex = (accent || isDown) ? EBTheme.hexAccent : EBTheme.hexBorder
            let titleHex: UInt32 = accent
                ? (isDown ? EBTheme.hexBright : EBTheme.hexAccent)
                : (isDown ? EBTheme.hexAccent : EBTheme.hexText)
            let subHex: UInt32 = accent
                ? (isDown ? EBTheme.hexAccent : EBTheme.hexBorder)
                : (isDown ? EBTheme.hexBorder : EBTheme.hexDim)

            var c = EBPixelCanvas(width: pw, height: ph)
            let customRadius: Int? = rounded ? max(16, min(26, min(pw, ph) / 3)) : nil
            c.panel(0, 0, pw, ph, bg: fillHex, border: borderHex, doubleEdge: false, cornerRadius: customRadius)

            let font = EBPixelFont.shared
            let canDouble = ph >= 32 && (font.measure(title, scale: 2) + 12) <= pw
            let titleScale = canDouble ? 2 : 1
            let titleW = font.measure(title, scale: titleScale)
            let titleH = font.lineHeight * titleScale

            if let sub = subtitle, !sub.isEmpty, ph >= (titleH + font.lineHeight + 8) {
                let subW = font.measure(sub, scale: 1)
                let subH = font.lineHeight
                let gap = 2
                let totalH = titleH + gap + subH
                let topY = max(2, (ph - totalH) / 2)
                font.draw(title, at: max(3, (pw - titleW) / 2), y: topY, color: titleHex, shadow: nil, scale: titleScale, into: &c)
                font.draw(sub, at: max(3, (pw - subW) / 2), y: topY + titleH + gap, color: subHex, shadow: nil, scale: 1, into: &c)
            } else {
                let topY = max(2, (ph - titleH) / 2)
                font.draw(title, at: max(3, (pw - titleW) / 2), y: topY, color: titleHex, shadow: nil, scale: titleScale, into: &c)
            }

            if let cg = c.makeCGImage() {
                ctx.interpolationQuality = .none
                UIImage(cgImage: cg).draw(in: rect)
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

/// Ultra-slim zero-overlap pixelated EarthBound bottom rail for closed-screen / compact landscape.
/// Sits strictly inside the natural letterbox strip below the full-width 16:9 game screen;
/// movement is handled directly via touch + hold anywhere on the game screen, freeing the
/// entire rail for generous pixelated utility toggles and Back / Talk buttons.
struct CompactLandscapeRail: View {
    let controllerOnly: Bool
    let controllerName: String?
    let isAutoRun: Bool
    let isFastForward: Bool
    let companionOpen: Bool
    let leadingInset: CGFloat
    let trailingInset: CGFloat
    let onHoldButton: (EBButton, Bool) -> Void
    let onPulseButton: (EBButton) -> Void
    let onToggleFastForward: () -> Void
    let onToggleCompanion: () -> Void
    let onOpenMenu: () -> Void

    var body: some View {
        Group {
            if controllerOnly {
                HStack(spacing: 8) {
                    DeckPillButton(
                        companionOpen ? "Game" : "Companion",
                        icon: companionOpen ? .game : .companion,
                        active: companionOpen
                    ) {
                        onToggleCompanion()
                    }
                    .frame(width: 118)

                    DeckPillButton("Run", icon: .run, active: isAutoRun) {
                        onPulseButton(.L)
                    }
                    .frame(width: 74)

                    DeckPillButton("FF", icon: .ff, active: isFastForward) {
                        onToggleFastForward()
                    }
                    .frame(width: 60)

                    Spacer(minLength: 8)

                    if let name = controllerName {
                        Label(name, systemImage: "gamecontroller.fill")
                            .font(.system(size: 10, weight: .semibold))
                            .foregroundStyle(EBTheme.accent)
                            .lineLimit(1)
                    }

                    EBIconButton(icon: .more, accessibilityLabel: "Options") {
                        onOpenMenu()
                    }
                    .frame(width: 36, height: 28)
                }
                .padding(.vertical, 6)
            } else {
                GeometryReader { geo in
                    let h = geo.size.height
                    let w = geo.size.width
                    let gap: CGFloat = 10
                    let actionsW: CGFloat = round(w * 0.50)

                    HStack(spacing: gap) {
                        // Left half: expanded 2-row pixelated EarthBound utility buttons
                        VStack(spacing: 5) {
                            HStack(spacing: 5) {
                                DeckPillButton(
                                    companionOpen ? "Game" : "Companion",
                                    icon: companionOpen ? .game : .companion,
                                    active: companionOpen
                                ) {
                                    onToggleCompanion()
                                }
                                DeckPillButton("Run", icon: .run, active: isAutoRun) {
                                    onPulseButton(.L)
                                }
                                .frame(width: max(84, w * 0.14))
                            }
                            .frame(maxHeight: .infinity)

                            HStack(spacing: 5) {
                                DeckPillButton("Menu", icon: .menu, active: false) {
                                    onPulseButton(.start)
                                }
                                DeckPillButton("FF", icon: .ff, active: isFastForward) {
                                    onToggleFastForward()
                                }
                                .frame(width: max(64, w * 0.11))
                                EBIconButton(icon: .more, accessibilityLabel: "Options") {
                                    onOpenMenu()
                                }
                                .frame(width: max(46, w * 0.08))
                            }
                            .frame(maxHeight: .infinity)
                        }
                        .frame(maxWidth: .infinity, maxHeight: h)

                        // Right half: generous pixelated Back / Run + rounded Talk / OK action pads
                        HStack(spacing: 8) {
                            DeckMomentaryButton(title: "Back / Run", subtitle: "Cancel", accent: false, isCompact: true) { down in
                                onHoldButton(.B, down)
                            }
                            .frame(width: round(actionsW * 0.45), height: h)

                            DeckMomentaryButton(title: "Talk / OK", subtitle: "Check", accent: true, isCompact: true, rounded: true) { down in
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
        .background(EBCheckerBackground())
    }
}
