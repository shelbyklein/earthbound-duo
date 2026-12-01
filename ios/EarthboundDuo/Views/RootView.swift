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
            // Partially folded DS clamshell: top screen cleanly above the crease,
            // lower half split cleanly into upper 2/3 companion + reserved lower 1/3 touch deck!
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
        } else {
            // Flat open portrait: top 16:9 game uses exact height; everything below goes to
            // upper 2/3 unobstructed companion + reserved bottom 1/3 touch deck!
            let topRegionH = naturalTopH + topInset
            let bottomRegionH = max(240, size.height - topRegionH - stripH)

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

    @ViewBuilder
    private func bottomPaneContainer(size: CGSize, compact: Bool) -> some View {
        if showBottomTouchDeck {
            let deckH = round(size.height / 3.0)
            let compH = max(120, size.height - deckH)

            VStack(spacing: 0) {
                ZStack {
                    Color(red: 0.05, green: 0.05, blue: 0.08)
                    bottomScreenView(allowFill: session.fillBottomScreen)
                        .frame(maxWidth: .infinity, maxHeight: .infinity)
                }
                .frame(width: size.width, height: compH)

                TouchControlDeck(
                    compact: compact,
                    onHoldButton: { btn, down in
                        session.gamepad.setButton(btn, down: down)
                    },
                    onPulseButton: { btn in
                        session.gamepad.pulseButton(btn)
                    },
                    onOpenMenu: {
                        session.presentQuickMenu = true
                    }
                )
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
                        bottomScreenView(allowFill: session.fillBottomScreen)
                            .frame(maxWidth: .infinity, maxHeight: .infinity)
                        rightFlankControls(width: flankW)
                    }
                    .padding(.horizontal, 6)
                    .padding(.vertical, 4)
                } else {
                    bottomScreenView(allowFill: session.fillBottomScreen)
                        .frame(maxWidth: .infinity, maxHeight: .infinity)
                }
            }
            .frame(width: size.width, height: size.height)
        }
    }

    // MARK: - Unfolded Duo Landscape (50/50 Book Split — Right Half = 2/3 Companion + 1/3 Touch Deck)

    @ViewBuilder
    private func unfoldedLandscapeLayout(size: CGSize, topInset: CGFloat) -> some View {
        let leftW = size.width * 0.5
        let rightW = size.width - leftW

        HStack(spacing: 0) {
            // Left half: Top game screen (+ optional Touch Pad strip if selected)
            VStack(spacing: 0) {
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
            .frame(width: leftW, height: size.height)
            .background(Color.black)

            Rectangle()
                .fill(Color.white.opacity(0.08))
                .frame(width: 1)

            // Right half: Upper 2/3 unobstructed Companion + Reserved Bottom 1/3 Touch Control Deck
            if showBottomTouchDeck {
                let deckH = round(size.height / 3.0)
                let compH = max(120, size.height - deckH)

                VStack(spacing: 0) {
                    ZStack {
                        Color(red: 0.05, green: 0.05, blue: 0.08)
                        bottomScreenView(allowFill: session.fillBottomScreen)
                            .frame(maxWidth: .infinity, maxHeight: .infinity)
                    }
                    .frame(width: rightW - 1, height: compH)

                    TouchControlDeck(
                        compact: true,
                        onHoldButton: { btn, down in
                            session.gamepad.setButton(btn, down: down)
                        },
                        onPulseButton: { btn in
                            session.gamepad.pulseButton(btn)
                        },
                        onOpenMenu: {
                            session.presentQuickMenu = true
                        }
                    )
                    .frame(width: rightW - 1, height: deckH)
                }
                .frame(width: rightW - 1, height: size.height)
            } else {
                ZStack {
                    Color(red: 0.05, green: 0.05, blue: 0.08)
                    bottomScreenView(allowFill: false)
                        .frame(maxWidth: .infinity, maxHeight: .infinity)
                }
                .frame(width: rightW - 1, height: size.height)
            }
        }
    }

    // MARK: - Cover Screen / Slab iPhone (Portrait)

    @ViewBuilder
    private func compactPortraitLayout(size: CGSize, topInset: CGFloat) -> some View {
        let naturalTopH = min(size.height * 0.38, size.width / session.topAspectRatio)
        let topRegionH = naturalTopH + topInset

        VStack(spacing: 0) {
            // Top 16:9 game screen
            topScreenContainer
                .padding(.top, topInset)
                .frame(width: size.width, height: topRegionH)
                .background(Color.black)

            if showBottomTouchDeck {
                let remainingH = max(200, size.height - topRegionH)
                let deckH = round(remainingH / 3.0)
                let compH = max(120, remainingH - deckH)

                ZStack {
                    Color(red: 0.05, green: 0.05, blue: 0.08)
                    bottomScreenView(allowFill: session.fillBottomScreen)
                        .frame(maxWidth: .infinity, maxHeight: .infinity)
                }
                .frame(width: size.width, height: compH)

                TouchControlDeck(
                    compact: true,
                    onHoldButton: { btn, down in
                        session.gamepad.setButton(btn, down: down)
                    },
                    onPulseButton: { btn in
                        session.gamepad.pulseButton(btn)
                    },
                    onOpenMenu: {
                        session.presentQuickMenu = true
                    }
                )
                .frame(width: size.width, height: deckH)
            } else {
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

                    menuButton
                }
                .padding(.horizontal, 10)
                .frame(width: size.width, height: 28)
                .background(Color(red: 0.07, green: 0.07, blue: 0.10))

                if coverFocusCompanion || !session.showTouchPad {
                    ZStack {
                        Color(red: 0.05, green: 0.05, blue: 0.08)
                        bottomScreenView(allowFill: session.fillBottomScreen)
                            .frame(maxWidth: .infinity, maxHeight: .infinity)
                    }
                    .frame(maxWidth: .infinity, maxHeight: .infinity)
                } else {
                    ZStack {
                        Color(red: 0.05, green: 0.05, blue: 0.08)
                        bottomScreenView(allowFill: session.fillBottomScreen)
                            .frame(maxWidth: .infinity, maxHeight: .infinity)
                    }
                    .frame(maxWidth: .infinity, maxHeight: .infinity)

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
        let leftW = size.width * 0.54
        let rightW = size.width - leftW

        HStack(spacing: 0) {
            ZStack(alignment: .topLeading) {
                topScreenContainer
                    .frame(maxWidth: .infinity, maxHeight: .infinity)
                if !showBottomTouchDeck {
                    menuButton
                        .padding(8)
                }
            }
            .frame(width: leftW)
            .background(Color.black)

            if showBottomTouchDeck {
                let deckH = round(size.height / 3.0)
                let compH = max(100, size.height - deckH)

                VStack(spacing: 0) {
                    ZStack {
                        Color(red: 0.05, green: 0.05, blue: 0.08)
                        bottomScreenView(allowFill: session.fillBottomScreen)
                            .frame(maxWidth: .infinity, maxHeight: .infinity)
                    }
                    .frame(width: rightW, height: compH)

                    TouchControlDeck(
                        compact: true,
                        onHoldButton: { btn, down in
                            session.gamepad.setButton(btn, down: down)
                        },
                        onPulseButton: { btn in
                            session.gamepad.pulseButton(btn)
                        },
                        onOpenMenu: {
                            session.presentQuickMenu = true
                        }
                    )
                    .frame(width: rightW, height: deckH)
                }
                .frame(width: rightW, height: size.height)
            } else {
                ZStack {
                    Color(red: 0.05, green: 0.05, blue: 0.08)
                    bottomScreenView(allowFill: session.fillBottomScreen)
                        .frame(maxWidth: .infinity, maxHeight: .infinity)
                }
                .frame(width: rightW, height: size.height)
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

    @ViewBuilder
    private func bottomScreenView(allowFill: Bool) -> some View {
        let screen = ScreenMetalView(bridge: session.bridge, kind: .bottom) {
            session.noteInputActivity()
        }
        if allowFill {
            screen.frame(maxWidth: .infinity, maxHeight: .infinity)
        } else {
            screen.aspectRatio(session.bottomAspectRatio, contentMode: .fit)
        }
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
                session.controlMode = .touchScreen
                session.noteInputActivity()
            } label: {
                Label("100% Touch", systemImage: "hand.tap")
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

                    Toggle("Fill Bottom Screen", isOn: $session.fillBottomScreen)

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
                    Text("100% Touch reserves the bottom 1/3 for a dedicated Thumb Glide pad + RPG action controls while keeping the companion unobstructed above, plus tap-to-walk & follow-finger directly on the top screen.")
                }

                if session.controlMode == .touchScreen {
                    Section("100% Touch Gestures") {
                        controlRow("Tap Top Screen", "Walk to ground spot · Talk on Ness/text")
                        controlRow("Hold Top Screen", "Follow-your-finger movement (far = run)")
                        controlRow("Bottom-Left Pad", "Smooth 8-way thumb glide (far = run)")
                        controlRow("Talk / OK & Back", "Confirm, check, cancel & advance text")
                        controlRow("2-Finger Tap", "Open field menu · Back in menus")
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
