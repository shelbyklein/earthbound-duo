# EarthBound Duo — iOS / iPhone Duo App

Native SwiftUI + Metal + Objective-C++ port of [dylosama/EarthboundDS](https://github.com/dylosama/EarthboundDS) tailored for **iPhone Duo** (unfolded portrait, clamshell, book-mode landscape, and closed cover display) and standard iPhones/iPads.

**No game content is included.** Bring your own legally dumped, unmodified **EarthBound (USA)** `.sfc` / `.smc` ROM (3 MB, CRC32 `dc9bb451`).

## Architecture & Highlights

- **Shared C/C++17 Core (`src/engine`, `lakesnes`, `rcheevos`)**: Runs the upstream EarthboundDS engine (merged through `v0.1.8`) with native dynamic bottom-canvas sizing (square pixels, zero black bars), 4-column Goods & Battle Goods grids, two-column Stats Items/Enemies compendium, and inverse APU clock scaling.
- **Objective-C++ Bridge (`Bridge/EBEngineBridge.mm`)**: Dedicated user-interactive 60 Hz emulation thread synced to `CADisplayLink`, double-buffered frame snapshots, lock-free SPSC stereo audio ring buffer, 60 Hz closed-loop touch-to-move navigator, and inverse `1/4×` APU scaling during `4×` fast-forward so music stays at normal `1×` pitch and tempo.
- **Metal Renderer + CRT Shaders (`Render/ScreenMetalView.swift`)**: Runtime-compiled Metal shader supporting crisp nearest-neighbor pixel art and live **PVM**, **Trinitron**, and **Curved TV** CRT presets with individual **Scanlines**, **Phosphor Mask**, **Glow / Bloom**, and **Curvature** toggles — preserving EarthBound's quarter-pixel smooth walking scroll, OLED 2 px orbit shift, and idle dimming.
- **Pixel-Art Touch Controls (`Input/EBPixelArt.swift`, `Input/TouchControlDeck.swift`, `Input/DirectTouchSurface.swift`)**:
  - Rendered on an integer pixel grid using EarthBound's actual 16×16 ROM pixel font.
  - Utility bar above the companion (`Menu`, `Run`, `Bike`, `FF`, `⇅` Swap, `•••`) + seamless bottom thumb deck (borderless floating-origin `(0, 0)` analog stick, `Back / Run`, and bezel-rounded `Talk / OK`).
  - Direct touch-to-move on the game screen (tap-to-walk, hold-to-follow, tap Ness/text to talk/advance), plus closed-landscape hold-anywhere joystick and automatic native SNES battle HUD restoration.
  - 4 control styles (`Hybrid`, `Touch`, `Pad`, `Controller`) plus full `GameController` (MFi / DualSense / Xbox / Switch Pro / PlayCase) and hardware keyboard support.
- **iPhone Duo Hinge & Cover Support (`System/DuoHinge.swift`, `Views/RootView.swift`)**: Uses `UIHingeInteraction` (iOS 27.1+) and cover/inner display detection with continuous rounded inner hinge corners, dynamic top-half widescreen matching, and one-tap **Game on Bottom** swapping.
- **Audio, Haptics, Text Speed & RetroAchievements**: Low-latency 48 kHz `AVAudioEngine`, CoreHaptics for all 9 game haptic events, live **Text Scroll Speed** override (`Game / Fast / Instant`), Files picker for ROM & `.srm` save import, and native `URLSession` + badge decoding for optional RetroAchievements.

## Scripts & Building

Requires Xcode and [XcodeGen](https://github.com/yonaskolb/XcodeGen) (`brew install xcodegen`).

### Open in Xcode
```bash
cd ios
xcodegen generate
open EarthboundDuo.xcodeproj
```

### Build an Unsigned Sideloadable `.ipa`
Builds an arm64 Release `.app` with `CODE_SIGNING_ALLOWED=NO` (no personal provisioning profile) and packages `Payload/EarthboundDuo.app` into `ios/build/EarthBoundDuo-<version>-b<build>.ipa` ready for AltStore, SideStore, Sideloadly, LiveContainer, or TrollStore:

```bash
ios/tools/build-ipa.sh
```

### Simulator / Device / TestFlight
- **Simulator:** `ios/tools/sim.sh` (pass `-EarthboundDuoRom /path/to/rom.sfc` via launch args if desired)
- **Physical Device:** `DUO_DEVICE_ID=<udid> ios/tools/device.sh` (update `DEVELOPMENT_TEAM` and `PRODUCT_BUNDLE_IDENTIFIER` in `ios/project.yml` for your own Apple Developer team)
- **TestFlight:** `ios/tools/upload-testflight.sh` (uses App Store Connect API key in `~/.appstoreconnect/config`)

## Credits & License

Upstream engine and companion UI by [dylosama/EarthboundDS](https://github.com/dylosama/EarthboundDS) (MIT). Native iOS / iPhone Duo port released under the same [MIT License](../LICENSE). EarthBound is a trademark of its owners; this project is not affiliated with or endorsed by them.
