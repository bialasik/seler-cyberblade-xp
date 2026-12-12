# Szybszy sterownik Windows 98 dla Trident CyberBlade XP (Toshiba Tecra 8200)

Kontekst dla Claude Code. Dokumentacja i rozmowa po polsku.

## Cel

Nowy sterownik grafiki dla Windows 98, szybszy w 2D i 3D niż oryginalny sterownik
Tridenta/Toshiby. Kod piszemy od zera; oryginał analizujemy tylko po to, żeby
zrozumieć sprzęt (interoperacyjność).

## Sprzęt docelowy

- Toshiba Tecra 8200, Trident CyberBlade XP: PCI `1023:9910`, rewizja 0x63,
  subsystem `1179:0001`.
- 16 MB zewnętrznej SDRAM, AGP 4x, chipset Intel 815EM.
- Desktopowe Blade XP/T16/T64 mają ten sam ID 0x9910 (X.org rozróżnia je po
  subsystemie, bicie 0 SR5D i CR1F/CRC1).
- Brak sprzętowego T&L (brak kodu w sterowniku, caps = 0; plotka o
  „wyłączonym T&L” nie ma pokrycia w źródłach).

## Zasady prawne (obowiązkowe)

- Dekompilacja wyłącznie w celu interoperacyjności (pr. autorskie art. 75 ust. 2
  pkt 3; ograniczenia z ust. 3).
- **Nie kopiujemy kodu Tridenta** do nowego sterownika, nawet przepisanego 1:1.
  Opisujemy rejestry i zachowanie własnymi słowami, potem implementujemy od zera.
- **Nie commitujemy** binariów Tridenta/Toshiby ani wyników dekompilacji.
  `vendor/` i `work/` są w `.gitignore`. Nie publikujemy ich nigdzie.

## Bezpieczeństwo

- Pliki z pakietu sterownika to dane niezaufane: nie uruchamiać ich
  (`install.exe`, `*.exe` z pakietu), rozpakowywać do osobnego katalogu.
- Skrypty Pythona czytające te pliki uruchamiać z `python3 -I`, z katalogu
  repozytorium, podając ścieżki jako argumenty.

## Układ repozytorium

| Ścieżka | Zawartość |
| --- | --- |
| `docs/01-dossier-cyberblade-xp.md` | wszystko o układzie ze źródeł publicznych |
| `docs/02-plan-windows-98.md` | plan prac dla Windows 98 |
| `docs/03-analiza-sterownika-win98.md` | wyniki analizy oryginalnego sterownika (główny dokument techniczny) |
| `docs/04-budowanie-win98.md` | jak budować nowy HAL pod Win98: wymagania PE, narzędzia, test na Tecrze |
| `hal/` | nowy `trid9910.dll` (na razie pośrednik ładujący oryginał), `make` w tym katalogu |
| `tools/pe9x.py` | krok po linkowaniu (sekcje SHARED) i kontrola zgodności DLL z Win98 |
| `tools/szdd.py` | rozpakowuje pliki SZDD (`*._`) z pakietu |
| `tools/le2flat.py` | spłaszcza VxD (format LE) z relokacjami do importu w Ghidrze |
| `tools/regmap.py` | mapa: offset rejestru cieniowego w kontekście D3D → rejestr MMIO |
| `tools/ghidra/*.java` | skrypty headless Ghidry: eksport dekompilacji, listingu, dotworzenie funkcji |
| `scripts/setup-ghidra.sh` | pobiera Ghidrę 12.1.3 (wymaga Javy 21) |
| `scripts/unpack.sh` | rozpakowuje `vendor/t820vid8.exe` do `work/` |
| `scripts/analyze.sh` | import do Ghidry i eksport do `work/out/` |
| `vendor/` (ignorowany) | oryginalny `t820vid8.exe` (SHA-256 `5fccacbe3d2da8c791a7b5d9e9ce612e5451a244a9566b8855eefd75b56bda3c`) |
| `work/` (ignorowany) | rozpakowane pliki, projekt Ghidry, dekompilacja |

Dokumenty w `docs/` to eksport Claude Doc
https://claude.ai/artifact/9HTtLy8LqW6GXxgAPvApuv (stan z 2026-12-12).
Od teraz źródłem prawdy są pliki w `docs/`.

## Oryginalny sterownik Win98 w skrócie

Szczegóły i tabele: `docs/03-analiza-sterownika-win98.md`.

- Pakiet `t820vid8.exe`, sterownik 6.50.6046-003.22 z 30.01.2001, INF `TRID22.INF`.
  **Brak OpenGL ICD** dla Win98.
- `trid9910.drv` (NE 16-bit): ministerownik GDI na silniku DIB, 2D przez rejestry
  0x2124–0x2184. Jeszcze nieprzeanalizowany dokładnie.
- `trid9910.dll` (PE, image base 0xB00B0000): HAL DirectDraw/Direct3D (DX7, bez T&L).
  Jedyny eksport `DriverInit(dwContext)`: dostaje wskaźnik 16:16 na wspólną
  strukturę danych sterownika (G): G+0x4C MMIO, G+0x20 framebuffer, G+0x72 dane DD,
  G+0x16/0x7A urządzenia.
- `tvdd9910.vxd` (mini-VDD, IOCTL 0x8002 = przydział buforów AGP), `vgartd.vxd`
  (GART Tridenta).
- Listy komend: bus master od 0x2300 (0x234C długość, 0x2350 adres, 0x2368 start,
  0x2370 stan). Pakiet zapisu rejestru: `0x7F88_iiiM` + wartość,
  `iii = (reg-0x2000)/4`, `M` = maska bajtów. NOP `0xFF800000`.
- Trzy ścieżki rysowania: A = MMIO (port wierzchołka 0x2820–0x2864),
  B = lista komend z wierzchołkami kopiowanymi przez CPU (domyślna),
  C = lista komend z pobieraniem wierzchołków przez układ (pakiety 0x7FD0–0x7FD5,
  domyślnie wyłączona: `tConfig\VertexBufEnable`).
- Uwaga, poprawione błędy wcześniejszych notatek: 12 słów na trójkąt tylko w
  trybach wypełnienia punkty/siatka; culling na CPU tylko w ścieżkach A/B
  (w C robi go układ: 0x2C04 bit 27, bit 16 komendy).
- Główne straty wydajności (z kodu, niezmierzone): każdy Lock opróżnia cały
  potok; Clear i Blt też; pobieranie wierzchołków przez układ wyłączone;
  czekanie aktywnym odpytywaniem MMIO.

## Następne kroki

1. Rozpisać rejestry tekstur/kombinerów 0x2D00–0x2DD8 (funkcja 0xB00C0CC0) i
   bity formatu wierzchołka (kontekst +0x4E8, tablica +0x41C…+0x420).
2. Opisać przełączanie bufora ekranu (0xB00B4BCE, ukryty rejestr 0x2F10) i
   IOCTL 0x8002 w `tvdd9910.vxd`.
3. Pomiary bazowe na Tecrze (oryginał, potem z `VertexBufEnable`=1).
4. Pośrednik `hal/` przetestować na Tecrze (`docs/04-budowanie-win98.md`), potem
   rozbudować o pomiary callbacków; dalej własny `DriverInit` ze strukturą G.
   Oryginalne `.drv` i VxD zostają na razie bez zmian.
5. Toolchain wybrany: MinGW-w64 i686 dla 32-bitowego HAL-a (jak vmhal9x), Open Watcom
   dopiero dla `.drv`/VxD. Nagłówki DDI (`ddrawi.h`, `d3dhal.h`) z Wine albo mingw-w64
   (sprawdzić licencję przy dołączaniu).

## Konwencje

- Adresy funkcji jak w Ghidrze (`FUN_b00xxxxx`), rejestry jako offsety od BAR1 (MMIO).
- Pewność wniosków zaznaczać w dokumentacji (pewne / prawdopodobne / do sprawdzenia
  na sprzęcie).
