import SwiftUI
import UniformTypeIdentifiers

struct RootView: View {
    @Bindable var session: EmulatorSession
    @Environment(\.scenePhase) private var scenePhase

    @State private var coverFocusCompanion = false
    @State private var showCompactCompanion = false
    @State private var raUsername = ""
    @State private var raPassword = ""

    var body: some View {
        GeometryReader { geo in
            // Test switches matching DuoPixel:
            // -EarthboundDuoCover 1 forces cover screen layout
            // -EarthboundDuoPreview 1 simulates inner display (669x951 portrait DS clamshell)
            // -EarthboundDuoPreviewSize WxH simulates any custom screen size (e.g. 951x669)
            let forcedCover = UserDefaults.standard.bool(forKey: "EarthboundDuoCover")
            let preview = UserDefaults.standard.bool(forKey: "EarthboundDuoPreview")
            let custom = UserDefaults.standard.string(forKey: "EarthboundDuoPreviewSize")?
                .split(separator: "x").compactMap { Double($0) }
            let isSimulatedSize = preview || custom?.count == 2
            let size: CGSize = custom?.count == 2
                ? CGSize(width: custom![0], height: custom![1])
                : preview ? CGSize(width: 669, height: 951) : geo.size
            let topInset: CGFloat = isSimulatedSize ? 0 : geo.safeAreaInsets.top
            let isCover = forcedCover || DuoDevice.isCover(size)
            let isLandscape = size.width > size.height
            let isUnfoldedInner = !isCover && min(size.width, size.height) >= DuoDevice.coverLimit
            let isCompactLandscape = !isUnfoldedInner && isLandscape
            let isCompanionVisible = !isCompactLandscape || showCompactCompanion || session.bottomScreenKind == .keyboard
            let targetTopExtra = desiredTopExtraColumns(
                size: size,
                topInset: topInset,
                isUnfoldedInner: isUnfoldedInner,
                isLandscape: isLandscape
            )

            ZStack {
                Color.black.ignoresSafeArea()

                HingeSensorView(observer: session.hinge)
                    .frame(width: 1, height: 1)
                    .allowsHitTesting(false)

                if !session.isRunning {
                    RomPickerView(session: session, compact: isCover || size.width < 460)
                        .padding(.top, topInset)
                } else if isUnfoldedInner && !isLandscape {
                    // iPhone Duo Unfolded Portrait / Clamshell — Nintendo DS layout
                    unfoldedPortraitLayout(size: size, topInset: topInset)
                } else if isUnfoldedInner && isLandscape {
                    // iPhone Duo Unfolded Landscape — side-by-side book layout
                    unfoldedLandscapeLayout(size: size, topInset: topInset)
                } else if isLandscape {
                    // Cover screen or slab iPhone in landscape: zero-overlap full-width game + slim bottom rail
                    compactLandscapeLayout(
                        size: size,
                        leadingInset: isSimulatedSize ? 0 : geo.safeAreaInsets.leading,
                        trailingInset: isSimulatedSize ? 0 : geo.safeAreaInsets.trailing
                    )
                } else {
                    // Cover screen or slab iPhone in portrait
                    compactPortraitLayout(size: size, topInset: topInset)
                }

                if let banner = session.statusBanner {
                    VStack {
                        Text(banner)
                            .font(.system(size: 13, weight: .semibold))
                            .foregroundStyle(.white)
                            .padding(.horizontal, 14)
                            .padding(.vertical, 8)
                            .background(.ultraThinMaterial, in: Capsule())
                            .overlay(Capsule().stroke(Color.white.opacity(0.2), lineWidth: 1))
                            .padding(.top, max(12, topInset + 4))
                        Spacer()
                    }
                    .transition(.move(edge: .top).combined(with: .opacity))
                    .allowsHitTesting(false)
                }
            }
            .frame(width: size.width, height: size.height)
            .scaleEffect(isSimulatedSize
                         ? min(geo.size.width / size.width, geo.size.height / size.height)
                         : 1.0)
            .frame(width: geo.size.width, height: geo.size.height)
            .onChange(of: geo.size, initial: true) { _, newSize in
                DuoDevice.recordScreenSize(newSize)
            }
            .onChange(of: isCompanionVisible, initial: true) { _, visible in
                session.bridge.setCompanionVisible(visible)
            }
            .onChange(of: targetTopExtra, initial: true) { _, extra in
                session.bridge.setTopExtraColumns(extra)
            }
        }
        .ignoresSafeArea()
        .background(Color.black.ignoresSafeArea())
        .statusBarHidden()
        .persistentSystemOverlays(.hidden)
        .defersSystemGestures(on: .all)
        .onChange(of: scenePhase) { _, phase in
            session.handleScenePhase(phase)
        }
        .sheet(item: activeSheetBinding) { sheet in
            switch sheet {
            case .romPicker:
                DocumentPickerSheet(
                    contentTypes: DocumentPickerSheet.romContentTypes,
                    onPick: { url in
                        session.presentRomPicker = false
                        session.importAndStartROM(from: url)
                    },
                    onCancel: {
                        session.presentRomPicker = false
                    }
                )
                .ignoresSafeArea()
            case .saveImporter:
                DocumentPickerSheet(
                    contentTypes: DocumentPickerSheet.saveContentTypes,
                    onPick: { url in
                        session.presentSaveImporter = false
                        session.importBatterySave(from: url)
                    },
                    onCancel: {
                        session.presentSaveImporter = false
                    }
                )
                .ignoresSafeArea()
            case .raLogin:
                retroAchievementsSheet
            case .quickMenu:
                quickMenuSheet
            }
        }
    }

    private enum ActiveSheet: Identifiable {
        case romPicker
        case saveImporter
        case raLogin
        case quickMenu

        var id: Int { hashValue }
    }

    private var activeSheetBinding: Binding<ActiveSheet?> {
        Binding(
            get: {
                if session.presentRomPicker { return .romPicker }
                if session.presentSaveImporter { return .saveImporter }
                if session.presentRALogin { return .raLogin }
                if session.presentQuickMenu { return .quickMenu }
                return nil
            },
            set: { newValue in
                if newValue == nil {
                    session.presentRomPicker = false
                    session.presentSaveImporter = false
                    session.presentRALogin = false
                    session.presentQuickMenu = false
                }
            }
        )
    }

    /// True when the dedicated bottom 1/3 touch control deck should be reserved below the companion.
    private var showBottomTouchDeck: Bool {
        session.directTouchEnabled && !session.gamepad.hasPhysicalController
    }

    /// Hinge seam spacing and inner corner radius for unfolded dual-screen layouts,
    /// mirroring the iPhone Duo's outer hardware corners across the center fold.
    private let duoHingeGap: CGFloat = 18
    private let duoHingeRadius: CGFloat = 26

    /// Computes exact square-pixel SNES widescreen extra columns (0..96 → 256..448 × 224)
    /// so the game matches the exact aspect ratio of the top half when the Duo is unfolded.
    private func desiredTopExtraColumns(
        size: CGSize,
        topInset: CGFloat,
        isUnfoldedInner: Bool,
        isLandscape: Bool
    ) -> Int {
        guard isUnfoldedInner else {
            return 72
        }
        let stripH: CGFloat = showBottomTouchDeck ? 0 : 24
        let gameW: CGFloat
        let gameH: CGFloat
        if !isLandscape {
            let upperH = floor((size.height - duoHingeGap) * 0.5)
            let lowerH = size.height - duoHingeGap - upperH
            gameW = size.width
            if session.swapScreens {
                let deckH = showBottomTouchDeck ? round(min(152, max(126, lowerH * 0.30))) : 0
                gameH = max(120, lowerH - deckH)
            } else {
                gameH = max(120, upperH - topInset - stripH)
            }
        } else {
            let halfW = floor((size.width - duoHingeGap) * 0.5)
            gameW = max(120, session.swapScreens ? (size.width - duoHingeGap - halfW) : halfW)
            let padH: CGFloat = session.showTouchPad ? 156 : 0
            gameH = max(120, size.height - topInset - stripH - padH)
        }
        let aspect = gameW / gameH
        let targetW = Int((224.0 * aspect).rounded())
        return max(0, min(96, (targetW - 256) / 2))
    }

    // MARK: - Unfolded Duo Portrait / Clamshell (50/50 Framed Dual-Screen Hinge)

    @ViewBuilder
    private func unfoldedPortraitLayout(size: CGSize, topInset: CGFloat) -> some View {
        let upperH = floor((size.height - duoHingeGap) * 0.5)
        let lowerH = size.height - duoHingeGap - upperH
        let stripH: CGFloat = showBottomTouchDeck ? 0 : 24
        let upperClip = UnevenRoundedRectangle(
            topLeadingRadius: 0,
            bottomLeadingRadius: duoHingeRadius,
            bottomTrailingRadius: duoHingeRadius,
            topTrailingRadius: 0,
            style: .continuous
        )
        let lowerClip = UnevenRoundedRectangle(
            topLeadingRadius: duoHingeRadius,
            bottomLeadingRadius: 0,
            bottomTrailingRadius: 0,
            topTrailingRadius: duoHingeRadius,
            style: .continuous
        )

        if session.swapScreens {
            // Companion (+ utility bar above it) fills the upper rounded screen; lower rounded screen holds Game + Deck.
            VStack(spacing: 0) {
                VStack(spacing: 0) {
                    if showBottomTouchDeck {
                        utilityBarView(compact: false, topPad: max(8, topInset + 4))
                            .frame(width: size.width)
                    }
                    ZStack {
                        EBTheme.bg
                        bottomScreenView
                            .padding(.top, showBottomTouchDeck ? 0 : topInset)
                            .padding(.bottom, 6)
                            .frame(maxWidth: .infinity, maxHeight: .infinity)
                    }
                    if stripH > 0 {
                        hingeControlStrip(compact: false)
                            .frame(width: size.width, height: stripH)
                    }
                }
                .frame(width: size.width, height: upperH)
                .clipShape(upperClip)

                Color.black
                    .frame(width: size.width, height: duoHingeGap)

                swappedLowerGamePane(size: CGSize(width: size.width, height: lowerH), compact: false)
                    .clipShape(lowerClip)
            }
            .background(Color.black)
        } else {
            // Game fills the upper rounded screen at its exact square-pixel aspect ratio;
            // lower rounded screen holds utility bar above full-bleed Companion + pixelated thumb control deck.
            VStack(spacing: 0) {
                VStack(spacing: 0) {
                    topScreenContainer
                        .padding(.top, topInset)
                        .frame(maxWidth: .infinity, maxHeight: .infinity)
                    if stripH > 0 {
                        hingeControlStrip(compact: false)
                            .frame(width: size.width, height: stripH)
                    }
                }
                .frame(width: size.width, height: upperH)
                .background(Color.black)
                .clipShape(upperClip)

                Color.black
                    .frame(width: size.width, height: duoHingeGap)

                bottomPaneContainer(size: CGSize(width: size.width, height: lowerH), compact: false, topPad: 10)
                    .clipShape(lowerClip)
            }
            .background(Color.black)
        }
    }

    @ViewBuilder
    private func swappedLowerGamePane(size: CGSize, compact: Bool) -> some View {
        if showBottomTouchDeck {
            let deckH = round(min(152, max(126, size.height * 0.30)))
            let gameH = max(120, size.height - deckH)
            VStack(spacing: 0) {
                topScreenContainer
                    .frame(width: size.width, height: gameH)
                    .background(Color.black)
                deckView(compact: compact)
                    .frame(width: size.width, height: deckH)
            }
            .frame(width: size.width, height: size.height)
        } else if session.showTouchPad {
            let flankW = max(116, min(142, size.width * 0.20))
            ZStack {
                Color.black
                HStack(spacing: 4) {
                    leftFlankControls(width: flankW)
                    topScreenContainer
                        .frame(maxWidth: .infinity, maxHeight: .infinity)
                    rightFlankControls(width: flankW)
                }
                .padding(.horizontal, 6)
                .padding(.vertical, 4)
            }
            .frame(width: size.width, height: size.height)
        } else {
            topScreenContainer
                .frame(width: size.width, height: size.height)
                .background(Color.black)
        }
    }

    @ViewBuilder
    private func utilityBarView(compact: Bool, topPad: CGFloat = 0) -> some View {
        TouchUtilityBar(
            compact: compact,
            topPad: topPad,
            isAutoRun: session.isAutoRun,
            isFastForward: session.isFastForward,
            onPulseButton: { btn in
                session.gamepad.pulseButton(btn)
            },
            onToggleFastForward: {
                session.toggleFastForward()
            },
            onSwapScreens: {
                session.swapScreens.toggle()
                session.noteInputActivity()
            },
            onOpenMenu: {
                session.presentQuickMenu = true
            }
        )
    }

    @ViewBuilder
    private func deckView(compact: Bool) -> some View {
        TouchControlDeck(
            compact: compact,
            showStick: session.controlMode == .hybrid,
            isAutoRun: session.isAutoRun,
            onHoldButton: { btn, down in
                session.gamepad.setButton(btn, down: down)
            }
        )
    }

    @ViewBuilder
    private func bottomPaneContainer(size: CGSize, compact: Bool, topPad: CGFloat = 0) -> some View {
        if showBottomTouchDeck {
            let barH: CGFloat = compact ? (38 + max(0, topPad - 5)) : (38 + max(6, topPad))
            let deckH = compact
                ? round(min(136, max(108, (size.height - barH) * 0.30)))
                : round(min(156, max(134, (size.height - barH) * 0.34)))
            let compH = max(120, size.height - barH - deckH)

            VStack(spacing: 0) {
                utilityBarView(compact: compact, topPad: topPad)
                    .frame(width: size.width, height: barH)

                ZStack {
                    EBTheme.bg
                    bottomScreenView
                        .frame(maxWidth: .infinity, maxHeight: .infinity)
                }
                .frame(width: size.width, height: compH)

                deckView(compact: compact)
                    .frame(width: size.width, height: deckH)
            }
            .frame(width: size.width, height: size.height)
        } else {
            ZStack {
                EBTheme.bg

                if session.showTouchPad {
                    let flankW = max(116, min(142, size.width * 0.20))
                    HStack(spacing: 4) {
                        leftFlankControls(width: flankW)
                        bottomScreenView
                            .padding(.top, topPad)
                            .frame(maxWidth: .infinity, maxHeight: .infinity)
                        rightFlankControls(width: flankW)
                    }
                    .padding(.horizontal, 6)
                    .padding(.vertical, 4)
                } else {
                    bottomScreenView
                        .padding(.top, topPad)
                        .frame(maxWidth: .infinity, maxHeight: .infinity)
                }
            }
            .frame(width: size.width, height: size.height)
        }
    }

    // MARK: - Unfolded Duo Landscape (50/50 Framed Book Split — Swaps Left/Right when swapScreens is ON)

    @ViewBuilder
    private func unfoldedLandscapeLayout(size: CGSize, topInset: CGFloat) -> some View {
        let leftW = floor((size.width - duoHingeGap) * 0.5)
        let rightW = size.width - duoHingeGap - leftW
        let leftClip = UnevenRoundedRectangle(
            topLeadingRadius: 0,
            bottomLeadingRadius: 0,
            bottomTrailingRadius: duoHingeRadius,
            topTrailingRadius: duoHingeRadius,
            style: .continuous
        )
        let rightClip = UnevenRoundedRectangle(
            topLeadingRadius: duoHingeRadius,
            bottomLeadingRadius: duoHingeRadius,
            bottomTrailingRadius: 0,
            topTrailingRadius: 0,
            style: .continuous
        )

        let gameW = session.swapScreens ? rightW : leftW
        let compW = session.swapScreens ? leftW : rightW

        let gameColumn = VStack(spacing: 0) {
            if !showBottomTouchDeck {
                hingeControlStrip(compact: false)
                    .padding(.top, topInset)
                    .frame(height: 24 + topInset)
            }
            topScreenContainer
                .padding(.top, showBottomTouchDeck ? topInset : 0)
                .frame(maxWidth: .infinity, maxHeight: .infinity)
            if session.showTouchPad {
                compactBottomGamepadRow(height: 150)
                    .padding(.horizontal, 8)
                    .padding(.bottom, 6)
            }
        }
        .frame(width: gameW, height: size.height)
        .background(Color.black)

        let companionColumn = Group {
            if showBottomTouchDeck {
                let barTopPad = max(5, topInset + 2)
                let barH = 33 + barTopPad
                let deckH = round(min(138, max(112, (size.height - barH) * 0.28)))
                let compH = max(120, size.height - barH - deckH)

                VStack(spacing: 0) {
                    utilityBarView(compact: true, topPad: barTopPad)
                        .frame(width: compW, height: barH)

                    ZStack {
                        EBTheme.bg
                        bottomScreenView
                            .frame(maxWidth: .infinity, maxHeight: .infinity)
                    }
                    .frame(width: compW, height: compH)

                    deckView(compact: true)
                        .frame(width: compW, height: deckH)
                }
                .frame(width: compW, height: size.height)
            } else {
                ZStack {
                    EBTheme.bg
                    bottomScreenView
                        .frame(maxWidth: .infinity, maxHeight: .infinity)
                }
                .frame(width: compW, height: size.height)
            }
        }

        HStack(spacing: 0) {
            if session.swapScreens {
                companionColumn
                    .clipShape(leftClip)
                Color.black
                    .frame(width: duoHingeGap, height: size.height)
                gameColumn
                    .clipShape(rightClip)
            } else {
                gameColumn
                    .clipShape(leftClip)
                Color.black
                    .frame(width: duoHingeGap, height: size.height)
                companionColumn
                    .clipShape(rightClip)
            }
        }
        .background(Color.black)
    }

    // MARK: - Cover Screen / Slab iPhone (Portrait)

    @ViewBuilder
    private func compactPortraitLayout(size: CGSize, topInset: CGFloat) -> some View {
        let naturalTopH = min(size.height * 0.38, size.width / session.topAspectRatio)
        let topRegionH = naturalTopH + topInset

        if showBottomTouchDeck {
            let remainingH = max(200, size.height - topRegionH)
            let barH: CGFloat = 38
            let deckH = round(min(132, max(106, (remainingH - barH) * 0.30)))
            let compH = max(120, remainingH - barH - deckH)

            VStack(spacing: 0) {
                if session.swapScreens {
                    let swapBarTopPad = max(5, topInset + 2)
                    let swapBarH = 33 + swapBarTopPad
                    let swapCompH = max(120, size.height - swapBarH - naturalTopH - deckH)

                    utilityBarView(compact: true, topPad: swapBarTopPad)
                        .frame(width: size.width, height: swapBarH)

                    ZStack {
                        EBTheme.bg
                        bottomScreenView
                            .frame(maxWidth: .infinity, maxHeight: .infinity)
                    }
                    .frame(width: size.width, height: swapCompH)

                    topScreenContainer
                        .frame(width: size.width, height: naturalTopH)
                        .background(Color.black)

                    deckView(compact: true)
                        .frame(width: size.width, height: deckH)
                } else {
                    topScreenContainer
                        .padding(.top, topInset)
                        .frame(width: size.width, height: topRegionH)
                        .background(Color.black)

                    utilityBarView(compact: true)
                        .frame(width: size.width, height: barH)

                    ZStack {
                        EBTheme.bg
                        bottomScreenView
                            .frame(maxWidth: .infinity, maxHeight: .infinity)
                    }
                    .frame(width: size.width, height: compH)

                    deckView(compact: true)
                        .frame(width: size.width, height: deckH)
                }
            }
        } else {
            VStack(spacing: 0) {
                if !session.swapScreens {
                    topScreenContainer
                        .padding(.top, topInset)
                        .frame(width: size.width, height: topRegionH)
                        .background(Color.black)
                } else {
                    ZStack {
                        Color(red: 0.05, green: 0.05, blue: 0.08)
                        bottomScreenView
                            .frame(maxWidth: .infinity, maxHeight: .infinity)
                    }
                    .padding(.top, topInset)
                    .frame(maxWidth: .infinity, maxHeight: .infinity)
                    .background(Color(red: 0.05, green: 0.05, blue: 0.08))
                }

                HStack(spacing: 8) {
                    if session.showTouchPad {
                        Button {
                            coverFocusCompanion.toggle()
                        } label: {
                            Label(coverFocusCompanion ? "Controls" : "Full Companion",
                                  systemImage: coverFocusCompanion ? "gamecontroller" : "rectangle.expand.vertical")
                                .font(.system(size: 11, weight: .semibold))
                                .foregroundStyle(.white)
                                .padding(.horizontal, 10)
                                .padding(.vertical, 4)
                                .background(Color.white.opacity(0.12), in: Capsule())
                        }
                        .buttonStyle(.plain)
                    }

                    Spacer()

                    if let name = session.gamepad.connectedControllerName {
                        Label(name, systemImage: "gamecontroller.fill")
                            .font(.system(size: 10, weight: .medium))
                            .foregroundStyle(Color(red: 0.96, green: 0.77, blue: 0.26))
                            .lineLimit(1)
                    }

                    Button {
                        session.swapScreens.toggle()
                    } label: {
                        Image(systemName: "arrow.up.arrow.down")
                            .font(.system(size: 12, weight: .bold))
                            .foregroundStyle(Color(white: 0.85))
                    }
                    .buttonStyle(.plain)

                    menuButton
                }
                .padding(.horizontal, 10)
                .frame(width: size.width, height: 28)
                .background(Color(red: 0.07, green: 0.07, blue: 0.10))

                if session.swapScreens {
                    topScreenContainer
                        .frame(width: size.width, height: naturalTopH)
                        .background(Color.black)
                } else {
                    ZStack {
                        Color(red: 0.05, green: 0.05, blue: 0.08)
                        bottomScreenView
                            .frame(maxWidth: .infinity, maxHeight: .infinity)
                    }
                    .frame(maxWidth: .infinity, maxHeight: .infinity)
                }

                if !coverFocusCompanion && session.showTouchPad {
                    compactBottomGamepadRow(height: min(172, size.height * 0.27))
                        .padding(.horizontal, 8)
                        .padding(.vertical, 6)
                        .background(Color(red: 0.07, green: 0.07, blue: 0.11))
                }
            }
        }
    }

    // MARK: - Cover Screen / Slab iPhone (Landscape — Zero-Overlap Game + Ultra-Slim Bottom Rail)

    @ViewBuilder
    private func compactLandscapeLayout(size: CGSize, leadingInset: CGFloat, trailingInset: CGFloat) -> some View {
        let controllerOnly = session.gamepad.hasPhysicalController || session.controlMode == .controllerOnly
        let companionVisible = showCompactCompanion || session.bottomScreenKind == .keyboard
        let naturalLeftover = floor(size.height - (size.width / session.topAspectRatio))
        let railH: CGFloat = controllerOnly
            ? max(38, min(48, naturalLeftover))
            : max(66, min(84, naturalLeftover))
        let stageH = max(160, size.height - railH)

        VStack(spacing: 0) {
            ZStack(alignment: .topTrailing) {
                topScreenContainer(holdJoystick: !controllerOnly)
                    .frame(width: size.width, height: stageH)
                    .background(Color.black)

                if companionVisible {
                    ZStack {
                        Color(red: 0.05, green: 0.05, blue: 0.08)
                        bottomScreenView
                            .frame(maxWidth: .infinity, maxHeight: .infinity)
                    }
                    .frame(width: size.width, height: stageH)
                    .transition(.opacity)

                    if session.bottomScreenKind != .keyboard {
                        DeckPillButton("Game", icon: .close, active: false) {
                            withAnimation(.easeInOut(duration: 0.16)) {
                                showCompactCompanion = false
                            }
                            session.noteInputActivity()
                        }
                        .frame(width: 78, height: 28)
                        .padding(.top, 8)
                        .padding(.trailing, max(10, trailingInset))
                    }
                }
            }
            .frame(width: size.width, height: stageH)

            CompactLandscapeRail(
                controllerOnly: controllerOnly,
                controllerName: session.gamepad.connectedControllerName,
                isAutoRun: session.isAutoRun,
                isFastForward: session.isFastForward,
                companionOpen: companionVisible,
                leadingInset: leadingInset,
                trailingInset: trailingInset,
                onHoldButton: { btn, down in
                    session.gamepad.setButton(btn, down: down)
                },
                onPulseButton: { btn in
                    session.gamepad.pulseButton(btn)
                },
                onToggleFastForward: {
                    session.toggleFastForward()
                },
                onToggleCompanion: {
                    withAnimation(.easeInOut(duration: 0.16)) {
                        showCompactCompanion.toggle()
                    }
                    session.noteInputActivity()
                },
                onOpenMenu: {
                    session.presentQuickMenu = true
                }
            )
            .frame(width: size.width, height: railH)
        }
        .frame(width: size.width, height: size.height)
    }

    // MARK: - Shared Screen & Control Subviews

    private var topScreenContainer: some View {
        topScreenContainer(holdJoystick: false)
    }

    private func topScreenContainer(holdJoystick: Bool) -> some View {
        ZStack {
            Color.black
            topScreenView
                .overlay {
                    if !holdJoystick && session.directTouchEnabled {
                        DirectTouchSurface(
                            bridge: session.bridge,
                            isFieldIdle: session.isFieldIdle,
                            isAutoRun: session.isAutoRun,
                            holdJoystickMode: false,
                            walkTarget: session.walkTarget,
                            onPulseButton: { btn in
                                session.gamepad.pulseButton(btn)
                            },
                            onInputActivity: {
                                session.noteInputActivity()
                            }
                        )
                    }
                }

            if holdJoystick {
                DirectTouchSurface(
                    bridge: session.bridge,
                    isFieldIdle: session.isFieldIdle,
                    isAutoRun: session.isAutoRun,
                    holdJoystickMode: true,
                    gameAspect: session.topAspectRatio,
                    walkTarget: session.walkTarget,
                    onHoldButton: { btn, down in
                        session.gamepad.setButton(btn, down: down)
                    },
                    onPulseButton: { btn in
                        session.gamepad.pulseButton(btn)
                    },
                    onInputActivity: {
                        session.noteInputActivity()
                    }
                )
            }
        }
    }

    private var topScreenView: some View {
        ScreenMetalView(
            bridge: session.bridge,
            kind: .top,
            crtFilter: session.crtFilter,
            crtFlags: session.crtFlags
        ) {
            session.noteInputActivity()
        }
        .aspectRatio(session.topAspectRatio, contentMode: .fit)
    }

    /// Dynamically sizes the engine's bottom Canvas to match this view's exact aspect ratio
    /// (zero black bars, 100% square pixels, zero stretching).
    private var bottomScreenView: some View {
        ScreenMetalView(bridge: session.bridge, kind: .bottom) {
            session.noteInputActivity()
        }
        .frame(maxWidth: .infinity, maxHeight: .infinity)
    }

    private func hingeControlStrip(compact: Bool) -> some View {
        HStack(spacing: compact ? 5 : 8) {
            if session.hinge.isClamshell, let deg = session.hinge.angleDegrees {
                Label("\(Int(deg.rounded()))°", systemImage: "laptopcomputer")
                    .font(.system(size: 10, weight: .semibold, design: .monospaced))
                    .foregroundStyle(Color(white: 0.6))
            }
            if let name = session.gamepad.connectedControllerName {
                Label(name, systemImage: "gamecontroller.fill")
                    .font(.system(size: 10, weight: .semibold))
                    .foregroundStyle(Color(red: 0.96, green: 0.77, blue: 0.26))
                    .lineLimit(1)
            }
            Spacer()
            Button {
                session.swapScreens.toggle()
                session.noteInputActivity()
            } label: {
                Label("Swap", systemImage: "arrow.up.arrow.down")
                    .font(.system(size: 10, weight: .semibold))
                    .foregroundStyle(Color(white: 0.85))
                    .padding(.horizontal, 8)
                    .padding(.vertical, 3)
                    .background(Color.white.opacity(0.10), in: Capsule())
            }
            .buttonStyle(.plain)

            Button {
                session.controlMode = .hybrid
                session.noteInputActivity()
            } label: {
                Label("Hybrid", systemImage: "dpad")
                    .font(.system(size: 10, weight: .semibold))
                    .foregroundStyle(Color(white: 0.85))
                    .padding(.horizontal, 9)
                    .padding(.vertical, 3)
                    .background(Color.white.opacity(0.10), in: Capsule())
            }
            .buttonStyle(.plain)

            menuButton
        }
        .padding(.horizontal, compact ? 8 : 12)
        .background(Color(red: 0.07, green: 0.07, blue: 0.11))
    }

    private var menuButton: some View {
        Button {
            session.presentQuickMenu = true
        } label: {
            Image(systemName: "ellipsis.circle.fill")
                .font(.system(size: 16))
                .foregroundStyle(Color(white: 0.82))
        }
        .buttonStyle(.plain)
    }

    private func leftFlankControls(width: CGFloat) -> some View {
        VStack(spacing: 10) {
            TouchPillButton("L", subtitle: "Run") { down in
                session.gamepad.setButton(.L, down: down)
            }
            .frame(height: 28)

            Spacer(minLength: 4)

            TouchDPadView { btn, down in
                session.gamepad.setButton(btn, down: down)
            }
            .frame(width: width - 8, height: width - 8)

            Spacer(minLength: 4)

            TouchPillButton("SELECT") { down in
                session.gamepad.setButton(.select, down: down)
            }
            .frame(height: 26)
        }
        .frame(width: width)
    }

    private func rightFlankControls(width: CGFloat) -> some View {
        VStack(spacing: 10) {
            TouchPillButton("R", subtitle: "FF") { down in
                session.gamepad.setButton(.R, down: down)
            }
            .frame(height: 28)

            Spacer(minLength: 4)

            TouchFaceButtonsView { btn, down in
                session.gamepad.setButton(btn, down: down)
            }
            .frame(width: width - 8, height: width - 8)

            Spacer(minLength: 4)

            TouchPillButton("START") { down in
                session.gamepad.setButton(.start, down: down)
            }
            .frame(height: 26)
        }
        .frame(width: width)
    }

    private func compactBottomGamepadRow(height: CGFloat) -> some View {
        let padSide = min(132, height - 26)
        return VStack(spacing: 6) {
            HStack(spacing: 12) {
                TouchPillButton("L", subtitle: "Run") { session.gamepad.setButton(.L, down: $0) }
                    .frame(width: 76, height: 24)
                Spacer()
                TouchPillButton("SELECT") { session.gamepad.setButton(.select, down: $0) }
                    .frame(width: 68, height: 24)
                TouchPillButton("START") { session.gamepad.setButton(.start, down: $0) }
                    .frame(width: 68, height: 24)
                Spacer()
                TouchPillButton("R", subtitle: "FF") { session.gamepad.setButton(.R, down: $0) }
                    .frame(width: 76, height: 24)
            }
            HStack {
                TouchDPadView { session.gamepad.setButton($0, down: $1) }
                    .frame(width: padSide, height: padSide)
                Spacer()
                TouchFaceButtonsView { session.gamepad.setButton($0, down: $1) }
                    .frame(width: padSide, height: padSide)
            }
        }
        .frame(height: height)
    }

    // MARK: - Sheets

    private var retroAchievementsSheet: some View {
        NavigationStack {
            Form {
                Section {
                    TextField("Username", text: $raUsername)
                        .textInputAutocapitalization(.never)
                        .autocorrectionDisabled()
                    SecureField("Password", text: $raPassword)
                } footer: {
                    Text("Use your retroachievements.org account. Your password is sent once to sign in and is never saved — only the login token is stored locally.")
                }
            }
            .navigationTitle("RetroAchievements")
            .navigationBarTitleDisplayMode(.inline)
            .toolbar {
                ToolbarItem(placement: .cancellationAction) {
                    Button("Cancel") {
                        raPassword = ""
                        session.presentRALogin = false
                    }
                }
                ToolbarItem(placement: .confirmationAction) {
                    Button("Sign In") {
                        let u = raUsername
                        let p = raPassword
                        raPassword = ""
                        session.presentRALogin = false
                        session.loginRetroAchievements(username: u, password: p)
                    }
                    .disabled(raUsername.trimmingCharacters(in: .whitespaces).isEmpty || raPassword.isEmpty)
                }
            }
        }
        .preferredColorScheme(.dark)
        .presentationDetents([.medium])
    }

    private var quickMenuSheet: some View {
        NavigationStack {
            List {
                Section {
                    Picker("Control Style", selection: $session.controlMode) {
                        ForEach(ControlMode.allCases) { mode in
                            Text(mode.label).tag(mode)
                        }
                    }
                    .pickerStyle(.segmented)

                    Toggle("Game on Bottom", isOn: $session.swapScreens)

                    VStack(alignment: .leading, spacing: 6) {
                        Text("Text Scroll Speed")
                        Picker("Text Scroll Speed", selection: $session.textSpeed) {
                            ForEach(TextSpeedMode.allCases) { speed in
                                Text(speed.label).tag(speed)
                            }
                        }
                        .pickerStyle(.segmented)
                    }

                    HStack {
                        Text("Physical Controller")
                        Spacer()
                        Text(session.gamepad.connectedControllerName ?? "None connected")
                            .foregroundStyle(.secondary)
                    }
                    if session.hinge.available {
                        HStack {
                            Text("Hinge")
                            Spacer()
                            Text("\(session.hinge.status.rawValue) (\(Int((session.hinge.angleDegrees ?? 0).rounded()))°)")
                                .foregroundStyle(.secondary)
                        }
                    }
                } header: {
                    Text("Display & Controls")
                } footer: {
                    Text("Hybrid puts a floating-origin analog stick in the bottom-left with Back & Talk/OK on the right, plus Touch-to-Move on the game screen. Tap Run to toggle running on or off.")
                }

                Section {
                    Picker("CRT Preset", selection: $session.crtFilter) {
                        ForEach(CRTFilter.allCases) { f in
                            Text(f.label).tag(f)
                        }
                    }
                    .pickerStyle(.segmented)

                    Toggle("Scanlines", isOn: $session.crtScanlines)
                    Toggle("Phosphor Mask", isOn: $session.crtMask)
                    Toggle("Glow / Bloom", isOn: $session.crtGlow)
                    Toggle("Curvature", isOn: $session.crtCurvature)
                } header: {
                    Text("CRT Filter")
                } footer: {
                    Text("Pick a preset (PVM, Trinitron, or Curved TV) or toggle individual CRT effects live.")
                }

                if session.controlMode == .hybrid || session.controlMode == .touchScreen {
                    Section(session.controlMode == .hybrid ? "Hybrid Controls" : "Touch Controls") {
                        if session.controlMode == .hybrid {
                            controlRow("Bottom-Left Stick", "Floating 360° analog movement (touch = 0,0)")
                        }
                        controlRow("Tap Game Screen", "Walk to ground spot · Talk on Ness/text")
                        controlRow("Hold Game Screen", "Follow-your-finger movement")
                        controlRow("Run Button", "Toggle walking vs. running (gold = ON)")
                        controlRow("Swap Button (⇅)", "Flip Game and Menu top / bottom")
                        controlRow("Talk / OK & Back", "Confirm, check, cancel & advance text")
                    }
                } else {
                    Section("Modern Controller Layout") {
                        controlRow("A (Right)", "Talk, check, confirm")
                        controlRow("B (Bottom)", "Cancel · hold on field to run")
                        controlRow("X (Top)", "Open Map tab")
                        controlRow("Y (Left)", "Get on / off bicycle")
                        controlRow("Start / Select", "Menu · Party HP & money")
                        controlRow("L1 / R1", "Auto-run toggle · Hold fast-forward")
                        controlRow("L2 / R2", "Previous / next companion tab")
                    }
                }

                Section("ROM & Saves") {
                    Button {
                        session.presentQuickMenu = false
                        DispatchQueue.main.asyncAfter(deadline: .now() + 0.25) {
                            session.presentSaveImporter = true
                        }
                    } label: {
                        Label("Import .srm Battery Save", systemImage: "square.and.arrow.down")
                    }

                    Button {
                        session.presentQuickMenu = false
                        DispatchQueue.main.asyncAfter(deadline: .now() + 0.25) {
                            session.presentRomPicker = true
                        }
                    } label: {
                        Label("Change ROM File", systemImage: "folder")
                    }
                }
            }
            .navigationTitle("EarthBound Duo")
            .navigationBarTitleDisplayMode(.inline)
            .toolbar {
                ToolbarItem(placement: .confirmationAction) {
                    Button("Done") { session.presentQuickMenu = false }
                }
            }
        }
        .preferredColorScheme(.dark)
        .presentationDetents([.medium, .large])
    }

    private func controlRow(_ key: String, _ desc: String) -> some View {
        HStack {
            Text(key).font(.system(size: 13, weight: .semibold, design: .monospaced))
            Spacer()
            Text(desc).font(.system(size: 13)).foregroundStyle(.secondary)
                .multilineTextAlignment(.trailing)
        }
    }
}
