#!/bin/bash
set -eu
cd "$(dirname "$0")"
if [ "$(uname -s)" != Darwin ]; then echo "macOS requis. Aucun fichier modifié."; exit 2; fi
if ! /usr/bin/xcode-select -p >/dev/null 2>&1 || ! /usr/bin/xcrun --find clang++ >/dev/null 2>&1; then
    echo "Les outils en ligne de commande Apple (Xcode Command Line Tools) sont requis. Installe-les via Apple, puis rouvre ce fichier."; exit 2
fi
umask 077
exec /usr/bin/python3 -B -u "$PWD/installer.py" --sonde
