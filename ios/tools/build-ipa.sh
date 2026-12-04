#!/bin/zsh
# Build a clean, unsigned arm64 Release .ipa ready for sideloading
# (AltStore, SideStore, Sideloadly, LiveContainer, TrollStore, etc.).
set -euo pipefail
cd "$(dirname "$0")/.."

xcodegen generate >/dev/null

DERIVED="build/DerivedDataIPA"
rm -rf "$DERIVED/Build/Products/Release-iphoneos/EarthboundDuo.app"

xcodebuild \
  -project EarthboundDuo.xcodeproj \
  -scheme EarthboundDuo \
  -configuration Release \
  -destination "generic/platform=iOS" \
  -derivedDataPath "$DERIVED" \
  CODE_SIGNING_ALLOWED=NO \
  CODE_SIGNING_REQUIRED=NO \
  CODE_SIGN_IDENTITY="" \
  -quiet build

APP="$DERIVED/Build/Products/Release-iphoneos/EarthboundDuo.app"
VER=$(/usr/libexec/PlistBuddy -c "Print :CFBundleShortVersionString" "$APP/Info.plist")
BUILD=$(/usr/libexec/PlistBuddy -c "Print :CFBundleVersion" "$APP/Info.plist")
OUT="${1:-build/EarthBoundDuo-${VER}-b${BUILD}.ipa}"

STAGE=$(mktemp -d)
trap 'rm -rf "$STAGE"' EXIT
mkdir -p "$STAGE/Payload"
cp -R "$APP" "$STAGE/Payload/EarthboundDuo.app"
rm -rf "$STAGE/Payload/EarthboundDuo.app/_CodeSignature" \
       "$STAGE/Payload/EarthboundDuo.app/embedded.mobileprovision"

mkdir -p "$(dirname "$OUT")"
rm -f "$OUT"
(cd "$STAGE" && zip -qry - Payload) > "$OUT"

echo "Built IPA: $(pwd)/$OUT"
ls -lh "$OUT"
