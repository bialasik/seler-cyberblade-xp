# Przekazanie prac (stan 13.12.2026, commit `e795eaf` i następne)

Dokument dla kolejnego agenta. Zasady prawne i bezpieczeństwa są w `CLAUDE.md`; tutaj jest to,
czego nie widać w kodzie: stan stanowiska, sposób pracy, wyniki, ślepe uliczki i otwarte tematy.

**Aktualizacja 23.12.2026 (32 bpp).** [OpenGL w 32 bpp](42-opengl-32bpp.md): ICD rysuje układem także
przy celu 32 bpp, w oknie i z Flipem, z buforem Z24S8 albo Z16, z szablonem i alfą celu. Quake 3
`demo001` w 32 bpp z Z24S8: 45,7 fps w 640×480 i 15,5 w 1024×768, 16 bpp bez zmian. Ogranicza
przepustowość pamięci karty, nie sterownik. Opcje dla szybkości, domyślnie wyłączone: `z16=1`
(55,0 i 21,3 fps) i `zslice=8` (47,9 i 16,5 fps). Po drodze naprawione dwa błędy: swrast z Z16
czytał i zapisywał pamięć DOS-u (linie z wzorkiem i wygładzone, także w 16 bpp), a `sqclip`
i `alphaclip` przy Z24S8 gubiły piksele, bo górna krawędź nożyczek zmienia w układzie Z trójkąta.
Nowe testy: `GLBENCH` `h H A D B E G`, `PIPETEST f g z`.

**Aktualizacja 22.12.2026 (potoki i szyna).** [Potoki, szyna, pamięć podręczna tekstur](40-potoki-i-szyna.md):
oba potoki pracują (1,99 piksela na takt przy 133 MHz), szyna pamięci ma 64 bity i nie ma drugiego
portu. Rezerwa to tekstury biegnące w poprzek wierszy ekranu: rysowanie pasami 64 px skraca czas
do 3,9 raza w teście syntetycznym (`TEXCACHE`), ale w grach daje 0–3,4%, a w GLExcess do 2,6 raza w jednej scenie (opcja ICD `texstrip`,
[docs/41](41-plan-pasy-tekstur.md); `texstrip=1` domyślnie od 23.12.2026, wgrane na Tecrę, kopia poprzedniego ICD: `C:\TRIDTEST\TGL1223.BAK` i
`work/tecra/bak-tridgl-1223/`).
**Do zbadania:** 22.12 w trakcie serii Serious Sama sterta AGP DirectDraw przestała wydawać pamięć na tekstury
(w logu ICD „braku miejsca w AGP” przy szczycie 0 KB), także z `texstrip=0` i we wszystkich następnych programach.
Quake 3 `r_picmip 0` spadł wtedy do 26,6 fps z `texstrip=2` (normalnie 28,8). Restart Windows naprawił. Przebieg wcześniej liniowy adres
sterty przesunął się o 4 MB (`fpVidMem` d1317000 → d1717000). Przyczyna nieznana. Przed pomiarami sprawdzać ten wiersz logu. Przy dwóch teksturach i włączonym teście Z układ sam z siebie
zapisuje w pojedynczych pikselach Z przesunięte o krok; przy jednej teksturze nigdy.

**Aktualizacja 21.12.2026 (multitekstura).** [Druga jednostka tekstur](38-druga-jednostka-tekstur.md):
w Quake 3 druga jednostka kosztuje praktycznie stały czas na piksel świata. Stała mapa
światła (0,0% pola q3dm7), paleta, mapy w AGP (`agptex=3`, demo bez zmian) odpadają.
Zostają tylko nadpisania świata. Naprawiony błąd ICD: tekstura z mipmapami na jednostce 1
była próbkowana o tyle poziomów za nisko, ile gniazd zajmuje jednostka 0. Bity 0–9 rejestru
0x2D34 to przy mipmapach przesunięcie LOD, a nie gniazdo; sprawdzone `GLBENCH m y`. W
perspektywie jednostka 1 i tak wybiera dokładniejsze poziomy niż GL (prawdopodobnie
ograniczenie układu). W Quake 3 zmienia się tylko niebo (druga warstwa chmur ostrzejsza,
jak w GL), czas bez zmian. Oryginał używa 12 gniazd, ICD 10 (do sprawdzenia). Nowe testy
`GLBENCH p` P18–P27 i `m y`, `tools/tecra/q3/lmconst.py`.

**Plan prac wydajnościowych 19.12.2026:** [docs/27](27-plan-wydajnosci.md) (etapy W0–W5
na podstawie listy z docs/15, z weryfikacją i korektami). Uwaga: w `git stash` są dziś
dwa wpisy (`{0}` DXT1, `{1}` cacheattrs/kickdraw), nie trzy jak niżej.

**Aktualizacja 19.12.2026.** [VBTRACE](24-tnl-pomiary-9910.md)
i [przechwycenie 7FDx z 6046](25-tnl-vertexbufenable-6046.md).
Sprawdzać również pierwszą klatkę. W małych partiach pierwsza była
uszkodzona, druga poprawna po przejściu na dane bezpośrednie.
Nie włączać VertexBufEnable w konfiguracji roboczej.
[Kontrole KY i KM](26-tnl-wybor-wierzcholka.md) wyjaśniają wybór XYZ
w 2A00h. W H i J stan DMA po klatce dotyczy już odcinka z Flip.
[KS–KN](30-tnl-pamiec-komendy-i-odrzucanie.md) potwierdziły kontynuację
komendy między listami i zachowanie starych pól po odrzuceniu trójkąta.
Przy analizie RHW sprawdzić również 2A28h i 2A68h po masce 21h.
[Kontynuacja komend w ICD](31-kontynuacja-komend.md) działa jako
`cmdreuse=1` w nowej kompilacji. Domyślnie 0. Testy z prywatnego katalogu
`C:\TRIDTEST\CR31` wykazały krótszy strumień bez mierzalnego przyspieszenia.
Systemowa DLL pozostała bez zmian.

[Pasy Z16](32-pasy-z16.md) w nowym ICD, eksperymentalne `zskip=4`,
domyślnie 0. W Q3 1024×768 czas dema spadł o 1,36%, w 68 wolnych klatkach
o 5,3%. W 640×480 średnia spadła z 50,9 do 50,0 FPS. `glFinish` nadal
czeka na GPU. `zskip=5` dodaje kosztowną kontrolę zawartości Z16.

**Aktualizacja 16.12.2026.** [OpenGL, Mesa i koszt klatki](14-opengl-mesa-i-koszt-klatki.md)
opisuje ścieżkę tablic w Mesie, Tridencie i TNT, duże warstwy z mieszaniem
oraz tło po Clear. Zawiera nowy przekrój istniejących danych 1024×768.
Propozycje pozostają niezaimplementowane. Nie było nowych testów.

**Aktualizacja 15.12.2026.** [Analiza architektury i wydajności](13-architektura-i-wydajnosc.md)
obejmuje DirectDraw, D3D i OpenGL w różnych aplikacjach. Zawiera porównanie 6046,
6077 i TNT, protokół przydziału list, korekty mapy rejestrów i propozycje dalszych prac.
Priorytetem jest wydajność przy zachowaniu zgodności w wielu programach.

## Jak pracujemy z użytkownikiem

- Rozmowa i dokumentacja po polsku. Pewność wniosków: pewne / prawdopodobne / do sprawdzenia.
- **Przed każdym commitem pytać**, w osobnym ostatnim akapicie, z listą plików. Commit na `main`,
  **bez push**. Wiadomość commita kończy się linią
  `Co-Authored-By: Claude Opus 5.5 <noreply@anthropic.com>`.
- Przed uruchomieniem czegoś na Tecrze napisać, co pojawi się na jej ekranie i jak długo potrwa
  (użytkownik patrzy na laptopa).
- Wszystkie testy wykonujemy **bez ditheringu** (`dither=0`, domyślne w ICD).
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
  - `C:\WINDOWS\SYSTEM\TRIDGL.DLL`: ICD z 23.12.2026 z obsługą 32 bpp (`docs/42`), `texstrip=1`,
    `lazyfinish=1` i `flip=1` domyślnie (`docs/29`), 2 095 616 B, SHA-256 `138fd035…`. Zawiera też dwie
    starsze zmiany w `gl/` (powtórzone prostokąty w pbufferze, zapis `GRID.BIN`). Poprzedni ICD (`1faaff36…`):
    `C:\TRIDTEST\TGLPRE32.BAK` i `work/tecra/bak-tridgl-pre32/`.
  - `C:\TRIDTEST\TRIDGL.INI`: `[gl] log=0`. Logi sterownika są na co dzień
    wyłączone (SSD); `tecractl.py log on` włącza je na czas debugowania, `log off` wyłącza.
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
| `glini.sh ["linia;linia"]` | `TRIDGL.INI` na Tecrze; bez argumentu przywraca `[gl] log=0` (robić po każdej serii) |
| `glrun.sh NAZWA "ini" [cvar wartość ...]` | INI, potem `q3run.sh` i profil klatki z logu ICD |
| `glbz.sh NAZWA "ini"` | `GLBENCH z` i porównanie 9 obrazów ze wzorcem `work/results/g4b/vr1` (oczekiwane same zera) |
| `gldl.sh NAZWA "ini"` | `GLBENCH l` (światła dynamiczne) ze zrzutami 210–212 |
| `bmpdiff.py A B N...` | różne piksele między `glbN.bmp` w dwóch katalogach |

Pułapka: w zsh zmienna z `"r_mode 6"` nie dzieli się na słowa, więc gra dostaje jeden argument
i go ignoruje (tak powstał błędny pomiar „1024×768” w 640×480). Pary cvar–wartość podawać jako
osobne argumenty. Starsze wyniki leżą w `work/results/g5/` (tam pisały wcześniejsze wersje skryptów).

Narzędzia profilu w ICD (`TRIDGL.INI`): `log=1` (profil klatki przy zamknięciu kontekstu),
`frametimes=1` + `tools/tecra/frametimes.py`, `coverage=1|2|3` + `tools/tecra/glcoverage.py`,
`nokick=1` (cała praca CPU bez układu, obraz pusty).

## Wyniki (Quake 3 `demo001`, 16 bpp, `dither=0`)

| Tryb | fps | Uwagi |
| --- | ---: | --- |
| 640×480 pełny ekran | 48,9–49,0 | z `sqclip=1` (bez: 47,9–48,0) |
| 640×480 okno | ok. 45 | |
| 1024×768 pełny ekran | 23,4 | z `sqclip=1` (bez: 22,7); sama praca CPU (`nokick`) 58,2 |
| granica CPU (G0, tryb null) | 77,7 | gra + rdzeń Mesy bez rysowania |
| 1024×768 pełny ekran, `flip=1` i `lazyfinish=1` | 27,3 | powtórzone 14.12, pełne efekty, odstępstwo od glFinish |
| 1024×768 pełny ekran, `frontsort=1`, `flip=1`, `lazyfinish=1` | 27,9 | eksperymentalne, pełne efekty, ocena obrazu w docs/09 |
| 1024×768 pełny ekran, dodatkowo `alphaclip=1` z `frontsort=1`, `flip=1`, `lazyfinish=1` | 28,2 | q35-aclip, dither=0, bez redukcji efektów |
| 640×480 pełny ekran, `lazyfinish=1` | 57,0 | także z Flipem |

**Cel 35 fps przy zachowaniu wyglądu gry.** Z `frontsort=1` i `alphaclip=1` brakuje ok. 6,91 ms z 35,48 ms na klatkę.
Po tym przebiegu zmieniono przygotowanie rejestrów tekstur i obcinanie wielokątów,
dodano opcjonalne `sqclip=2`. Te zmiany sprawdzono tylko na hoście. Na Tecrze
przywrócono bibliotekę z poprawką wyjścia i wcześniejszy INI.
W 1024×768 układ ogranicza zarówno rysowanie świata z dwiema teksturami i Z,
jak i nakładanie efektów przy wybuchach. W 640×480 z `lazyfinish=1` rośnie znaczenie CPU.
Wyniki, korekta pomiaru Z i propozycje są na końcu [docs/09](09-wydajnosc-opengl-16bpp.md).
Do porównania scen służy `tools/tecra/q3/impact.py`. Przed kolejną serią sprawdzić
bieżący INI na Tecrze. W serii `goal35` zastano także `zalways=1`.

## Sprawdzone i odrzucone (nie powtarzać bez nowego pomysłu)

Opisy w `docs/09`, kod nieudanych prób w `git stash`:
- `stash@{0}` Starsza próba Flipa bez `lazyfinish` w 640×480. Obecny Flip w połączeniu z `lazyfinish` pomaga w 1024×768.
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

**Direct3D (25.12.2026):** opcje HAL-a `maxq=2` i `opaque=1` (sama usypia, gdy się nie opłaca) domyślnie włączone, `z16` domyślnie wyłączona; na Tecrze włączone wszystkie, z `maxq=1`: Need for Speed III 1024×768×16
36,3 → 27,9 ms na klatkę, kolejka 3 → 0 czekających klatek. Dalej: nieprzezroczyste tekstury (krok 3b, [44](44-plan-nfs3-d3d.md) p. 4b: policzone, zysk 1,7–2,1 ms na klatkę). Pomiar jednym
poleceniem: `tools/tecra/nfs3/nfsrun.py`, 3DMark: `mark2000.py` w tym samym katalogu. Kopie poprzednich HAL-i: `work/tecra/TRID9910-przed-z16.DLL`, `TRID9910-przed-opaque.DLL`, `TRID9910-przed-guard.DLL`, `TRID9910-przed-texup.DLL`, `TRID9910-przed-bramka.DLL`.

**GTA III (25.12.2026):** zacięcia po 5 sekund usunięte opcją HAL-a `guard` (domyślnie włączona): układ stawał na trójkątach wychodzących poza jego zakres współrzędnych
([45](45-gta3-zaciecia.md)). Krótkie szarpnięcia przy dogrywaniu tekstur usuwa `texup=2` (p. 4 tamże; domyślnie wyłączona, na Tecrze włączona). Do sprawdzenia dłuższą grą. Pomiar: `tools/tecra/gta3/gtarun.py`.

1. **G6, solidność** (`docs/07`): przełączanie na pełnoekranowy DOS w trakcie OpenGL i D3D
   w oknie (E1), zmiany trybu, wygaszony ekran (Blt zwraca `DDERR_SURFACEBUSY`, odczyt pamięci
   karty daje jedynki), długie pętle stabilności, zestaw zgodności OpenGL (glean). Test DOS wymaga
   użytkownika przy Tecrze.
2. **32 bpp:** zrobione ([docs/42](42-opengl-32bpp.md)). Zostaje decyzja użytkownika, czy `zslice=8` ma być
   domyślne (Z 21 zamiast 24 bitów).
3. **Wydajność 1024×768:** `coverage=3` zmierzył ok. 325 tys. nadpisań
   świata na klatkę i 0,6 tys. pikseli powtórnego Clear bez użycia. Patrz koniec
   docs/09. Na Tecrze jest ICD z poprawką powrotu na pulpit po Flipie
   (zweryfikowane w `goal35-exit`, 0x216C = 0x06000000 po zamknięciu gry).
4. **Tryb `new` HAL-a** (`docs/06`): N2/N3 (własne listy i `DrawPrimitives2` dla D3D) dają
   w pełnym ekranie najwyżej kilka procent; E1 (`e1=1`, D3D w oknie bez opróżniania) czeka na
   test przełączania na DOS.
5. **Nierozstrzygnięte w rejestrach** (`docs/08`, koniec): m.in. blok 0x2A00–0x2AAC
   (prawdopodobnie gniazda wierzchołków), 0x2F40–0x2F50, ukryty 0x2F10 (Flip z kontekstem D3D).

## Rady dla prac nad `VertexBufEnable` (ścieżka C, pakiety 0x7FD0–0x7FD5)

Stan: `docs/12` (GEOPROBE: żaden wariant 7FDx nie dał obrazu, część słów pakietu układ
czytał jako współrzędne), `docs/03` (format pakietu z kodu HAL-a, pomiar 11,7 ms zamiast
1 ms i zawieszenie 7 s z `VertexBufEnable`=1), `docs/05` (pomiar). Rady z 14.12.2026:

**Najpierw rozstrzygnąć, czy ścieżka C w ogóle działa na tym układzie.**
- Objaw z GEOPROBE (słowa 0x7FD5… czytane jako X, Y, Z) wygląda tak, jakby dekoder listy
  nie znał tych pakietów w obecnym stanie silnika. Prawdopodobnie brakuje ustawienia, które
  oryginał robi tylko z `VertexBufEnable`=1 (rejestr przez MMIO przy `DriverInit` albo przy
  tworzeniu kontekstu, nie w liście). Do sprawdzenia w `work/out/trid9910.dll.c`: gdzie
  czytana jest flaga z `tConfig` i które zapisy MMIO i pola kontekstu od niej zależą
  (`docs/03`: pole +0x4E8, tablica +0x41C…+0x420). To tańsze i bezpieczniejsze niż kolejne
  próby na ślepo.
- Zapis list oryginału już istnieje: pośrednik z `[hal] capture=KB`
  (`tecractl.py hal-new --capture 512`), `CAPDUMP.EXE`, `tools/tecra/capdec.py` (`docs/05`, D1).
  Jeden przebieg `D3DBENCH` z `VertexBufEnable`=1 da rzeczywistą listę z 7FDx. Porównać
  słowo w słowo z listą z GEOPROBE: kolejność, oba słowa `0xFF80…` (komenda i format),
  indeksy w osobnych słowach, terminator `0x7FD04210`, dopełnienie do 16 B.
- Dopóki zapis nie pokaże działającej listy, nie wnioskować z braku obrazu.

**Czy to się w ogóle opłaci (bez tego nie integrować z ICD).**
- Quake 3 przez nasz ICD: w 640×480 z `lazyfinish=1` granicą jest CPU (ok. 17,5 ms na
  klatkę), a cała ścieżka sprzętowa ICD (kopia wierzchołków, stan, listy) kosztuje ok. 4 ms
  CPU. `vreuse` już wysyła jeden wierzchołek na trójkąt w paskach i wachlarzach. Pobieranie
  przez układ oszczędzi tylko część kopii (5–9 słów na wierzchołek), więc realnie kilka
  procent w 640×480 i nic w 1024×768 (tam granicą jest wypełnianie, `docs/09`).
- Warunek wejścia: w syntetycznej liście z małymi trójkątami (bez kosztu wypełnienia)
  pobieranie musi kosztować układ nie więcej niż kopia przez CPU, czyli ok. 23 ns na słowo
  listy (`LISTTEST`). Oryginał był 10 razy wolniejszy, więc to nie jest oczywiste. Warto
  porównać bufor wierzchołków w AGP i w pamięci karty: układ może czytać AGP pojedynczymi,
  drogimi odczytami na każdy indeks.

**Bezpieczeństwo Tecry i innych prac.**
- `VertexBufEnable` zmienia w HAL-u podział pamięci AGP na listy. Nasz ICD pożycza od
  oryginału 2 z 4 buforów list (`hw: listy:` i `hw:   bufor N` w `C:\TRIDTEST\TRIDGL.LOG`).
  Po każdej próbie: usunąć wartość z `tConfig`, sprawdzić eksportem rejestru, że jej nie ma,
  zrestartować Tecrę i sprawdzić w logu ICD, że są 4 bufory po 3072 KB i 2 wolne, zanim
  ktokolwiek zmierzy OpenGL.
- Program, który zapisuje rejestr, powinien przywracać wartość w każdej ścieżce wyjścia;
  na wypadek zawieszenia trzymać na Tecrze plik `.reg` z poprawnym stanem.
- Na Tecrze pracuje naraz jeden agent. Przed uruchomieniem czegokolwiek zapytać użytkownika,
  czy nie trwa inny pomiar (`pgrep -fl tecractl` pokazuje tylko własne procesy na tym Macu).
- Zawieszenie układu = twardy restart przez użytkownika. Przed próbą 7FDx: obraz kontrolny,
  krótki limit czekania (np. 200 ms) i wyjście bez dalszych list po przekroczeniu.

**Gdyby jednak działało i się opłacało: wejście do ICD.**
- Tylko jako opcja `TRIDGL.INI`, domyślnie wyłączona, z pomiarem `GLBENCH z` (9 obrazów
  identycznych ze wzorcem) i Quake 3 przed i po.
- Listy ICD: każde wejście przez `tgl_list_room`, a w kodzie, który czyta albo pisze
  `tgl_list`, najpierw `tgl_list_take()` (wątek `lazyfinish` może trzymać listę, `gl/hw.c`).
  Bufor wierzchołków nie może być nadpisany, zanim układ skończy listę, która go czyta:
  śledzić to numerem listy, jak tekstury (`used_epoch` w `gl/hwtex.c`, `tgl_done_epoch`).
- Miejsce w kodzie: emisja wierzchołków w `gl/hwtri.c` (funkcje z `vw` słów na wierzchołek
  i ścieżka `vreuse`).
- Własne pliki (`docs/12`, `geoprobe.c`, `tlprobe.c`, `tnlcaps.c`, `vbbench.h`,
  `agplist.h`, `tools/tnlcompare.py`, zmiany w `d3dbench.c`, `listtest.c`, Makefile,
  `docs/01`, `docs/03`, akapit w `docs/07`) scommitować osobno, po pytaniu użytkownika.
  Opisy pakietów własnymi słowami, bez kodu Tridenta (`CLAUDE.md`).

## Gdzie czego szukać

| Temat | Dokument / plik |
| --- | --- |
| zasady, układ repozytorium | `CLAUDE.md` |
| rejestry 2D, listy, HAL oryginału | `docs/03`, `docs/06` |
| rejestry 3D, formaty, kombinery, MMIO | `docs/08` |
| ICD: architektura, etapy G0–G5, opcje INI | `docs/07` |
| wydajność 16 bpp, wszystkie pomiary G5 | `docs/09` |
| porównanie z Rivą TNT/TNT2 (oszacowanie z testów w sieci) | `docs/28` |
| stanowisko i narzędzia | `docs/05`, `tools/tecra/` |
| kod ICD | `gl/hwtri.c` (stan, trójkąty, sqclip, alphacut), `gl/hwtex.c` (tekstury), `gl/hw.c` (listy, owner), `gl/surf.c` (bufory), `gl/icd.c` (INI, eksporty) |
