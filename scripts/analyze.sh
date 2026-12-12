#!/usr/bin/env bash
# Import HAL-a (PE), sterownika 16-bit (NE) i VxD (LE, spłaszczone) do Ghidry w trybie headless,
# eksport do work/out/.
# Wynik (dekompilacja kodu Tridenta) zostaje lokalnie: nie commitować, nie publikować.
set -euo pipefail
cd "$(dirname "$0")/.."
GHIDRA=${GHIDRA_HOME:-$(ls -d opt/ghidra_*_PUBLIC | head -1)}
mkdir -p work/ghidra work/out work/flat
H="$GHIDRA/support/analyzeHeadless"
"$H" work/ghidra trident -overwrite -import work/files/trid9910.dll -scriptPath tools/ghidra \
  -postScript FixupFunctions.java \
  -postScript RepairCode.java \
  -postScript ExportDecomp.java work/out \
  -postScript ExportListing.java work/out
"$H" work/ghidra trident -overwrite -import work/files/trid9910.drv -scriptPath tools/ghidra \
  -postScript RepairCode.java \
  -postScript ExportDecomp.java work/out \
  -postScript ExportListing.java work/out
# VxD (LE) do surowych obrazów z relokacjami, potem import jako x86:LE:32 pod 0xC0000000;
# VxdSetup.java rozkłada kod od DDB i zamienia wywołania usług (INT 20h) na nazwane sloty
for v in tvdd9910 vgartd tguimm thotkey; do
  python3 -I tools/le2flat.py "work/files/$v.vxd" "work/flat/$v.bin" > "work/flat/$v.map.txt"
  ddb=$(awk '/\(DDB\)/ {print $(NF-1)}' "work/flat/$v.map.txt")
  size=$(awk '/^base/ {print $4}' "work/flat/$v.map.txt")
  end=$(printf '%x' $((0xc0000000 + size)))
  "$H" work/ghidra trident -overwrite -import "work/flat/$v.bin" -noanalysis \
    -loader BinaryLoader -loader-baseAddr 0xc0000000 -processor x86:LE:32:default -scriptPath tools/ghidra \
    -postScript VxdSetup.java "${ddb#0x}" c0000000 "$end" \
    -postScript ExportDecomp.java work/out \
    -postScript ExportListing.java work/out
done
