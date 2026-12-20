#!/usr/bin/env bash
# package.sh VERSION: builds the installation package dist/seler-driver-VERSION.zip from the
# build outputs (make -C gl, hal, cfg, setup first). Used by .github/workflows/release.yml.
# The package contains no Trident or Toshiba files: SETUP.EXE installs the Toshiba driver from
# T820VID8.EXE, which the user downloads from Toshiba (README.TXT in the package).
set -euo pipefail
cd "$(dirname "$0")/.."
ver=${1:?version}
[[ "$ver" =~ ^v?[0-9]+\.[0-9]+\.[0-9]+(-[a-zA-Z0-9.-]+)?$ ]] || {
    echo "Expected a version such as v1.2.3 or v1.2.3-rc.1" >&2
    exit 2
}
name=seler-driver-$ver
mkdir -p dist
stage=$(mktemp -d "$PWD/dist/.stage.XXXXXX")
trap 'rm -rf "$stage"' EXIT
out=$stage/$name
mkdir -p "$out/MANUAL"
cp setup/build/setup.exe "$out/SETUP.EXE"
cp hal/build/trid9910.dll "$out/TRID9910.DLL"
cp gl/build/tridgl.dll "$out/TRIDGL.DLL"
cp cfg/build/tridcfg.dll "$out/TRIDCFG.DLL"
cp gl/tridgl.reg "$out/MANUAL/TRIDGL.REG"
cp gl/untridgl.reg "$out/MANUAL/UNTRIDGL.REG"
cp cfg/tridcfg.reg "$out/MANUAL/TRIDCFG.REG"
cp cfg/untridcfg.reg "$out/MANUAL/UNTRIDCF.REG"
printf '[hal]\r\nmode=new\r\n' > "$out/MANUAL/HAL.INI"
cp work/ext/Mesa-7.8.2/docs/license.html "$out/MESA.HTM"
crlf() { awk '{ sub(/\r$/, ""); printf "%s\r\n", $0 }'; }
crlf < LICENSE > "$out/LICENSE.TXT"
sed "s/@VERSION@/$ver/" setup/README.TXT | crlf > "$out/README.TXT"
(cd "$out" && shasum -a 256 SETUP.EXE *.DLL | crlf > SHA256.TXT)
(
    cd "$stage"
    zip -q -r -X "$name.zip" "$name"
    unzip -tq "$name.zip"
    shasum -a 256 "$name.zip" > "$name.zip.sha256"
    mv "$name.zip" "$name.zip.sha256" ..
)
echo "dist/$name.zip"
