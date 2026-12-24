# Budowanie nowego HAL-a pod Windows 98

Jak zbudować własny `trid9910.dll` na współczesnym komputerze (macOS, Linux) tak, żeby Windows 98 przyjął go jako HAL DirectDraw/Direct3D. Na razie dotyczy tylko 32-bitowego DLL-a. Sterownik 16-bitowy i VxD Toshiby zostają bez zmian (`docs/03-analiza-sterownika-win98.md`, „Pierwszy etap nowego sterownika”).

## Wymagania Win98 wobec HAL-a

Wymagania biorę z oryginalnego `trid9910.dll` (nagłówek PE, pewne) i z vmhal9x, HAL-a dla Win9x na licencji MIT, który działa tak samo. `tools/pe9x.py check` sprawdza je automatycznie. Oryginał przechodzi tę kontrolę.

| Cecha | Oryginał | Nowy DLL | Dlaczego |
| --- | --- | --- | --- |
| Format | PE32, i386, DLL | to samo | |
| Baza | 0xB00B0000 | 0xB0400000 (zmienna `BASE`) | wspólny obszar 0x80000000–0xBFFFFFFF; inna baza, bo pośrednik ładuje też oryginał |
| Sekcje | wszystkie poza `.reloc` mają `IMAGE_SCN_MEM_SHARED`; brak `.bss` | to samo (`pe9x.py fixup` po linkowaniu), ale z `.bss` | callbacki HAL-a są wołane z dowolnego procesu, więc kod i dane muszą być wspólne (prawdopodobne; tak samo wymaga README vmhal9x); czy Win98 dobrze obsługuje współdzielone `.bss`, do potwierdzenia na Tecrze |
| Tablica importów (IAT) | w `.idata` z prawem zapisu | prawo zapisu nadaje `pe9x.py fixup` | wpisuje do niej loader; GNU ld robi `.idata` tylko do odczytu |
| Wersja systemu / podsystemu | 4.0 / GUI 4.0 | 4.0 / GUI 4.0 | Win9x odrzuca obrazy z nowszą wersją podsystemu |
| Relokacje | są | są (`--enable-reloc-section`) | |
| TLS | brak | brak | Win9x nie obsługuje statycznego TLS w DLL ładowanych dynamicznie |
| Eksport | `DriverInit`, ordinal 1, bez dekoracji, `stdcall` (`RET 4`) | to samo (`trid9910.def`) | nazwę i punkt wejścia podaje `DD32BITDRIVERDATA` z `.drv` |
| Importy | KERNEL32, USER32, ADVAPI32, DDRAW, WINMM | KERNEL32, USER32 | wszystko poza tą listą (np. msvcrt) `pe9x.py` zgłasza jako błąd |
| CRT | MSVC 5.0, statycznie | brak (`-nostdlib`, `crt.c`) | nowe CRT MinGW importują funkcje, których Win98 nie ma |

Oryginał importuje też funkcje do wywołań 32→16 (`ThunkConnect32`, `K32Thk1632Prolog/Epilog`, `MapSLFix`, `UnMapSLFixArray`). mingw-w64 nie ma ich w bibliotece importów `kernel32`. Gdy będą potrzebne, zrobimy własną bibliotekę importów z pliku `.def` (`dlltool`).

## Narzędzia

| Do czego | Narzędzie | Uwagi |
| --- | --- | --- |
| 32-bitowy HAL (`.dll`) | MinGW-w64 GCC dla i686, `brew install mingw-w64` | tak budowany jest vmhal9x; sprawdzone z mingw-w64 14.0.0 i GCC 16.2.0, 1,4 GB po instalacji |
| Krok po linkowaniu i kontrola | Python 3, `tools/pe9x.py` | bez zależności |
| 16-bitowy `.drv`, VxD | Open Watcom | dopiero w etapie 4; MinGW nie tworzy plików NE ani LE |
| Nagłówki DDI (`ddrawi.h`, `d3dhal.h`) | Wine (LGPL) albo mingw-w64 | pośrednik ich nie potrzebuje; czy mingw-w64 ma wersje dla Win9x, do sprawdzenia po instalacji |

Dlaczego nie Open Watcom do DLL-a: dla 32-bitowego kodu GCC optymalizuje lepiej, a w HAL-u liczy się wydajność (`DrawPrimitives2`, kopiowanie wierzchołków). Dlaczego nie MSVC 6: nie działa natywnie na macOS ani Linuksie i nie jest wolny.

## Flagi kompilacji

Wszystkie są w `hal/Makefile`.

- `-march=pentium2`: bez SSE. Tecra ma Pentium III-M, ale czy Win98 SE zachowuje rejestry XMM przy przełączaniu zadań, trzeba sprawdzić na sprzęcie. `make check` przerywa budowanie, jeśli w kodzie pojawią się rejestry SSE/AVX.
- `-ffreestanding -nostdlib`, `-fno-tree-loop-distribute-patterns`: bez biblioteki standardowej. GCC nie zamieni pętli w `crt.c` na wywołanie samego `memcpy`.
- `-fno-common`: każda zmienna globalna ma jedną definicję (w `.data` albo `.bss`).
- `-Wl,--entry,_DllMain@12`: własny punkt wejścia zamiast startu CRT.
- `-Wl,--subsystem,windows:4.0`, `--major-os-version,4`: wersje jak w oryginale.
- `-Wl,--disable-dynamicbase,--disable-nxcompat`: flagi z Vista+, Win98 ich nie zna (vmhal9x robi tak samo).
- `-lgcc`: dzielenie 64-bitowe i sprawdzanie stosu (`___chkstk_ms`) bez CRT.

## Budowanie

```sh
brew install mingw-w64        # raz
cd hal && make                # build/trid9910.dll + kontrola pe9x.py
```

## Pierwszy test na Tecrze: pośrednik

Etap 1 planu (`docs/02-plan-windows-98.md`). Nowy `trid9910.dll` ładuje oryginał zapisany jako `tri9910o.dll` i przekazuje mu `DriverInit`. Każde wywołanie dopisuje linię do `C:\TRIDHAL.LOG` i do debuggera (`OutputDebugString`). Jeśli dxdiag działa jak przed podmianą, a log ma wpis, to Win98 przyjął DLL z naszego łańcucha narzędzi.

1. Uruchom ponownie w trybie MS-DOS: DLL w użyciu nie da się podmienić w działającym Windows.
2. `cd C:\WINDOWS\SYSTEM`, `copy trid9910.dll trid9910.bak`, `ren trid9910.dll tri9910o.dll`.
3. Skopiuj `hal/build/trid9910.dll` do `C:\WINDOWS\SYSTEM`.
4. Uruchom Windows, potem dxdiag: testy DirectDraw i Direct3D. Zajrzyj do `C:\TRIDHAL.LOG` (pełny log
   tylko przy `[hal] log=1` w `HAL.INI`, inaczej sam błąd startu).
5. Powrót do oryginału, znów w trybie MS-DOS: `del trid9910.dll`, `ren tri9910o.dll trid9910.dll`.

Do sprawdzenia w tym teście:

- Czy wynik `DriverInit` = 0 bezpiecznie wyłącza HAL. Tak kończy się pośrednik, gdy nie znajdzie oryginału.
- W kontekście którego procesu DirectDraw woła `DriverInit` i czy oryginał załadowany przez pośrednika żyje tak długo jak pośrednik.
- Czy baza 0xB0400000 nie koliduje z innym DLL-em we wspólnym obszarze. Obie biblioteki mają relokacje, więc kolizja nie powinna zatrzymać ładowania.

Emulator (86Box z Win98 SE) nie ma układu CyberBlade XP. Nadaje się najwyżej do sprawdzenia, czy Win98 w ogóle ładuje DLL (`LoadLibrary` z małego programu testowego), a nie do testów HAL-a.
