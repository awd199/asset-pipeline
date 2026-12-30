#!/bin/sh
set -eu
cd "$(dirname "$0")/.."

case "${1:-}" in
  ''|--package) ;;
  *) echo 'Usage: sh scripts/check.sh [--package]' >&2
     exit 2 ;;
esac

cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release -DBUILD_TESTING=ON
cmake --build build
ctest --test-dir build --output-on-failure
if [ "${1:-}" = --package ]; then
  cmake --build build --target package-win
fi
