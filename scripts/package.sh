#!/usr/bin/env bash
# package.sh VERSION: builds the installation package dist/seler-driver-VERSION.zip from the
# build outputs (make -C gl, hal, cfg, glide, glide/dos and make -C setup VERSION=VERSION first).
# Used by .github/workflows/release.yml.
set -euo pipefail
cd "$(dirname "$0")/.."
ver=${1:?version}
[[ "$ver" =~ ^v?[0-9]+\.[0-9]+\.[0-9]+(-[a-zA-Z0-9.-]+)?$ ]] || {
    echo "Expected a version such as v1.2.3 or v1.2.3-rc.1" >&2
    exit 2
}
# SETUP.EXE puts the version in the name Windows shows for the adapter.
LC_ALL=C tr '\0' '\n' < setup/build/setup.exe | LC_ALL=C grep -axqF "Seler Driver v${ver#v} for Cyberblade XP" || {
    echo "setup/build/setup.exe has a different version: run make -C setup VERSION=$ver" >&2
    exit 1
}
name=seler-driver-$ver
mkdir -p dist
stage=$(mktemp -d "$PWD/dist/.stage.XXXXXX")
trap 'rm -rf "$stage"' EXIT
out=$stage/$name
mkdir -p "$out/MANUAL" "$out/DOS"
cp vendor/t820vid8.exe "$out/T820VID8.EXE"
(
    cd "$out"
    echo '5fccacbe3d2da8c791a7b5d9e9ce612e5451a244a9566b8855eefd75b56bda3c  T820VID8.EXE' | shasum -a 256 -c -
)
cp setup/build/setup.exe "$out/SETUP.EXE"
cp hal/build/trid9910.dll "$out/TRID9910.DLL"
cp gl/build/tridgl.dll "$out/TRIDGL.DLL"
cp cfg/build/tridcfg.dll "$out/TRIDCFG.DLL"
cp glide/build/glide2x.dll "$out/GLIDE2X.DLL"
cp glide/build/glide3x.dll "$out/GLIDE3X.DLL"
cp glide/build/glide.dll "$out/GLIDE.DLL"
cp glide/dos/build/GLIDE2X.OVL "$out/DOS/GLIDE2X.OVL"
cp gl/tridgl.reg "$out/MANUAL/TRIDGL.REG"
cp gl/untridgl.reg "$out/MANUAL/UNTRIDGL.REG"
cp cfg/tridcfg.reg "$out/MANUAL/TRIDCFG.REG"
cp cfg/untridcfg.reg "$out/MANUAL/UNTRIDCF.REG"
cp glide/glide.reg "$out/MANUAL/GLIDE.REG"
cp glide/unglide.reg "$out/MANUAL/UNGLIDE.REG"
printf '[hal]\r\nmode=new\r\n' > "$out/MANUAL/HAL.INI"
cp work/ext/Mesa-7.8.2/docs/license.html "$out/MESA.HTM"
crlf() { awk '{ sub(/\r$/, ""); printf "%s\r\n", $0 }'; }
crlf < LICENSE > "$out/LICENSE.TXT"
crlf < glide/LICENSE.RetroGPU > "$out/RETROGPU.TXT"
sed "s/@VERSION@/$ver/" setup/README.TXT | crlf > "$out/README.TXT"
(cd "$out" && shasum -a 256 *.EXE *.DLL DOS/*.OVL | crlf > SHA256.TXT)
(
    cd "$stage"
    zip -q -r -X "$name.zip" "$name"
    unzip -tq "$name.zip"
    shasum -a 256 "$name.zip" > "$name.zip.sha256"
    mv "$name.zip" "$name.zip.sha256" ..
)
echo "dist/$name.zip"
