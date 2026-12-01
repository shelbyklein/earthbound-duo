#!/bin/zsh
# Build a Release copy and install + launch it on a connected iOS device.
# Set DUO_DEVICE_ID=<udid> (from `xcrun devicectl list devices`) or pass it as $1.
set -e
cd "$(dirname "$0")/.." || exit 1
DEV="${1:-${DUO_DEVICE_ID:-}}"
if [[ -z "$DEV" ]]; then
  DEV=$(xcrun devicectl list devices 2>/dev/null | awk '/physical/ && /available/ { for (i=1;i<=NF;i++) if ($i ~ /^[0-9A-F]{8}-[0-9A-F]{16}$/) { print $i; exit } }')
fi
if [[ -z "$DEV" ]]; then
  echo "Usage: DUO_DEVICE_ID=<udid> tools/device.sh   (or pass UDID as first arg)" >&2
  exit 1
fi
xcodegen generate >/dev/null
source ~/.appstoreconnect/config
xcodebuild -project EarthboundDuo.xcodeproj -scheme EarthboundDuo -configuration Release -destination "id=$DEV" \
  -derivedDataPath build -allowProvisioningUpdates \
  -authenticationKeyPath "$HOME/.appstoreconnect/private_keys/AuthKey_${KEY_ID}.p8" \
  -authenticationKeyID "$KEY_ID" -authenticationKeyIssuerID "$ISSUER_ID" -quiet build
xcrun devicectl device install app --device "$DEV" build/Build/Products/Release-iphoneos/EarthboundDuo.app
xcrun devicectl device process launch --device "$DEV" --terminate-existing -- com.shelbyklein.earthboundduo
