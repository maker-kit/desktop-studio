#!/bin/zsh
set -euo pipefail

# Manual only: this connects app A to the shared MQTT and 8787 acceptance runtime.
SCRIPT_DIR=${0:A:h}
ARCHIVE_ROOT=${SCRIPT_DIR:h:h}
DESKTOP_REPO_ROOT=${ARCHIVE_ROOT:h:h}
MAKER_KIT_ROOT=${DESKTOP_REPO_ROOT:h}
DEMO_ENV=${CAVO_IOT_DEMO_ENV:-$MAKER_KIT_ROOT/maker-cloud/deploy/.demo-env}
SOURCE=$SCRIPT_DIR/v13-native-acceptance.ts
NATIVE_BINDING=${CAVO_NATIVE_BINDING:-$ARCHIVE_ROOT/native/iot-bridge/iot-bridge.darwin-arm64.node}
OUTPUT=$(mktemp "${TMPDIR:-/tmp}/xt-v13-native-acceptance.XXXXXX.mjs")

cleanup() {
  rm -f -- "$OUTPUT"
}
trap cleanup EXIT

if [[ -f "$DEMO_ENV" ]]; then
  set -a
  . "$DEMO_ENV"
  set +a
fi

export CAVO_IOT_BROKER_URL="${CAVO_IOT_BROKER_URL:-${IOT_TEST_BROKER_URL:-}}"
export CAVO_IOT_APP_ID=A
export CAVO_IOT_APP_PASSWORD="${CAVO_IOT_APP_PASSWORD:-${IOT_TEST_APP_A_PASSWORD:-}}"
export CAVO_IOT_DEVICE_ID=A
export CAVO_IOT_CLOUD_URL="${CAVO_IOT_CLOUD_URL:-http://127.0.0.1:8080}"
export CAVO_IOT_OWNER_ID="${CAVO_IOT_OWNER_ID:-demo-owner}"
export CAVO_NATIVE_BINDING="$NATIVE_BINDING"

: "${CAVO_IOT_BROKER_URL:?set CAVO_IOT_BROKER_URL or IOT_TEST_BROKER_URL}"
: "${CAVO_IOT_APP_PASSWORD:?set CAVO_IOT_APP_PASSWORD or IOT_TEST_APP_A_PASSWORD}"
[[ -f "$SOURCE" ]] || { print -u2 "missing harness source: $SOURCE"; exit 1; }
[[ -f "$CAVO_NATIVE_BINDING" ]] || { print -u2 "missing native binding: $CAVO_NATIVE_BINDING"; exit 1; }

unset AWS_ACCESS_KEY_ID AWS_SECRET_ACCESS_KEY
unset IOT_TEST_APP_A_PASSWORD IOT_TEST_APP_B_PASSWORD IOT_TEST_DEVICE_A_PASSWORD
unset IOT_TEST_CLOUD_PASSWORD IOT_TEST_DATABASE_URL

"$ARCHIVE_ROOT/node_modules/.bin/esbuild" "$SOURCE" \
  --bundle \
  --platform=node \
  --format=esm \
  --target=node24 \
  --log-level=warning \
  --outfile="$OUTPUT"

/usr/bin/env node "$OUTPUT"
