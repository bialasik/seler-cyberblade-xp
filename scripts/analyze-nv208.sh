#!/usr/bin/env bash
# Import sterownika NVIDIA Riva TNT2 dla Win9x (vendor/nvidia_9x_208/) do Ghidry w trybie headless,
# jak scripts/analyze-6077.sh: .drv (NE), DLL (PE), VxD (LE spłaszczone). Eksport do work/outnv208/.
# Wynik (dekompilacja kodu NVIDIA) zostaje lokalnie: nie commitować, nie publikować, nie kopiować
# kodu do naszego sterownika.
set -euo pipefail
cd "$(dirname "$0")/.."
GHIDRA=${GHIDRA_HOME:-$(ls -d opt/ghidra_*_PUBLIC | head -1)}
IN=vendor/nvidia_9x_208
OUT=work/outnv208
FLAT=work/flatnv208
mkdir -p work/ghidra "$OUT" "$FLAT"
H="$GHIDRA/support/analyzeHeadless"
P="work/ghidra nv208"
for f in NV4DD32.DLL NV4OGL.DLL NVARCH32.DLL; do
  $H $P -overwrite -import "$IN/$f" -scriptPath tools/ghidra \
    -postScript FixupFunctions.java \
    -postScript RepairCode.java \
    -postScript ExportDecomp.java "$OUT" \
    -postScript ExportListing.java "$OUT" || echo "BŁĄD: $f"
done
$H $P -overwrite -import "$IN/NV4DISP.DRV" -scriptPath tools/ghidra \
  -postScript RepairCode.java \
  -postScript FixOneDecomp.java 1010:508d \
  -postScript ExportDecomp.java "$OUT" \
  -postScript ExportListing.java "$OUT" || echo "BŁĄD: NV4DISP.DRV"
for v in NVMINI2 NVCORE; do
  python3 -I tools/le2flat.py "$IN/$v.VXD" "$FLAT/$v.bin" > "$FLAT/$v.map.txt" || { echo "BŁĄD: $v"; continue; }
  ddb=$(awk '/\(DDB\)/ {print $(NF-1)}' "$FLAT/$v.map.txt")
  size=$(awk '/^base/ {print $4}' "$FLAT/$v.map.txt")
  end=$(printf '%x' $((0xc0000000 + size)))
  $H $P -overwrite -import "$FLAT/$v.bin" -noanalysis \
    -loader BinaryLoader -loader-baseAddr 0xc0000000 -processor x86:LE:32:default -scriptPath tools/ghidra \
    -postScript VxdSetup.java "${ddb#0x}" c0000000 "$end" \
    -postScript ExportDecomp.java "$OUT" \
    -postScript ExportListing.java "$OUT" || echo "BŁĄD: $v"
done
echo KONIEC
