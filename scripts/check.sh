#!/bin/sh
set -eu
cd "$(dirname "$0")/.."

case "${1:-}" in
  '') npm run build
      npm run test:preview ;;
  --package) npm run package ;;
  *) echo 'Usage: sh scripts/check.sh [--package]' >&2
     exit 2 ;;
esac

npm run test:glb
if [ -n "${OPENSCAD:-}" ] || command -v openscad >/dev/null 2>&1; then
  npm run test:scad
fi
