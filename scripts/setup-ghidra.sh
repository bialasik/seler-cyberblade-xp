#!/usr/bin/env bash
# Pobiera Ghidrę 12.1.3 do opt/ i sprawdza sumę SHA-256. Wymaga Javy 21, curl, unzip, python3.
set -euo pipefail
cd "$(dirname "$0")/.."
TAG="Ghidra_12.1.3_build"
SHA="93a5d11a9ad510622acaaf908c556a7b9b764d338e78a7567f3689bf5081fd54"
mkdir -p opt
URL=$(curl -fsSL "https://api.github.com/repos/NationalSecurityAgency/ghidra/releases/tags/$TAG" |
  python3 -I -c 'import json,sys; print([a["browser_download_url"] for a in json.load(sys.stdin)["assets"] if a["name"].endswith(".zip")][0])')
echo "Pobieram $URL"
curl -fL -o opt/ghidra.zip "$URL"
echo "$SHA  opt/ghidra.zip" | sha256sum -c -
unzip -q -o opt/ghidra.zip -d opt
echo "Gotowe: $(ls -d opt/ghidra_*_PUBLIC)"
