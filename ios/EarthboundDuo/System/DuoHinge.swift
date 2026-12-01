import Foundation
import Observation
import SwiftUI
import UIKit

/// Hardware & display geometry helpers for iPhone Duo (`iPhone19,4`) and ordinary iPhones/iPads.
enum DuoDevice {
    static var folds: Bool {
        var info = utsname()
        uname(&info)
        let machine = withUnsafeBytes(of: &info.machine) {
            String(decoding: $0.prefix { $0 != 0 }, as: UTF8.self)
        }
        let model = ProcessInfo.processInfo.environment["SIMULATOR_MODEL_IDENTIFIER"] ?? machine
        return model == "iPhone19,4" || UserDefaults.standard.bool(forKey: "seenBigScreen")
    }

    /// Shorter dimension below which a folding phone is on its cover display.
    static let coverLimit: CGFloat = 520

    static func isCover(_ size: CGSize) -> Bool {
        folds && min(size.width, size.height) < coverLimit
    }

    static func recordScreenSize(_ size: CGSize) {
        if min(size.width, size.height) >= coverLimit {
            UserDefaults.standard.set(true, forKey: "seenBigScreen")
        }
    }
}

enum HingeStatus: String {
    case closed
    case partiallyOpen
    case fullyOpen
    case unknown
}

@Observable
final class HingeObserver {
    var available = false
    var angleDegrees: Double? = nil
    var status: HingeStatus = .unknown

    /// True when the phone is folded into a Nintendo DS–like clamshell angle.
    var isClamshell: Bool {
        guard status == .partiallyOpen else { return false }
        guard let angle = angleDegrees else { return true }
        return angle >= 45 && angle <= 165
    }

    func update(available: Bool, angleDegrees: Double?, status: HingeStatus) {
        self.available = available
        self.angleDegrees = angleDegrees
        self.status = status
    }
}

/// Invisible UIKit host view that attaches `UIHingeInteraction` (iOS 27.1+) and feeds `HingeObserver`.
/// Supports `-DuoHingeOverride <degrees>` launch argument for Simulator testing.
struct HingeSensorView: UIViewRepresentable {
    let observer: HingeObserver

    func makeUIView(context: Context) -> HingeHostUIView {
        let view = HingeHostUIView()
        view.isUserInteractionEnabled = false
        view.backgroundColor = .clear
        view.attach(observer: observer)
        return view
    }

    func updateUIView(_ uiView: HingeHostUIView, context: Context) {}

    final class HingeHostUIView: UIView {
        private var interactionHolder: AnyObject?
        private weak var observer: HingeObserver?

        func attach(observer: HingeObserver) {
            self.observer = observer
            let defaults = UserDefaults.standard
            if defaults.object(forKey: "DuoHingeOverride") != nil {
                let deg = min(180.0, max(0.0, defaults.double(forKey: "DuoHingeOverride")))
                let status: HingeStatus = deg <= 1.5 ? .closed : deg >= 179.0 ? .fullyOpen : .partiallyOpen
                DispatchQueue.main.async {
                    observer.update(available: true, angleDegrees: deg, status: status)
                }
                return
            }

            #if compiler(>=6.0)
            if #available(iOS 27.1, *) {
                let interaction = UIHingeInteraction { [weak observer] _, update in
                    guard let observer else { return }
                    guard let hinge = update.hinge else {
                        observer.update(available: false, angleDegrees: nil, status: .unknown)
                        return
                    }
                    let raw = Double(hinge.angle)
                    let degrees = raw > 2 * .pi + 0.01 ? raw : raw * 180.0 / .pi
                    let status: HingeStatus
                    switch hinge.status {
                    case .closed: status = .closed
                    case .partiallyOpen: status = .partiallyOpen
                    case .fullyOpen: status = .fullyOpen
                    default: status = .unknown
                    }
                    observer.update(available: true, angleDegrees: degrees, status: status)
                }
                interactionHolder = interaction
                addInteraction(interaction)
            }
            #endif
        }
    }
}
