#!/bin/sh
set -eu
cd "$(dirname "$0")"

export ELECTRON_MIRROR="${ELECTRON_MIRROR:-https://npmmirror.com/mirrors/electron/}"

if [ ! -x node_modules/.bin/electron ] || [ ! -x node_modules/.bin/electron-vite ]; then
  echo "Installing dependencies (first run only)..."
  if ! npm install --no-audit --no-fund; then
    echo "Default npm registry failed; retrying with npmmirror..."
    npm install --no-audit --no-fund --registry=https://registry.npmmirror.com
  fi
fi

npm run dev
