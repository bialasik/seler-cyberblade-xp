#!/usr/bin/env bash
# Rozpakowuje pakiet sterownika do work/raw (WinZip SFX) i work/files (rozwinięte SZDD, małe litery).
# Niczego z pakietu nie uruchamia.
set -euo pipefail
cd "$(dirname "$0")/.."
PKG=${1:-vendor/t820vid8.exe}
SHA="5fccacbe3d2da8c791a7b5d9e9ce612e5451a244a9566b8855eefd75b56bda3c"
echo "$SHA  $PKG" | sha256sum -c -
rm -rf work/raw work/files
mkdir -p work/raw work/files
unzip -q -o "$PKG" -d work/raw
python3 -I tools/szdd.py work/raw work/files
