# Przekazanie prac (stan 13.12.2026, commit `e795eaf` i następne)

Dokument dla kolejnego agenta. Zasady prawne i bezpieczeństwa są w `CLAUDE.md`; tutaj jest to,
czego nie widać w kodzie: stan stanowiska, sposób pracy, wyniki, ślepe uliczki i otwarte tematy.

## Jak pracujemy z użytkownikiem

- Rozmowa i dokumentacja po polsku. Pewność wniosków: pewne / prawdopodobne / do sprawdzenia.
- **Przed każdym commitem pytać**, w osobnym ostatnim akapicie, z listą plików. Commit na `main`,
  **bez push**. Wiadomość commita kończy się linią
  `Co-Authored-By: Claude Opus 5.5 <noreply@anthropic.com>`.
- Przed uruchomieniem czegoś na Tecrze napisać, co pojawi się na jej ekranie i jak długo potrwa
  (użytkownik patrzy na laptopa).
- Wydajność mierzymy **bez ditheringu** (`dither=0`, domyślne w ICD).
- **Nie zmieniamy taktowania pamięci ani układu** (MCLK, zegar silnika, timingi), także na próbę.
- Opcje zmieniające obraz tylko jako opcje w `TRIDGL.INI`, domyślnie wyłączone, opisane
  w `docs/07` (sekcja „Opcje zmieniające obraz”).
- Cel: OpenGL solidny i wydajny jak na kartach klasy TNT2, gra docelowa Quake 3, priorytet
  to fps w 16 bpp (640×480 i 1024×768).

## Stanowisko testowe (szczegóły `docs/05`)

- Tecra pod `192.168.1.82` (stałe IP), agent `TAGENT.EXE` v5 (blokuje usypianie i wygaszacz).
  `python3 -I tools/tecra/tecractl.py ping|info|put|get|run|ls|watch|stats ...`.
- Gdy agent nie odpowiada: `tecractl.py watch -v --seconds 6` pokazuje puls i działający program.
  Brak pulsu przy odpowiadającym pingu zwykle oznacza zawieszony układ: poprosić użytkownika
  o twardy restart (przytrzymanie zasilania).
- Na Tecrze teraz:
  - `C:\WINDOWS\SYSTEM\TRID9910.DLL`: nasz pośrednik HAL, `C:\TRIDTEST\HAL.INI`: `mode=new`, grupy
    `blt lock flip status queue` włączone (nie zmieniany w ostatnich sesjach).
  - `C:\WINDOWS\SYSTEM\TRIDGL.DLL`: ICD z opcjami `lazyfinish` i `flip` (obie domyślnie
    wyłączone; dla Quake 3 najszybciej obie naraz, `docs/07`), 14.12.2026.
  - `C:\TRIDTEST\TRIDGL.INI`: tylko `[gl] log=1` (log do `C:\TRIDTEST\TRIDGL.LOG`).
  - Quake 3 Arena Demo 1.11 w `C:\Q3ADEMO` (uruchamiać z `--cwd C:\Q3ADEMO`, inaczej brak
    `default.cfg`). W `DEMOQ3\SCREENSHOTS` i `C:\TRIDTEST\Q3G0` leżą stare zrzuty do usunięcia.
  - Programy testowe w `C:\TRIDTEST` (`GLBENCH.EXE` z opcjami `z`, `p`, `m`, `l`, `MMIOSCAN.EXE`, ...).
- Budowanie: `cd gl && make` (ICD), `cd hal && make` (HAL), `cd tools/tecra/bench && make`.
  Wgranie ICD: `tecractl.py put gl/build/tridgl.dll 'C:\WINDOWS\SYSTEM\TRIDGL.DLL'` (bez restartu,
  działa od następnego programu OpenGL). HAL: `tecractl.py deploy-hal hal/build/trid9910.dll`
  (restart Tecry).

## Skrypty pomiarowe (`tools/tecra/q3/`)

| Skrypt | Do czego |
| --- | --- |
| `q3run.sh NAZWA [cvar wartość ...]` | `timedemo demo001` (domyślnie okno 640×480, picmip 1, światła dynamiczne); np. `q3run.sh x1024 r_fullscreen 1 r_mode 6`; wyniki w `work/results/q3/` |
| `glini.sh ["linia;linia"]` | `TRIDGL.INI` na Tecrze; bez argumentu przywraca `[gl] log=1` (robić po każdej serii) |
| `glrun.sh NAZWA "ini" [cvar wartość ...]` | INI, potem `q3run.sh` i profil klatki z logu ICD |
| `glbz.sh NAZWA "ini"` | `GLBENCH z` i porównanie 9 obrazów ze wzorcem `work/results/g4b/vr1` (oczekiwane same zera) |
| `gldl.sh NAZWA "ini"` | `GLBENCH l` (światła dynamiczne) ze zrzutami 210–212 |
| `bmpdiff.py A B N...` | różne piksele między `glbN.bmp` w dwóch katalogach |

Pułapka: w zsh zmienna z `"r_mode 6"` nie dzieli się na słowa, więc gra dostaje jeden argument
i go ignoruje (tak powstał błędny pomiar „1024×768” w 640×480). Pary cvar–wartość podawać jako
osobne argumenty. Starsze wyniki leżą w `work/results/g5/` (tam pisały wcześniejsze wersje skryptów).

Narzędzia profilu w ICD (`TRIDGL.INI`): `log=1` (profil klatki przy zamknięciu kontekstu),
`frametimes=1` + `tools/tecra/frametimes.py`, `coverage=1|2` + `tools/tecra/glcoverage.py`,
`nokick=1` (cała praca CPU bez układu, obraz pusty).

## Wyniki (Quake 3 `demo001`, 16 bpp, `dither=0`)

| Tryb | fps | Uwagi |
| --- | ---: | --- |
| 640×480 pełny ekran | 48,9–49,0 | z `sqclip=1` (bez: 47,9–48,0) |
| 640×480 okno | ok. 45 | |
| 1024×768 pełny ekran | 23,4 | z `sqclip=1` (bez: 22,7); sama praca CPU (`nokick`) 58,2 |
| granica CPU (G0, tryb null) | 77,7 | gra + rdzeń Mesy bez rysowania |

Granicą jest wypełnianie pikseli przez układ (jeden potok, 64-bitowa SDRAM): w 640×480 układ
pracuje ok. 21 ms na klatkę prawie bez przerwy, w 1024×768 ok. 44 ms. Przy wybuchach koszt
rośnie przez światła dynamiczne (już obcinane, `sqclip`) i dym/krew (sprite'y SRC_ALPHA,
geometria pokrywa się z teksturą). Szczegóły i budżet układu: `docs/09`.

## Sprawdzone i odrzucone (nie powtarzać bez nowego pomysłu)

Opisy w `docs/09`, kod nieudanych prób w `git stash`:
- `stash@{0}` Flip w pełnym ekranie zamiast kopii: działa, 0 zysku (kopia 2D nie wydłuża klatki).
- `stash@{1}` tekstury DXT1 w karcie: teksturowanie 2× wolniejsze, przy dwóch jednostkach
  zawieszenie układu (twardy restart).
- `stash@{2}` `cacheattrs` i `kickdraw`: bez zysku; razem gra się zamknęła.
- Flagi kompilatora (SSE, `-O3`): bez zysku. Asembler: najgorętszy kod CPU to już asembler Mesy.
- Odroczenie SwapBuffers, przełączanie buforów, skracanie bloków tekstur, większy pitch,
  selektywne aktualizacje stanu, wcześniejsze uruchamianie list (pytanie 1 z `docs/06`).
- Przycinanie przezroczystych narożników sprite'ów (`coverage=2`): za mały zysk.
- Próg alfa w układzie: fragment odrzucony testem alfa kosztuje ok. 70% rysowanego; zostało
  jako opcja `alphacut` (pomija też całe trójkąty), domyślnie 0, +4% przy N = 32.
- HAL jako wąskie gardło: w czasie gry nie dostaje wywołań na klatkę.
- Sprzętowe T&L: brak śladu w sterownikach 6046 i 6077 i w odczycie MMIO (`docs/03`, `docs/08`);
  i tak by nie pomogło (granica w wypełnianiu).
- Kafelkowanie tekstur, tekstury w AGP, drugi port pamięci (`ZDualPort`): bez zysku albo brak
  w tym układzie.

## Otwarte tematy

1. **G6, solidność** (`docs/07`): przełączanie na pełnoekranowy DOS w trakcie OpenGL i D3D
   w oknie (E1), zmiany trybu, wygaszony ekran (Blt zwraca `DDERR_SURFACEBUSY`, odczyt pamięci
   karty daje jedynki), długie pętle stabilności, zestaw zgodności OpenGL (glean). Test DOS wymaga
   użytkownika przy Tecrze.
2. **32 bpp:** dziś bufory 32-bitowe rysuje procesor (`eval_buffers` w `gl/hwtri.c` przyjmuje
   tylko 565). Kodowanie celu 32-bitowego jest w `docs/08`.
3. **Wydajność 1024×768:** zostały głównie opcje zmieniające obraz. Bez zmiany obrazu można
   jeszcze sprawdzić overdraw świata (piksele odrzucane przez Z też kosztują: 8 warstw
   odrzuconych 9,6 ms w 640×480) i porównać klatki Quake 3 z `sqclip=1` i bez (dotąd tylko
   `GLBENCH`).
4. **Tryb `new` HAL-a** (`docs/06`): N2/N3 (własne listy i `DrawPrimitives2` dla D3D) dają
   w pełnym ekranie najwyżej kilka procent; E1 (`e1=1`, D3D w oknie bez opróżniania) czeka na
   test przełączania na DOS.
5. **Nierozstrzygnięte w rejestrach** (`docs/08`, koniec): m.in. blok 0x2A00–0x2AAC
   (prawdopodobnie gniazda wierzchołków), 0x2F40–0x2F50, ukryty 0x2F10 (Flip z kontekstem D3D).

## Gdzie czego szukać

| Temat | Dokument / plik |
| --- | --- |
| zasady, układ repozytorium | `CLAUDE.md` |
| rejestry 2D, listy, HAL oryginału | `docs/03`, `docs/06` |
| rejestry 3D, formaty, kombinery, MMIO | `docs/08` |
| ICD: architektura, etapy G0–G5, opcje INI | `docs/07` |
| wydajność 16 bpp, wszystkie pomiary G5 | `docs/09` |
| stanowisko i narzędzia | `docs/05`, `tools/tecra/` |
| kod ICD | `gl/hwtri.c` (stan, trójkąty, sqclip, alphacut), `gl/hwtex.c` (tekstury), `gl/hw.c` (listy, owner), `gl/surf.c` (bufory), `gl/icd.c` (INI, eksporty) |
