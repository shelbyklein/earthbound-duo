import SwiftUI
import UniformTypeIdentifiers

struct RootView: View {
    @Bindable var session: EmulatorSession
    @Environment(\.scenePhase) private var scenePhase

    @State private var coverFocusCompanion = false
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
                    // Cover screen or slab iPhone in landscape
                    compactLandscapeLayout(size: size)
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
        }
        .ignoresSafeArea()
        .background(Color.black.ignoresSafeArea())
        .statusBarHidden()
        .persistentSystemOverlays(.hidden)
        .defersSystemGestures(on: .all)
        .onChange(of: scenePhase) { _, phase in
            session.handleScenePhase(phase)
        }
        .fileImporter(
            isPresented: $session.presentRomPicker,
            allowedContentTypes: [.data, .item],
            allowsMultipleSelection: false
        ) { result in
            if case .success(let urls) = result, let url = urls.first {
                session.importAndStartROM(from: url)
            }
        }
        .fileImporter(
            isPresented: $session.presentSaveImporter,
            allowedContentTypes: [.data, .item],
            allowsMultipleSelection: false
        ) { result in
            if case .success(let urls) = result, let url = urls.first {
                session.importBatterySave(from: url)
            }
        }
        .sheet(isPresented: $session.presentRALogin) {
            retroAchievementsSheet
        }
        .sheet(isPresented: $session.presentQuickMenu) {
            quickMenuSheet
        }
    }

    /// True when the dedicated bottom 1/3 touch control deck should be reserved below the companion.
    private var showBottomTouchDeck: Bool {
        session.directTouchEnabled && !session.gamepad.hasPhysicalController
    }

    // MARK: - Unfolded Duo Portrait / Clamshell

    @ViewBuilder
    private func unfoldedPortraitLayout(size: CGSize, topInset: CGFloat) -> some View {
        let halfH = size.height * 0.5
        let stripH: CGFloat = showBottomTouchDeck ? 0 : 24
        let naturalTopH = min(halfH - stripH, size.width / session.topAspectRatio)

        if session.hinge.isClamshell {
            // Partially folded DS clamshell: keep screens cleanly split across the fold crease.
            if session.swapScreens {
                // Companion fills upper half; lower half has Game above the Touch Control Deck.
                let lowerH = size.height - halfH
                VStack(spacing: 0) {
                    VStack(spacing: 0) {
                        ZStack {
                            Color(red: 0.05, green: 0.05, blue: 0.08)
                            bottomScreenView
                                .padding(.top, topInset)
                                .frame(maxWidth: .infinity, maxHeight: .infinity)
                        }
                        if stripH > 0 {
                            hingeControlStrip(compact: false)
                                .frame(width: size.width, height: stripH)
                        }
                    }
                    .frame(width: size.width, height: halfH)

                    swappedLowerGamePane(size: CGSize(width: size.width, height: lowerH), compact: false)
                }
            } else {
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
                    .frame(width: size.width, height: halfH)
                    .background(Color.black)

                    bottomPaneContainer(size: CGSize(width: size.width, height: size.height - halfH), compact: false)
                }
            }
        } else {
            // Flat open portrait: exact 16:9 game height + full square-pixel companion + reserved bottom 1/3 deck.
            let topRegionH = naturalTopH + topInset
            let bottomRegionH = max(240, size.height - topRegionH - stripH)

            if session.swapScreens {
                if showBottomTouchDeck {
                    let deckH = round(bottomRegionH / 3.0)
                    let compH = max(120, size.height - topInset - naturalTopH - deckH)

                    VStack(spacing: 0) {
                        ZStack {
                            Color(red: 0.05, green: 0.05, blue: 0.08)
                            bottomScreenView
                                .frame(maxWidth: .infinity, maxHeight: .infinity)
                        }
                        .padding(.top, topInset)
                        .frame(width: size.width, height: compH + topInset)
                        .background(Color(red: 0.05, green: 0.05, blue: 0.08))

                        topScreenContainer
                            .frame(width: size.width, height: naturalTopH)
                            .background(Color.black)

                        deckView(compact: false)
                            .frame(width: size.width, height: deckH)
                    }
                } else {
                    VStack(spacing: 0) {
                        ZStack {
                            Color(red: 0.05, green: 0.05, blue: 0.08)
                            bottomScreenView
                                .frame(maxWidth: .infinity, maxHeight: .infinity)
                        }
                        .padding(.top, topInset)
                        .frame(width: size.width, height: bottomRegionH)
                        .background(Color(red: 0.05, green: 0.05, blue: 0.08))

                        hingeControlStrip(compact: false)
                            .frame(width: size.width, height: stripH)

                        swappedLowerGamePane(size: CGSize(width: size.width, height: topRegionH), compact: false)
                    }
                }
            } else {
                VStack(spacing: 0) {
                    topScreenContainer
                        .padding(.top, topInset)
                        .frame(width: size.width, height: topRegionH)
                        .background(Color.black)

                    if stripH > 0 {
                        hingeControlStrip(compact: false)
                            .frame(width: size.width, height: stripH)
                    }

                    bottomPaneContainer(size: CGSize(width: size.width, height: bottomRegionH), compact: false)
                }
            }
        }
    }

    @ViewBuilder
    private func swappedLowerGamePane(size: CGSize, compact: Bool) -> some View {
        if showBottomTouchDeck {
            let deckH = round(size.height / 3.0)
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
    private func deckView(compact: Bool) -> some View {
        TouchControlDeck(
            compact: compact,
            showStick: session.controlMode == .hybrid,
            isAutoRun: session.isAutoRun,
            onHoldButton: { btn, down in
                session.gamepad.setButton(btn, down: down)
            },
            onPulseButton: { btn in
                session.gamepad.pulseButton(btn)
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
    private func bottomPaneContainer(size: CGSize, compact: Bool) -> some View {
        if showBottomTouchDeck {
            let deckH = round(size.height / 3.0)
            let compH = max(120, size.height - deckH)

            VStack(spacing: 0) {
                ZStack {
                    Color(red: 0.05, green: 0.05, blue: 0.08)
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
                Color(red: 0.05, green: 0.05, blue: 0.08)

                if session.showTouchPad {
                    let flankW = max(116, min(142, size.width * 0.20))
                    HStack(spacing: 4) {
                        leftFlankControls(width: flankW)
                        bottomScreenView
                            .frame(maxWidth: .infinity, maxHeight: .infinity)
                        rightFlankControls(width: flankW)
                    }
                    .padding(.horizontal, 6)
                    .padding(.vertical, 4)
                } else {
                    bottomScreenView
                        .frame(maxWidth: .infinity, maxHeight: .infinity)
                }
            }
            .frame(width: size.width, height: size.height)
        }
    }

    // MARK: - Unfolded Duo Landscape (50/50 Book Split — Swaps Left/Right when swapScreens is ON)

    @ViewBuilder
    private func unfoldedLandscapeLayout(size: CGSize, topInset: CGFloat) -> some View {
        let halfW = size.width * 0.5
        let otherW = size.width - halfW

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
        .frame(width: session.swapScreens ? otherW - 1 : halfW, height: size.height)
        .background(Color.black)

        let companionColumn = Group {
            if showBottomTouchDeck {
                let deckH = round(size.height / 3.0)
                let compH = max(120, size.height - deckH)
                let colW = session.swapScreens ? halfW : otherW - 1

                VStack(spacing: 0) {
                    ZStack {
                        Color(red: 0.05, green: 0.05, blue: 0.08)
                        bottomScreenView
                            .frame(maxWidth: .infinity, maxHeight: .infinity)
                    }
                    .frame(width: colW, height: compH)

                    deckView(compact: true)
                        .frame(width: colW, height: deckH)
                }
                .frame(width: colW, height: size.height)
            } else {
                ZStack {
                    Color(red: 0.05, green: 0.05, blue: 0.08)
                    bottomScreenView
                        .frame(maxWidth: .infinity, maxHeight: .infinity)
                }
                .frame(width: session.swapScreens ? halfW : otherW - 1, height: size.height)
            }
        }

        HStack(spacing: 0) {
            if session.swapScreens {
                companionColumn
                Rectangle().fill(Color.white.opacity(0.08)).frame(width: 1)
                gameColumn
            } else {
                gameColumn
                Rectangle().fill(Color.white.opacity(0.08)).frame(width: 1)
                companionColumn
            }
        }
    }

    // MARK: - Cover Screen / Slab iPhone (Portrait)

    @ViewBuilder
    private func compactPortraitLayout(size: CGSize, topInset: CGFloat) -> some View {
        let naturalTopH = min(size.height * 0.38, size.width / session.topAspectRatio)
        let topRegionH = naturalTopH + topInset

        if showBottomTouchDeck {
            let remainingH = max(200, size.height - topRegionH)
            let deckH = round(remainingH / 3.0)
            let compH = max(120, remainingH - deckH)

            VStack(spacing: 0) {
                if session.swapScreens {
                    ZStack {
                        Color(red: 0.05, green: 0.05, blue: 0.08)
                        bottomScreenView
                            .frame(maxWidth: .infinity, maxHeight: .infinity)
                    }
                    .padding(.top, topInset)
                    .frame(width: size.width, height: compH + topInset)
                    .background(Color(red: 0.05, green: 0.05, blue: 0.08))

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

                    ZStack {
                        Color(red: 0.05, green: 0.05, blue: 0.08)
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

    // MARK: - Cover Screen / Slab iPhone (Landscape)

    @ViewBuilder
    private func compactLandscapeLayout(size: CGSize) -> some View {
        let gameW = size.width * 0.54
        let compW = size.width - gameW

        let gameSide = ZStack(alignment: .topLeading) {
            topScreenContainer
                .frame(maxWidth: .infinity, maxHeight: .infinity)
            if !showBottomTouchDeck {
                menuButton
                    .padding(8)
            }
        }
        .frame(width: gameW)
        .background(Color.black)

        let compSide = Group {
            if showBottomTouchDeck {
                let deckH = round(size.height / 3.0)
                let compH = max(100, size.height - deckH)

                VStack(spacing: 0) {
                    ZStack {
                        Color(red: 0.05, green: 0.05, blue: 0.08)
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
                    Color(red: 0.05, green: 0.05, blue: 0.08)
                    bottomScreenView
                        .frame(maxWidth: .infinity, maxHeight: .infinity)
                }
                .frame(width: compW, height: size.height)
            }
        }

        HStack(spacing: 0) {
            if session.swapScreens {
                compSide
                gameSide
            } else {
                gameSide
                compSide
            }
        }
    }

    // MARK: - Shared Screen & Control Subviews

    private var topScreenContainer: some View {
        ZStack {
            Color.black
            topScreenView
                .overlay {
                    if session.directTouchEnabled {
                        DirectTouchSurface(
                            bridge: session.bridge,
                            isFieldIdle: session.isFieldIdle,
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
        }
    }

    private var topScreenView: some View {
        ScreenMetalView(bridge: session.bridge, kind: .top) {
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
