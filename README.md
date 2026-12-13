# tecra-xp-driver

Projekt szybszego sterownika grafiki Windows 98 dla Trident CyberBlade XP
(Toshiba Tecra 8200). Kontekst, zasady i stan prac: [CLAUDE.md](CLAUDE.md).
Dokumentacja: [docs/](docs/).

## Start

1. Skopiuj oryginalny pakiet Toshiby `t820vid8.exe` do `vendor/` (katalog jest ignorowany przez git).
2. `scripts/setup-ghidra.sh` (Java 21, ok. 570 MB pobierania). Pomiń, jeśli masz już
   Ghidrę 12.x: ustaw wtedy `GHIDRA_HOME` na jej katalog (ten z `support/analyzeHeadless`),
   np. z Homebrew `GHIDRA_HOME=/opt/homebrew/opt/ghidra/libexec`.
3. `scripts/unpack.sh`
4. `scripts/analyze.sh` → wyniki w `work/out/` (tylko lokalnie): HAL, sterownik 16-bit
   i cztery VxD (spłaszczone do `work/flat/`). Kolumna `status` w
   `*.functions.tsv`: `ok` (pełna dekompilacja), `partial`, `failed`, `import`.

Skrypty są pod bash (Linux, macOS, WSL na Windows).

## Budowanie nowego HAL-a

`brew install mingw-w64` (albo pakiet `gcc-mingw-w64-i686` w Linuksie), potem `cd hal && make`.
Wynik: `hal/build/trid9910.dll`, sprawdzony pod kątem Win98 przez `tools/pe9x.py`.
Szczegóły i test na Tecrze: [docs/04-budowanie-win98.md](docs/04-budowanie-win98.md).

## Budowanie sterownika OpenGL (ICD)

`scripts/fetch-mesa.sh` (źródła Mesy 7.8.2 do `work/ext/`), potem `cd gl && make`.
Wynik: `gl/build/tridgl.dll`, sprawdzony przez `tools/pe9x.py check-icd`.
Instalacja na Tecrze i wyniki: [docs/07-opengl.md](docs/07-opengl.md).
[Analiza wydajności w 16 bpp i profilowanie Quake 3](docs/09-wydajnosc-opengl-16bpp.md).

## Stanowisko testowe (Tecra w sieci lokalnej)

Agent: `cd tools/tecra/agent && make` → `build/tagent.exe`; programy testowe:
`cd tools/tecra/bench && make` → `build/ddtest.exe`, `build/d3dbench.exe`, `build/engtest.exe`, `build/fliptest.exe`, `build/glbench.exe` i inne. Sterowanie z Maca:
`python3 -I tools/tecra/tecractl.py --help` (najpierw `init --mac-ip …`, potem `serve-agent`).
Opis: [docs/05-testy-na-tecrze.md](docs/05-testy-na-tecrze.md).
