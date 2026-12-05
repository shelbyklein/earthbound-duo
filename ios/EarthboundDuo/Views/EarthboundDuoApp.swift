import SwiftUI

@main
struct EarthboundDuoApp: App {
    @State private var session = EmulatorSession()

    var body: some Scene {
        WindowGroup {
            RootView(session: session)
                .preferredColorScheme(.dark)
                .tint(Color(red: 0.96, green: 0.77, blue: 0.26))
                .onOpenURL { url in
                    session.handleIncomingURL(url)
                }
        }
    }
}
