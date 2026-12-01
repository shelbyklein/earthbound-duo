import SwiftUI
import UIKit

/// Dedicated bottom-1/3 touch control deck:
/// - Left ~44%: smooth Thumb Glide Pad (8-way walking, pull out to sprint — no fake SNES cross).
/// - Right ~56%: clean RPG action controls (`Menu`, `Run`, `Bike`, hold `FF`, `•••` + generous `Back` and `Talk / OK` pads).
struct TouchControlDeck: View {
    let compact: Bool
    let onHoldButton: (EBButton, Bool) -> Void
    let onPulseButton: (EBButton) -> Void
    let onOpenMenu: () -> Void

    var body: some View {
        HStack(spacing: compact ? 8 : 12) {
            // Left: Smooth thumb glide zone
            BottomLeftMoveZone(
                onHoldButton: onHoldButton,
                onPassthroughTap: { _ in }
            )
            .frame(maxWidth: .infinity, maxHeight: .infinity)
            .layoutPriority(0.85)

            // Right: Clean RPG utility pills + generous Back & Talk/OK pads
            VStack(spacing: compact ? 6 : 8) {
                HStack(spacing: compact ? 5 : 6) {
                    DeckPillButton("Menu", icon: "line.3.horizontal") {
                        onPulseButton(.start)
                    }
                    DeckPillButton("Run", icon: "figure.run") {
                        onPulseButton(.L)
                    }
                    if !compact {
                        DeckPillButton("Bike", icon: "bicycle") {
                            onPulseButton(.Y)
                        }
                    }
                    DeckMomentaryButton(title: "FF", accent: false, isCompact: true) { down in
                        onHoldButton(.R, down)
                    }
                    .frame(width: compact ? 38 : 44)

                    Button {
                        onOpenMenu()
                    } label: {
                        Image(systemName: "ellipsis")
                            .font(.system(size: 13, weight: .bold))
                            .foregroundStyle(Color(white: 0.85))
                            .frame(width: compact ? 28 : 32, height: compact ? 26 : 30)
                            .background(Color.white.opacity(0.10), in: RoundedRectangle(cornerRadius: 8, style: .continuous))
                    }
                    .buttonStyle(.plain)
                }
                .frame(height: compact ? 26 : 30)

                HStack(spacing: compact ? 8 : 10) {
                    DeckMomentaryButton(title: "Back", subtitle: "Cancel", accent: false, isCompact: compact) { down in
                        onHoldButton(.B, down)
                    }
                    DeckMomentaryButton(title: "Talk / OK", subtitle: "Check", accent: true, isCompact: compact) { down in
                        onHoldButton(.A, down)
                    }
                }
                .frame(maxWidth: .infinity, maxHeight: .infinity)
            }
            .frame(maxWidth: .infinity, maxHeight: .infinity)
            .layoutPriority(1.15)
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

private struct DeckPillButton: View {
    let title: String
    let icon: String
    let action: () -> Void

    init(_ title: String, icon: String, action: @escaping () -> Void) {
        self.title = title
        self.icon = icon
        self.action = action
    }

    var body: some View {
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
            .foregroundStyle(Color(white: 0.90))
            .frame(maxWidth: .infinity, maxHeight: .infinity)
            .background(Color.white.opacity(0.10), in: RoundedRectangle(cornerRadius: 8, style: .continuous))
            .overlay(
                RoundedRectangle(cornerRadius: 8, style: .continuous)
                    .stroke(Color.white.opacity(0.14), lineWidth: 0.8)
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

        override func draw(_ rect: CGRect) {
            let corner: CGFloat = subtitle == nil ? 8 : 16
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

            let titleFont = UIFont.systemFont(ofSize: subtitle == nil ? 11 : (isCompact ? 15 : 17), weight: .bold)
            let titleAttrs: [NSAttributedString.Key: Any] = [.font: titleFont, .foregroundColor: fg]
            let titleStr = title as NSString
            let tSize = titleStr.size(withAttributes: titleAttrs)

            if let sub = subtitle, rect.height >= 54 {
                let subFont = UIFont.systemFont(ofSize: isCompact ? 10 : 11, weight: .medium)
                let subColor = isDown && accent ? UIColor.black.withAlphaComponent(0.7) : fg.withAlphaComponent(0.65)
                let subAttrs: [NSAttributedString.Key: Any] = [.font: subFont, .foregroundColor: subColor]
                let subStr = sub as NSString
                let sSize = subStr.size(withAttributes: subAttrs)
                let totalH = tSize.height + sSize.height + 2
                let topY = rect.midY - totalH * 0.5
                titleStr.draw(at: CGPoint(x: rect.midX - tSize.width * 0.5, y: topY), withAttributes: titleAttrs)
                subStr.draw(at: CGPoint(x: rect.midX - sSize.width * 0.5, y: topY + tSize.height + 2), withAttributes: subAttrs)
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
