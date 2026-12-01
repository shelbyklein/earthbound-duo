# EarthBound Duo (Native iOS / iPhone Duo Port)

Native SwiftUI + Metal + Objective-C++ port of [dylosama/EarthboundDS](https://github.com/dylosama/EarthboundDS) built for **iPhone Duo** (dual-screen clamshell & unfolded layouts) and standard iPhones/iPads.

**No game content is included.** Bring your own legally dumped, unmodified **EarthBound (USA)** `.sfc` / `.smc` ROM (3 MB).

## Highlights

- **100% Upstream Engine (`src/engine`, `lakesnes`, `rcheevos`)**: Compiles the untouched C/C++17 EarthboundDS engine — 16:9 widescreen (400×224), quarter-pixel smooth scrolling, live auto-map, spoiler-free Adventure guide, touch battles, touch menus, touch naming keyboard, photo album, enemy compendium, save import, and RetroAchievements.
- **Native Metal Renderer**: Runtime-compiled Metal fragment shader porting `gl_present.cpp` 1:1 (nearest-neighbor crisp pixel art, quarter-pixel smooth-scroll mask, OLED 2px orbit shift, idle dimming).
- **Low-Latency Audio**: `AVAudioEngine` (`AVAudioSourceNode`) pulling 48 kHz stereo PCM from a lock-free SPSC ring buffer locked to the 60 Hz `CADisplayLink`.
- **100% Touch Screen Mode (Default — Zero Fake Controllers)**:
  - **Drag anywhere on the top game screen**: invisible floating 8-way thumb stick (ephemeral ring appears only while dragging); pull further out to sprint automatically.
  - **Tap anywhere on the top game screen**: Talk / Check on the field, or advance dialogue / confirm on title and file select.
  - **Swipe on title / menus**: step cursor up, down, left, or right.
  - **Two-finger tap**: open field menu on the field, or Back / Cancel in menus & dialogue.
  - **Slim hinge crease bar**: `Menu`, `Back`, `Run`, `Bike`, hold `FF`, and `•••` to switch anytime between **100% Touch**, **Touch Pad**, and **Controller Only**.
- **Physical Controllers & Keyboards**: Native `GameController` support (MFi, PlayCase, DualSense, Xbox, Switch Pro — including L2/R2 tab switching, L3/R3 paging, and right-stick scroll) plus hardware keyboard support.
- **iPhone Duo Clamshell & Cover Layouts**: Uses `UIHingeInteraction` (iOS 27.1+) and cover/inner display detection for DS-style clamshell portrait, book-style landscape, and single-screen cover layouts.
- **CoreHaptics & RetroAchievements**: All 9 EarthboundDS haptic events (`SMAAAASH!!`, battle swirl, level up, etc.) mapped to CoreHaptics, and native `URLSession` + 32×32 badge decoding for optional RetroAchievements sign-in.

## Building

Requires Xcode and [XcodeGen](https://github.com/yonaskolb/XcodeGen) (`brew install xcodegen`).

```bash
cd ios
xcodegen generate
open EarthboundDuo.xcodeproj
```

Or build from the command line for Simulator:

```bash
cd ios
xcodegen generate
xcodebuild -project EarthboundDuo.xcodeproj -scheme EarthboundDuo \
  -destination "generic/platform=iOS Simulator" -derivedDataPath build \
  ARCHS=arm64 ONLY_ACTIVE_ARCH=YES CODE_SIGNING_ALLOWED=NO build
```

Update `DEVELOPMENT_TEAM` and `PRODUCT_BUNDLE_IDENTIFIER` in `ios/project.yml` to match your own Apple Developer team before signing for a physical device.

## Credits & License

Upstream engine and companion UI by [dylosama/EarthboundDS](https://github.com/dylosama/EarthboundDS) (MIT). iOS / iPhone Duo native shell released under the same [MIT License](../LICENSE). EarthBound is a trademark of its owners; this project is not affiliated with or endorsed by them.
