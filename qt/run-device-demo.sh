#!/bin/bash
set +x
set -euo pipefail

studio_root="$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")" && pwd)"
demo_env="${CAVO_DEMO_ENV_FILE:-$studio_root/../../maker-cloud/deploy/.demo-env}"
if [[ ! -r "$demo_env" ]]; then
    echo "Missing local demo credentials: configure CAVO_DEMO_ENV_FILE." >&2
    exit 1
fi
source "$demo_env"
: "${IOT_TEST_APP_B_PASSWORD:?App B demo credential is unavailable}"
export IOT_TEST_APP_B_PASSWORD

exec python3 - "$studio_root" "$@" <<'PY'
import json
import os
from pathlib import Path
import sys

root = Path(sys.argv[1])
program = sys.argv[2] if len(sys.argv) > 2 else str(root / "build/cavo-studio.app/Contents/MacOS/cavo-studio")
env = {
    key: value for key, value in os.environ.items()
    if key.startswith(("CAVO_", "QT_", "QSG_", "LC_", "DYLD_"))
    or key in {"PATH", "HOME", "TMPDIR", "LANG", "USER", "LOGNAME", "SHELL"}
}
env.update({
    "CAVO_IOT_APP_CONFIG": json.dumps({
        "app_id": "B",
        "broker": {"host": "127.0.0.1", "port": 1883, "tls": False,
                   "password": os.environ["IOT_TEST_APP_B_PASSWORD"], "connect_timeout_ms": 5000},
    }),
    "CAVO_IOT_APP_LIBRARY": str(root.parent.parent.parent / "iot-kit/sdk/target/release/libiot_app_ffi.dylib"),
    "CAVO_MAKER_SDK_LIBRARY": str(root.parent.parent / "maker-sdk/target/release/libmaker_sdk.dylib"),
    "CAVO_IOT_MAIN_TARGET": json.dumps({"role": "device", "id": "A"}),
    "CAVO_IOT_HTTP_URL": "http://127.0.0.1:8080",
    "CAVO_IOT_OWNER_ID": "demo-owner",
    "CAVO_IOT_DEVICE_ID": "A",
    "CAVO_IOT_WORKSPACE_ID": "bed-main",
})
env.pop("CAVO_IOT_CAMERA_TARGET", None)
os.execvpe(program, [program, *sys.argv[3:]], env)
PY
