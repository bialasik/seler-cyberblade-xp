#!/usr/bin/env bash
# Pobiera źródła Mesy 7.8.2 (rdzeń OpenGL dla ICD, docs/07-opengl.md) do work/ext/Mesa-7.8.2.
# MD5 archiwum jest z noty wydania na docs.mesa3d.org, SHA-256 ustalone przy pierwszym pobraniu.
# Niczego z archiwum nie uruchamia; budowę robi gl/Makefile.
set -euo pipefail
cd "$(dirname "$0")/.."
VER=7.8.2
TAR=MesaLib-$VER.tar.bz2
URL=https://archive.mesa3d.org/older-versions/7.x/$VER/$TAR
MD5=6be2d343a0089bfd395ce02aaf8adb57
SHA=505bf418dceba05837f4ea1b1972b9620c35f8cb94bc4d1e6d573c15f562576d
mkdir -p work/ext/dl
if [ ! -f "work/ext/dl/$TAR" ]; then
    curl -f -L -o "work/ext/dl/$TAR.part" "$URL"
    mv "work/ext/dl/$TAR.part" "work/ext/dl/$TAR"
fi
echo "$SHA  work/ext/dl/$TAR" | shasum -a 256 -c -
got=$( (md5 -q "work/ext/dl/$TAR" 2>/dev/null || md5sum "work/ext/dl/$TAR" | cut -d' ' -f1) )
[ "$got" = "$MD5" ] || { echo "MD5 się nie zgadza: $got"; exit 1; }
rm -rf "work/ext/Mesa-$VER"
tar -C work/ext -xjf "work/ext/dl/$TAR"
echo "gotowe: work/ext/Mesa-$VER"
