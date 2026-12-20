# Seler Driver for Trident CyberBlade XP

Sterownik Windows 98 dla Trident CyberBlade XP (Toshiba Tecra 8200).

*Windows 98 OpenGL ICD and DirectDraw/Direct3D HAL extension for the Trident CyberBlade XP
(PCI 1023:9910) in the Toshiba Tecra 8200, written from scratch. Documentation is in Polish.*

Nowy sterownik grafiki dla Windows 98, szybszy niż oryginalny sterownik Tridenta/Toshiby:

- **`gl/` – `TRIDGL.DLL`**: sprzętowy OpenGL (ICD) na rdzeniu Mesy 7.8.2. Oryginalny pakiet
  Toshiby ma tylko programowy OpenGL Microsoftu. Quake 3 Demo `demo001`, 16 bpp, pełny ekran:
  61,6 fps w 640×480 i 29,7 fps w 1024×768 (poziom Rivy TNT2 M64, `docs/28`).
- **`hal/` – `TRID9910.DLL`**: pośrednik HAL-a DirectDraw/Direct3D. Ładuje oryginalny HAL
  (`TRI9910O.DLL`) i w trybie `new` przejmuje część callbacków (Blt, Lock, Flip, statusy;
  `docs/06`). Udostępnia ICD dostęp do układu (`hal/tridicd.h`).
- **`cfg/` – `TRIDCFG.DLL`**: zakładka „3D Driver” we właściwościach ekranu (Zaawansowane)
  z ustawieniami ICD i HAL-a (`docs/29`).
- **`tools/`**: stanowisko testowe (agent na Tecrze, `tecractl.py`), programy pomiarowe,
  skrypty benchmarków gier, narzędzia analizy.
- **`docs/`** i [CLAUDE.md](CLAUDE.md): dokumentacja sprzętu, analiza oryginalnego sterownika (wyłącznie w celu
  współdziałania), plany i wyniki pomiarów. Zacząć od `docs/10-przekazanie.md`.

## Wymagania

- Toshiba Tecra 8200 (Trident CyberBlade XP, rewizja 0x63), Windows 98 SE.
- Zainstalowany sterownik Toshiby 6.50.6046 (`t820vid8.exe`, `TRID22.INF`). Tego
  repozytorium nie zawiera żadnych plików Tridenta ani Toshiby: `.drv`, VxD i oryginalny HAL
  pochodzą z pakietu producenta.
- Procesor z SSE (Pentium III) dla ścieżek SSE Mesy.

## Budowanie (macOS/Linux)

MinGW-w64 i686: `brew install mingw-w64` (albo pakiet `gcc-mingw-w64-i686` w Linuksie), Python 3,
GNU make. Skrypty są pod bash (Linux, macOS, WSL na Windows).

- HAL: `cd hal && make` → `hal/build/trid9910.dll`, sprawdzony pod kątem Win98 przez
  `tools/pe9x.py`. Szczegóły: [docs/04-budowanie-win98.md](docs/04-budowanie-win98.md).
- ICD: `scripts/fetch-mesa.sh` (źródła Mesy 7.8.2 do `work/ext/`), potem `cd gl && make` →
  `gl/build/tridgl.dll`, sprawdzony przez `tools/pe9x.py check-icd`. Wyniki:
  [docs/07-opengl.md](docs/07-opengl.md),
  [wydajność w 16 bpp i profilowanie Quake 3](docs/09-wydajnosc-opengl-16bpp.md).
- Zakładka: `cd cfg && make` → `cfg/build/tridcfg.dll`.

## Instalacja na Windows 98

1. W `C:\WINDOWS\SYSTEM` zmienić nazwę oryginalnego `TRID9910.DLL` na `TRI9910O.DLL`
   i skopiować tam `TRID9910.DLL`, `TRIDGL.DLL` i `TRIDCFG.DLL` z tego projektu.
2. Utworzyć `C:\TRIDTEST\HAL.INI` z wierszami `[hal]` i `mode=new` (bez pliku pośrednik
   działa jak oryginał, `mode=orig`).
3. Zarejestrować ICD: `regedit /s gl\tridgl.reg`. `gl\untridgl.reg` usuwa wpis i przywraca
   programowy OpenGL Microsoftu.
4. Zakładka: `regedit /s cfg\tridcfg.reg` (zakłada klucz `Display\0001`, jak na Tecrze;
   `cfg/untridcfg.reg` ją usuwa).
5. Ustawienia ICD w `C:\TRIDTEST\TRIDGL.INI` (`[gl]`, opis w `docs/29`), restart Windows.

Powrót do oryginału: przywrócić `TRI9910O.DLL` jako `TRID9910.DLL` i usunąć wpis ICD.

## Stanowisko testowe (Tecra w sieci lokalnej)

Agent: `cd tools/tecra/agent && make` → `build/tagent.exe`; programy testowe:
`cd tools/tecra/bench && make` → `build/ddtest.exe`, `build/d3dbench.exe`, `build/engtest.exe`, `build/fliptest.exe`, `build/glbench.exe` i inne. Sterowanie z Maca:
`python3 -I tools/tecra/tecractl.py --help` (najpierw `init --mac-ip …`, potem `serve-agent`).
Opis: [docs/05-testy-na-tecrze.md](docs/05-testy-na-tecrze.md).

## Analiza oryginalnego sterownika (lokalnie)

1. Skopiuj oryginalny pakiet Toshiby `t820vid8.exe` do `vendor/` (katalog jest ignorowany przez git).
2. `scripts/setup-ghidra.sh` (Java 21, ok. 570 MB pobierania). Pomiń, jeśli masz już
   Ghidrę 12.x: ustaw wtedy `GHIDRA_HOME` na jej katalog (ten z `support/analyzeHeadless`),
   np. z Homebrew `GHIDRA_HOME=/opt/homebrew/opt/ghidra/libexec`.
3. `scripts/unpack.sh`
4. `scripts/analyze.sh` → wyniki w `work/out/` (tylko lokalnie): HAL, sterownik 16-bit
   i cztery VxD (spłaszczone do `work/flat/`). Kolumna `status` w
   `*.functions.tsv`: `ok` (pełna dekompilacja), `partial`, `failed`, `import`.

Skrypty są pod bash (Linux, macOS, WSL na Windows).

## Zasady

- Dekompilacja oryginalnego sterownika wyłącznie w celu współdziałania (art. 75 ust. 2 pkt 3
  ustawy o prawie autorskim). Kodu Tridenta nie kopiujemy; rejestry i zachowanie opisujemy
  własnymi słowami, a sterownik piszemy od zera.
- Nie zmieniamy taktowania pamięci ani układu (MCLK, zegar silnika, timingi SDRAM).

## Licencja

Własny kod: MIT (`LICENSE`). Rdzeń OpenGL to Mesa 7.8.2 (MIT, © Brian Paul i inni),
pobierana osobno; łatki w `gl/mesa-patches/` są na licencji Mesy. Trident, CyberBlade,
Toshiba i Tecra to znaki towarowe swoich właścicieli; projekt nie jest z nimi związany.
