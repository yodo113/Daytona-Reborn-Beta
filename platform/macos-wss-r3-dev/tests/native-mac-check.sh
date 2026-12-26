#!/bin/sh
# Developer-only; run in this source-only kit on a native Intel or ARM64 Mac.
# No install, download, external service, GUI, ROM or user profile.
set -eu
[ "$#" -eq 1 ] || { echo "Usage: sh tests/native-mac-check.sh arm64|x86_64"; exit 2; }
arch=$1
case "$arch" in arm64|x86_64) ;; *) exit 2;; esac
test "$(uname -s)" = Darwin
test "$(uname -m)" = "$arch"
# Rosetta must not stand in for Intel hardware.
if [ "$(sysctl -n sysctl.proc_translated 2>/dev/null || echo 0)" = 1 ]; then echo "Rosetta is not native"; exit 2; fi
cd "$(dirname "$0")/.."
xcrun --find clang++
xcrun --show-sdk-path
cmake --version
# Build only in uniquely created temp dir. Logs to stdout; cleanup on success or failure.
D=$(mktemp -d)
trap 'rm -rf "$D"' EXIT
OFF="$D/off"; ON="$D/on"
cmake -S . -B "$OFF" -DCMAKE_OSX_ARCHITECTURES="$arch" -DCMAKE_BUILD_TYPE=Debug
cmake --build "$OFF" --parallel 2
ctest --test-dir "$OFF" --output-on-failure -V
test "$(lipo -archs "$OFF/probe")" = "$arch"
otool -L "$OFF/probe"
if otool -L "$OFF/probe"|grep -qi 'libcurl'; then echo "curl present in OFF"; exit 1;fi

# Explicit paths point to ALREADY INSTALLED native libraries; no brew install.
# CMake and actual executable (dladdr) independently check curl version/link.
export HOMEBREW_NO_AUTO_UPDATE=1 HOMEBREW_NO_ANALYTICS=1
if [ -z "${CURL_ROOT:-}" ] && command -v brew >/dev/null 2>&1; then CURL_ROOT=$(brew --prefix curl 2>/dev/null || :); fi
if [ -z "${OPENSSL_ROOT:-}" ] && command -v brew >/dev/null 2>&1; then OPENSSL_ROOT=$(brew --prefix openssl@3 2>/dev/null || :); fi
CURL_ROOT=${CURL_ROOT:-}
OPENSSL_ROOT=${OPENSSL_ROOT:-}
test -d "$CURL_ROOT" || { echo "BLOCKED: libcurl native >=8.14.1 (WS/WSS et resolver asynchrone) non préparée"; exit 3; }
test -d "$OPENSSL_ROOT" || { echo "BLOCKED: OpenSSL natif de fixture non préparé"; exit 3; }
test -x "$OPENSSL_ROOT/bin/openssl"
"$OPENSSL_ROOT/bin/openssl" version
cmake -S . -B "$ON" -DCMAKE_OSX_ARCHITECTURES="$arch" -DCMAKE_BUILD_TYPE=Debug -DM2_APPLE_WSS=ON \
  -DCMAKE_PREFIX_PATH="$CURL_ROOT;$OPENSSL_ROOT" -DCURL_ROOT="$CURL_ROOT" -DOPENSSL_ROOT_DIR="$OPENSSL_ROOT" \
  -DOPENSSL_EXE="$OPENSSL_ROOT/bin/openssl"
cmake --build "$ON" --parallel 2
for f in probe hello pair bridge_e2e; do
  test "$(lipo -archs "$ON/$f")" = "$arch"
  otool -L "$ON/$f"
done
ctest --test-dir "$ON" --output-on-failure -V
echo "PASS $arch native: OFF 2 tests, ON 4 tests; only private sockets."
