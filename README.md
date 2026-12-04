# EarthBound Duo

A native **iOS / iPhone Duo** dual-screen port of [dylosama/EarthboundDS](https://github.com/dylosama/EarthboundDS) (up to upstream `v0.1.8`) for playing **EarthBound (USA)** with the game on one screen and a live DS-style touch companion on the other — built with native SwiftUI, Metal, `AVAudioEngine`, `CoreHaptics`, and `UIHingeInteraction`.

Works natively on **iPhone Duo** (unfolded portrait, clamshell, book-mode landscape, and closed cover screen) as well as standard iPhones and iPads.

**No game content is included.** You supply your own legally dumped ROM via the iOS Files picker. Names, fonts, sprites, maps, and text are read from it at runtime, and every change to the game is a patch applied in memory only.

## Install (IPA Sideloading)

Download the latest unsigned `.ipa` from the [Releases page](https://github.com/shelbyklein/earthbound-duo/releases) and sideload it onto your iPhone Duo / iPhone / iPad with **AltStore**, **SideStore**, **Sideloadly**, **LiveContainer**, or **TrollStore**.

On first launch, tap **Choose EarthBound ROM** to pick your `.sfc` or `.smc` file from Files (or drop it into the **EarthBound Duo** folder in the Files app).

## Which ROM?

Only one exact ROM works: **EarthBound (USA)** for the SNES, unmodified.

| | |
|---|---|
| Size | 3,145,728 bytes (3 MB) |
| CRC32 | `dc9bb451` |
| MD5 | `a864b2e5c141d2dec1c4cbed75a42a85` |
| SHA-1 | `d67a8ef36ef616bc39306aa1b486e1bd3047815a` |

A ROM with a 512-byte copier header (3,146,240 bytes) works too; the app skips the header. Both `.sfc` and `.smc` extensions are supported. Mother 2 (JP), PAL/modified copies, and ROM hacks are refused before touching any saves.

## iPhone Duo & iOS Features

### Dual-Screen & Adaptive Layouts
- **Dynamic Full-Half Widescreen (Zero Black Bars, Square Pixels):** When unfolded on iPhone Duo, the SNES PPU dynamically expands its render width (`256×224` up to `448×224`) to match the exact aspect ratio of the top half with 100% square pixels — and the bottom companion canvas dynamically resizes to fill its space edge-to-edge with zero squashing or stretching.
- **Framed Inner Hinge Seam:** Continuous rounded inner corners with a black center fold channel mirroring the iPhone Duo's outer hardware curves.
- **One-Tap Screen Swap (`⇅`):** Flip **Game on Bottom** (right above your thumb controls) or **Game on Top** anytime from the utility bar or `•••` menu.
- **Smart Closed-Landscape Mode:** Folding closed and rotating sideways switches to a full-width, zero-overlap game view with a slim bottom rail and hold-anywhere floating joystick — and automatically restores EarthBound's native on-screen SNES battle command HUD and rolling HP/PP boxes so you can fight without opening the companion drawer.

### Metal CRT Shaders & Rendering
- **Live CRT Presets (`•••` → CRT Filter):** **Off**, **PVM** (sharp broadcast scanlines), **Trinitron** (aperture grille + warm halation), and **Curved TV** (slot-mask + rounded tube bezel corners).
- **Individual Live Toggles:** Mix and match **Scanlines**, **Phosphor Mask**, **Glow / Bloom**, and **Curvature** in real time. Applied strictly to the game screen so the touch companion stays razor-sharp.
- **Quarter-Pixel Smooth Scrolling:** Preserves EarthboundDS's smooth sub-pixel camera glide even with CRT shaders enabled, plus OLED 2 px orbit shift and idle dimming.

### Steady-Speed Fast Forward Audio & Text Speed
- **Normal `1×` Music During Fast Forward:** Toggling **`FF`** speeds gameplay up to `4×` while inversely scaling the SNES SPC700/APU clock to `1/4×`, so EarthBound's soundtrack keeps playing smoothly at normal `1×` pitch and tempo with zero chipmunk speedup or stuttering.
- **Text Scroll Speed Override (`•••` → Text Scroll Speed):** Switch live between **Game** (your save's setting), **Fast** (native 1 frame/letter + snappy battle waits), and **Instant** (skips the per-letter wait loop while keeping HP/PP rolling and animations intact).

### Touch-First RPG Controls & Controllers
- **Hybrid Mode (Default):**
  - Pixel-art EarthBound utility bar above the companion (**`Menu`**, **`Run`** toggle, **`Bike`**, **`FF`** toggle, **`⇅`** swap, **`•••`**) rendered with EarthBound's real ROM pixel font.
  - Seamless bottom thumb deck with a **borderless floating-origin `(0, 0)` pixelated analog stick** (touch anywhere in the bottom-left zone to anchor), **`Back / Run`**, and bezel-rounded **`Talk / OK`**.
  - **Direct Touch-to-Move on the game screen:** Tap anywhere on the ground/door/NPC to walk straight there via 60 Hz world-coordinate steering, hold-and-lead to follow your finger, or tap Ness/dialogue to Talk/Advance.
- **4 Control Styles (`•••`):** `Hybrid` · `Touch` (no stick) · `Pad` (classic flanking SNES pad) · `Controller` (gamepad only).
- **Physical Controllers & Keyboards:** Full `GameController` support (MFi, DualSense, Xbox, Switch Pro, PlayCase — including `L2`/`R2` tab switching, `L3`/`R3` paging, and right-stick scroll) plus hardware keyboard support. Connecting a controller automatically hides on-screen controls so the companion expands to 100%.

### Dual-Screen Companion (`src/engine`)
- **Party:** Animated sprites (including Ness's pajamas), centered battle/party HP & PP odometers, and a 2/3 stats+goods + 1/3 whole-party split (`Wallet`, `ATM`, `Now`).
- **Goods & Battle Goods:** Chunky **4-column grids** with `2×` (`32×32`) pixel-art item icons, live equipment comparisons, and direct **Use / Give / Drop** actions.
- **Map & Travel:** Live auto-drawn world & indoor maps with animated unexplored purple fog, mission markers, and one-tap Teleport Travel once learned.
- **Adventure & Photo Album:** Spoiler-free main and side missions, optional hints, and a full photo album of Fuzzy Pickles shots.
- **Stats & Compendium:** Play time odometer, completion bars, and a **two-column** scrollable Items & Enemies/Bosses compendium with full-height detail dossiers.
- **Touch Battles, Menus & Keyboard:** Full touch battles (with tap-anywhere victory advance), touch menus, touch naming keyboard, `.srm` battery save import, CoreHaptics for all 9 game haptic events, and optional **RetroAchievements** sign-in.

## RetroAchievements

Optional. Sign in under `Settings > Achievements` with your [retroachievements.org](https://retroachievements.org) account to earn the EarthBound set in **softcore** mode. Your password is sent once to sign in and never stored; only the login token is kept locally. Without signing in, the app makes zero network requests.

## Building from Source

Requires Xcode and [XcodeGen](https://github.com/yonaskolb/XcodeGen) (`brew install xcodegen`).

```bash
cd ios
xcodegen generate
open EarthboundDuo.xcodeproj
```

Or build an unsigned sideloadable `.ipa` directly from the command line:

```bash
ios/tools/build-ipa.sh
```

See [ios/README.md](ios/README.md) for simulator, device deploy, and TestFlight scripts. Android (`android/`) and Desktop SDL2 (`CMakeLists.txt`) targets from upstream remain intact as well.

## Repository Layout

- `ios/`: Native SwiftUI + Metal + Objective-C++ iPhone Duo / iOS app (`EarthboundDuo`) and build scripts
- `src/engine/`: Shared C++17 engine, runtime patches, companion UI, guide, tracker, and world map
- `third_party/lakesnes/`: LakeSnes SNES core with widescreen rendering, smooth scroll, and inverse APU clock scaling
- `third_party/rcheevos/`: RetroAchievements C client
- `android/` & `tools/`: Upstream Android (AYN Thor) shell and headless test tools

## Credits & License

Upstream EarthboundDS engine, companion UI, and AYN Thor app by [dylosama/EarthboundDS](https://github.com/dylosama/EarthboundDS) (MIT). Native iOS / iPhone Duo port, Metal CRT shaders, touch-first controls, and Duo layouts by Shelby Klein under the same [MIT License](LICENSE). Third-party notices are listed in [THIRD_PARTY_NOTICES.md](THIRD_PARTY_NOTICES.md).

EarthBound is a trademark of its respective owners; this project is not affiliated with or endorsed by them.
