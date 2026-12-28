#!/bin/sh
# Build and test with the host Qt. Pass --package first to also create a DEB or DMG.
set -eu

root=$(CDPATH='' cd -- "$(dirname -- "$0")/.." && pwd)
case $(uname -s) in
    Linux) platform=linux ;;
    Darwin) platform=macos ;;
    *) echo "This script supports Linux and macOS." >&2; exit 2 ;;
esac
build=${INKK_BUILD_DIR:-"$root/build-$platform"}
package=false
if [ "${1:-}" = --package ]; then
    package=true
    shift
fi

cmake -S "$root" -B "$build" -G Ninja -DCMAKE_BUILD_TYPE=Release -DBUILD_TESTING=ON "$@"
cmake --build "$build" --parallel "${CMAKE_BUILD_PARALLEL_LEVEL:-3}"
ctest --test-dir "$build" --output-on-failure --timeout 120

if "$package"; then
    cpack --config "$build/CPackConfig.cmake" -B "${INKK_DIST_DIR:-"$root/dist"}"
fi
