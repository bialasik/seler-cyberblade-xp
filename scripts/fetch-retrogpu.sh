#!/usr/bin/env bash
# Pobiera RetroGPU (MIT) w ustalonej wersji do work/ext/RetroGPU: testy zgodności Glide i obrazy
# wzorcowe dla glide/tests (docs-pl/43-plan-glide.md). Niczego z repozytorium nie uruchamia.
set -euo pipefail
cd "$(dirname "$0")/.."
SHA=096fcfb37dec32ad7989db8cdb03e576bad4032d
D=work/ext/RetroGPU
if [ "$(git -C $D rev-parse HEAD 2>/dev/null)" != $SHA ] || [ ! -d $D/.git ]; then
    rm -rf $D
    mkdir -p $D
    git -C $D init -q
    git -C $D fetch -q --depth 1 https://github.com/ranulphus/RetroGPU $SHA
    git -C $D checkout -q FETCH_HEAD
fi
echo "gotowe: $D"
