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
            let size: CGSize = custom?.count == 2
                ? CGSize(width: custom![0], height: custom![1])
                : preview ? CGSize(width: 669, height: 951) : geo.size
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
                } else if isUnfoldedInner && !isLandscape {
                    // iPhone Duo Unfolded Portrait / Clamshell — Nintendo DS layout!
                    unfoldedClamshellLayout(size: size)
                } else if isUnfoldedInner && isLandscape {
                    // iPhone Duo Unfolded Landscape — side-by-side book layout!
                    unfoldedLandscapeLayout(size: size)
                } else if isLandscape {
                    // Cover screen or slab iPhone in landscape
                    compactLandscapeLayout(size: size)
                } else {
                    // Cover screen or slab iPhone in portrait
                    compactPortraitLayout(size: size)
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
                            .padding(.top, 12)
                        Spacer()
                    }
                    .transition(.move(edge: .top).combined(with: .opacity))
                    .allowsHitTesting(false)
                }
            }
            .frame(width: size.width, height: size.height)
            .scaleEffect((preview || custom?.count == 2)
                         ? min(geo.size.width / size.width, geo.size.height / size.height)
                         : 1.0)
            .frame(width: geo.size.width, height: geo.size.height)
            .onChange(of: geo.size, initial: true) { _, newSize in
                DuoDevice.recordScreenSize(newSize)
            }
        }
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

    // MARK: - Unfolded Duo Clamshell / Portrait (Top Game + Crease Bar + Bottom Companion)

    @ViewBuilder
    private func unfoldedClamshellLayout(size: CGSize) -> some View {
        let halfH = size.height * 0.5
        let creaseH: CGFloat = session.directTouchEnabled ? 36 : 28

        VStack(spacing: 0) {
            // Top half: 16:9 EarthBound screen cleanly above the fold crease (+ direct touch surface in 100% Touch mode)
            topScreenContainer
                .frame(width: size.width, height: max(120, halfH - creaseH * 0.5))

            // Subtle hinge bar right along the crease
            hingeControlStrip(compact: false)
                .frame(width: size.width, height: creaseH)

            // Bottom half: Full-size touch companion (or flanked by classic Touch Pad if selected)
            ZStack {
                Color(red: 0.05, green: 0.05, blue: 0.08)

                if session.showTouchPad {
                    let flankW = max(122, min(148, size.width * 0.21))
                    HStack(spacing: 6) {
                        leftFlankControls(width: flankW)
                        bottomScreenView
                            .frame(maxWidth: .infinity, maxHeight: .infinity)
                        rightFlankControls(width: flankW)
                    }
                    .padding(.horizontal, 8)
                    .padding(.vertical, 8)
                } else {
                    bottomScreenView
                        .padding(.horizontal, 10)
                        .padding(.vertical, 8)
                }
            }
            .frame(width: size.width, height: max(120, halfH - creaseH * 0.5))
        }
    }

    // MARK: - Unfolded Duo Landscape (Game Left + Companion Right)

    @ViewBuilder
    private func unfoldedLandscapeLayout(size: CGSize) -> some View {
        let leftW = size.width * 0.58
        let rightW = size.width - leftW

        HStack(spacing: 0) {
            // Left: Game screen (+ direct touch in 100% Touch mode, or bottom gamepad strip in Touch Pad mode)
            VStack(spacing: 4) {
                hingeControlStrip(compact: false)
                    .frame(height: session.directTouchEnabled ? 34 : 26)
                topScreenContainer
                    .frame(maxWidth: .infinity, maxHeight: .infinity)
                if session.showTouchPad {
                    compactBottomGamepadRow(height: 158)
                        .padding(.horizontal, 10)
                        .padding(.bottom, 8)
                }
            }
            .frame(width: leftW, height: size.height)
            .background(Color.black)

            Rectangle()
                .fill(Color.white.opacity(0.08))
                .frame(width: 1)

            // Right: Full-height Touch Companion
            ZStack {
                Color(red: 0.05, green: 0.05, blue: 0.08)
                bottomScreenView
                    .padding(10)
            }
            .frame(width: rightW - 1, height: size.height)
        }
    }

    // MARK: - Cover Screen / Slab iPhone (Portrait)

    @ViewBuilder
    private func compactPortraitLayout(size: CGSize) -> some View {
        VStack(spacing: 0) {
            // Top bar: native touch actions in 100% Touch mode, or view toggle in Touch Pad mode
            if session.directTouchEnabled {
                hingeControlStrip(compact: true)
                    .frame(height: 34)
            } else {
                HStack(spacing: 8) {
                    if session.showTouchPad {
                        Button {
                            coverFocusCompanion.toggle()
                        } label: {
                            Label(coverFocusCompanion ? "Controls" : "Full Map/UI",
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
                .padding(.horizontal, 12)
                .frame(height: 30)
                .background(Color(red: 0.07, green: 0.07, blue: 0.10))
            }

            // Game screen at 16:9 (+ direct touch surface in 100% Touch mode)
            topScreenContainer
                .frame(width: size.width, height: min(size.height * 0.42, size.width / session.topAspectRatio + 16))
                .background(Color.black)

            if coverFocusCompanion || !session.showTouchPad {
                // Full companion below the game screen
                ZStack {
                    Color(red: 0.05, green: 0.05, blue: 0.08)
                    bottomScreenView
                        .padding(6)
                }
                .frame(maxWidth: .infinity, maxHeight: .infinity)
            } else {
                // Companion preview + classic touch gamepad
                ZStack {
                    Color(red: 0.05, green: 0.05, blue: 0.08)
                    bottomScreenView
                        .padding(4)
                }
                .frame(maxWidth: .infinity, maxHeight: .infinity)

                compactBottomGamepadRow(height: min(176, size.height * 0.28))
                    .padding(.horizontal, 8)
                    .padding(.vertical, 6)
                    .background(Color(red: 0.07, green: 0.07, blue: 0.11))
            }
        }
    }

    // MARK: - Cover Screen / Slab iPhone (Landscape)

    @ViewBuilder
    private func compactLandscapeLayout(size: CGSize) -> some View {
        HStack(spacing: 0) {
            VStack(spacing: 0) {
                if session.directTouchEnabled {
                    hingeControlStrip(compact: true)
                        .frame(height: 30)
                }
                ZStack(alignment: .topLeading) {
                    topScreenContainer
                        .frame(maxWidth: .infinity, maxHeight: .infinity)
                    if !session.directTouchEnabled {
                        menuButton
                            .padding(8)
                    }
                }
            }
            .frame(width: size.width * 0.58)
            .background(Color.black)

            ZStack {
                Color(red: 0.05, green: 0.05, blue: 0.08)
                bottomScreenView
                    .padding(6)
            }
            .frame(maxWidth: .infinity, maxHeight: .infinity)
        }
    }

    // MARK: - Shared Screen & Control Subviews

    private var topScreenContainer: some View {
        ZStack {
            Color.black
            topScreenView
                .padding(.horizontal, 4)
                .padding(.vertical, 4)
            if session.directTouchEnabled {
                DirectTouchSurface(
                    isFieldIdle: session.isFieldIdle,
                    onHoldButton: { btn, down in
                        session.gamepad.setButton(btn, down: down)
                    },
                    onPulseButton: { btn in
                        session.gamepad.pulseButton(btn)
                    }
                )
            }
        }
    }

    private var topScreenView: some View {
        ScreenMetalView(bridge: session.bridge, kind: .top) {
            session.noteInputActivity()
        }
        .aspectRatio(session.topAspectRatio, contentMode: .fit)
    }

    private var bottomScreenView: some View {
        ScreenMetalView(bridge: session.bridge, kind: .bottom) {
            session.noteInputActivity()
        }
        .aspectRatio(session.bottomAspectRatio, contentMode: .fit)
        .clipShape(RoundedRectangle(cornerRadius: 8, style: .continuous))
    }

    private func hingeControlStrip(compact: Bool) -> some View {
        HStack(spacing: compact ? 6 : 8) {
            if session.directTouchEnabled {
                creaseTapPill("Menu", icon: "line.3.horizontal") {
                    session.gamepad.pulseButton(.start)
                }
                creaseTapPill("Back", icon: "arrow.uturn.backward") {
                    session.gamepad.pulseButton(.B)
                }
                creaseTapPill("Run", icon: "figure.run") {
                    session.gamepad.pulseButton(.L)
                }
                if !compact {
                    creaseTapPill("Bike", icon: "bicycle") {
                        session.gamepad.pulseButton(.Y)
                    }
                }
                Spacer(minLength: 4)
                TouchPillButton("FF") { down in
                    session.gamepad.setButton(.R, down: down)
                }
                .frame(width: 44, height: 24)
            } else {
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
            }

            menuButton
        }
        .padding(.horizontal, compact ? 10 : 12)
        .background(Color(red: 0.08, green: 0.08, blue: 0.12))
    }

    private func creaseTapPill(_ title: String, icon: String, action: @escaping () -> Void) -> some View {
        Button {
            action()
        } label: {
            HStack(spacing: 4) {
                Image(systemName: icon)
                    .font(.system(size: 10, weight: .semibold))
                Text(title)
                    .font(.system(size: 11, weight: .semibold))
            }
            .foregroundStyle(Color(white: 0.9))
            .padding(.horizontal, 9)
            .padding(.vertical, 4)
            .background(Color.white.opacity(0.11), in: Capsule())
            .overlay(Capsule().stroke(Color.white.opacity(0.14), lineWidth: 0.8))
        }
        .buttonStyle(.plain)
    }

    private var menuButton: some View {
        Button {
            session.presentQuickMenu = true
        } label: {
            Image(systemName: "ellipsis.circle.fill")
                .font(.system(size: 17))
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
                    Text("Controls")
                } footer: {
                    Text("100% Touch removes all fake buttons: drag anywhere on the top game screen to walk (pull further to sprint), tap to talk/advance, and use the bottom screen for battles, menus, shops, and naming.")
                }

                if session.controlMode == .touchScreen {
                    Section("100% Touch Gestures") {
                        controlRow("Drag Top Screen", "Walk 8-way (pull further to run)")
                        controlRow("Tap Top Screen", "Talk / check / advance text")
                        controlRow("2-Finger Tap", "Open field menu · Back in menus")
                        controlRow("Swipe in Title/Menu", "Move cursor up / down / left / right")
                        controlRow("Bottom Screen", "Direct touch battles, menus, map & keyboard")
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
