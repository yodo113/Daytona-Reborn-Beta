#!/bin/bash
# Open in Finder or run with /bin/bash. No administrative access required.
set -eu
cd "$(dirname "$0")"
if [[ "$(uname -s)" != Darwin ]]; then
    echo "This test is for macOS."
    exit 1
fi
if ! /usr/bin/xcode-select -p >/dev/null 2>&1; then
    echo "Install Apple's Command Line Tools in the dialog, then open START HERE.command again."
    /usr/bin/xcode-select --install || true
    exit 1
fi
echo "Daytona Reborn · Mac playtest"
echo "This builds your private app here. It downloads build tools and libraries."
echo "Your ROM stays on this Mac. Cancel the file picker to stop."
umask 077
set -o pipefail
if /usr/bin/python3 -u "Source/platform/macos/prepare.py" 2>&1 | /usr/bin/tee "Setup.log"; then
    exit 0
fi
echo "Setup stopped. See Setup.log in this folder. Please keep personal paths private."
exit 1
