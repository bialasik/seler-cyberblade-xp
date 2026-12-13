#!/usr/bin/env bash
# Import nowszego sterownika Tridenta 6.50.6077 (kopia z Tecry, work/tecra/bak6077/) do Ghidry
# w trybie headless, jak scripts/analyze.sh: HAL i ICD OpenGL (PE), .drv (NE), VxD (LE spłaszczone).
# Eksport do work/out6077/. Wynik (dekompilacja kodu Tridenta) zostaje lokalnie: nie commitować,
# nie publikować. Cel: interoperacyjność (porównanie z 6046, ICD OpenGL Tridenta).
set -euo pipefail
cd "$(dirname "$0")/.."
GHIDRA=${GHIDRA_HOME:-$(ls -d opt/ghidra_*_PUBLIC | head -1)}
IN=work/tecra/bak6077
OUT=work/out6077
FLAT=work/flat6077
mkdir -p work/ghidra "$OUT" "$FLAT"
H="$GHIDRA/support/analyzeHeadless"
P="work/ghidra trident6077"
for f in TRID9910.DLL TRIDICDF.DLL; do
  $H $P -overwrite -import "$IN/$f" -scriptPath tools/ghidra \
    -postScript FixupFunctions.java \
    -postScript RepairCode.java \
    -postScript ExportDecomp.java "$OUT" \
    -postScript ExportListing.java "$OUT"
done
$H $P -overwrite -import "$IN/TRID9910.DRV" -scriptPath tools/ghidra \
  -postScript RepairCode.java \
  -postScript ExportDecomp.java "$OUT" \
  -postScript ExportListing.java "$OUT"
for v in TVDD9910 VGARTD TGUIMM THOTKEY; do
  python3 -I tools/le2flat.py "$IN/$v.VXD" "$FLAT/$v.bin" > "$FLAT/$v.map.txt"
  ddb=$(awk '/\(DDB\)/ {print $(NF-1)}' "$FLAT/$v.map.txt")
  size=$(awk '/^base/ {print $4}' "$FLAT/$v.map.txt")
  end=$(printf '%x' $((0xc0000000 + size)))
  $H $P -overwrite -import "$FLAT/$v.bin" -noanalysis \
    -loader BinaryLoader -loader-baseAddr 0xc0000000 -processor x86:LE:32:default -scriptPath tools/ghidra \
    -postScript VxdSetup.java "${ddb#0x}" c0000000 "$end" \
    -postScript ExportDecomp.java "$OUT" \
    -postScript ExportListing.java "$OUT"
done
