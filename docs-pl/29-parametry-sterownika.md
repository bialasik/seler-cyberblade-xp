# Parametry sterownika: TRIDGL.INI i HAL.INI

19.12.2026. Wszystkie przełączniki ICD OpenGL (`tridgl.dll`) i naszego HAL-a (`trid9910.dll`)
z wartościami domyślnymi i wpływem na obraz. Źródło: `gl/icd.c` (odczyt INI), `hal/proxy.c`,
`hal/newhal.c`, `hal/capture.c`; szczegóły i pomiary w docs/07, docs/09 i docs/27.

**Jak ustawiać.** ICD czyta `C:\TRIDTEST\TRIDGL.INI`, sekcja `[gl]`, liczby całkowite (oprócz
`fullshot`), raz przy załadowaniu DLL do procesu: zmiana działa od następnego uruchomienia
programu. Brak wpisu oznacza wartość domyślną z tabel. Na Tecrze plik zawiera tylko `log=0`
(`tools/tecra/q3/glini.sh` bez argumentów przywraca ten stan). HAL czyta `C:\TRIDTEST\HAL.INI`
przy `DriverInit`.

**„Zmienia obraz”** znaczy: obraz inny niż przy wyłączonym parametrze, ponad różnice między
dwoma przebiegami bez zmian (szum układu i gry, docs/27 W3.1). Wszystkie domyślne zmiany są
wizualnie niewidoczne; zgodnie z zasadą planu (docs/27) włączał je użytkownik.

## 1. Zmieniają obraz

| Parametr | Domyślnie | Stan domyślny | Co zmienia w obrazie | Zysk |
| --- | --- | --- | --- | --- |
| `zskip=4`/`5` | 0 | wyłączone | [Pasy Z16](32-pasy-z16.md) dla dużych efektów z mieszaniem. Nożyczki mogą zmienić zaokrąglenia. 5 dodaje kontrolę Z16 w VRAM | 4 w Q3 1024×768 skraca czas o 1,36%, w scenach 937–942 o 7,3% |
| `guard` | 1 | **włączone** (od 19.12.2026) | Trójkąty przecinające krawędź ekranu rysowane bez obcinania (pas ochronny układu): inna interpolacja w tych trójkątach, ok. 0,4 % pikseli klatki, 95 % z nich o 1–2 stopnie RGB565 | Quake 3: 640×480 +1,0 fps, 1024×768 +0,4 fps |
| `bgdefer` | 1 | **włączone** (od 19.12.2026) | Niebo (Z=1) rysowane po zasłaniającym świecie: kolor nieba przy krawędziach zasłon, kilkadziesiąt pikseli na klatkę o 1–2 poziomy (do 9/255) | 1024×768 24,0 → 24,8 fps |
| `alphaclip` | 2 | **włączone** (tryb 2, od 19.12.2026) | Duże sprite'y z mieszaniem rysowane z nożyczkami do obrysu niezerowej alfy: 49–163 px w GLBENCH v, do 15/255, jak sam `glScissor` | 1024×768 23,8 → 24,0 fps, p95 63,1 → 60,7 ms |
| `dither` | 0 | **dithering wyłączony** | Bez sprzętowego ditheringu przy `GL_DITHER` (domyślnie włączonym w OpenGL): w 16 bpp widoczne pasma zamiast rastra; `dither=1` włącza dithering układu i wyłącza wtedy `alphazero` | ok. 0,7 fps (alphazero działa) |
| `tex32` | 0 | **tekstury w 16 bitach** | Tekstury bez podanego rozmiaru (`GL_RGB`, `GL_RGBA`) w RGB565/ARGB4444 zamiast 8888: mniejsza głębia kolorów tekstur, jak w sterownikach 16 bpp klasy TNT2. Tak samo przy pulpicie 32 bpp | mniej pamięci karty i przepustowości; Quake 3 w 32 bpp z `tex32=1`: 640×480 45,7 → 44,3 fps |
| `lodfix` | 1 | **włączone** | Wybór poziomu mipmapy przesunięty o +2/32…+3/32, żeby progi zgadzały się z regułą OpenGL (układ zaniża lambda o 0–0,086). Obraz bliżej OpenGL niż bez poprawki; GLBENCH z bez zmian | — (poprawność) |
| `alphaclip=1` | 2 | wyłączone (stara wersja) | Obcinanie dużych sprite'ów do ośmiokąta z nowymi wierzchołkami: 139–487 px w GLBENCH, w grze ponad 150/255; przy Z24S8 działa jak 2 ([docs/42](42-opengl-32bpp.md)) | zastąpione przez tryb 2 |
| `alphaclip=3` | 2 | wyłączone, eksperyment | Pasy dla rozbryzgów 64×64, do 9/255 zmiany kanału; tylko Z16, przy Z24S8 działa jak 2 | GLBENCH u 25,24 → 24,07 ms, [docs/36](36-rozbryzgi.md) |
| `alphacut=N` | 0 | wyłączone | Pomija fragmenty z alfą ≤ N/255 przy mieszaniu (dym, krew, cząstki); każdy piksel zmienia się najwyżej o N/255 | 1024×768 23,4 → 24,4 fps przy N=32 |
| `texstrip` | 1 | **włączone** (poziom 1, od 23.12.2026) | Duże trójkąty z obróconą teksturą rysowane pionowymi pasami ([docs/41](41-plan-pasy-tekstur.md)): do ok. 1% pikseli o jeden poziom RGB565. 1: jedna tekstura, Z bez zmian; 2: także dwie, pojedyncze piksele z Z przesuniętym o krok | GLExcess scena 11 12 → 31 fps, całość +5%; Quake 3 1024×768 `r_picmip 0` z `2` 27,8 → 28,8 fps |
| `z16` | 0 | wyłączone | Tylko 32 bpp ([docs/42](42-opengl-32bpp.md)): formaty wyłącznie z buforem Z 16 bit. Dokładność Z jak w 16 bpp (przy bliskich powierzchniach może migotać), brak szablonu | Quake 3 w 32 bpp: 640×480 45,7 → 55,0 fps, 1024×768 15,5 → 21,3 fps |
| `zslice=N` | 0 | wyłączone | Tylko 32 bpp z Z 24+8 ([docs/42](42-opengl-32bpp.md)): bufor Z czyszczony co N-tą klatkę (N = 2, 4, 8, 16), Z traci 1–4 z 24 bitów, szablon zostaje. Sceny GLBENCH bez zmian ponad szum układu | Quake 3 w 32 bpp z `zslice=8`: 640×480 45,7 → 47,9 fps, 1024×768 15,5 → 16,5 fps |
| `frontsort` | 0 | wyłączone | Sortowanie grup nieprzezroczystych od bliższych: inna kolejność rysowania, efekt jak przy `bgdefer` | przy `bgdefer=1` brak, 640×480 wolniej (W3.2) |
| `sqclip=2` | 1 | wyłączone (tryb 1 domyślny) | Obcinanie także czarnych narożników dużych świateł bez mipmap; nie sprawdzone na Tecrze | nieznany |
| `tri=0`, `tex=0`, `hw=0`, `vram=0` | 1 | wyłączone (układ rysuje) | Rysowanie programowe Mesy (swrast) w części albo całości: inne filtrowanie, LOD i zaokrąglenia, wielokrotnie wolniej | — (wzorzec, diagnostyka) |
| `nokick=1` | 0 | wyłączone | Listy nie trafiają do układu: obraz czarny | — (pomiar kosztu CPU) |
| `null=1` | 0 | wyłączone | Bez rasteryzacji, Clear i wyświetlania: obraz pusty | — (pomiar granicy CPU) |

## 2. Bez zmiany obrazu: wydajność i zgodność

| Parametr | Domyślnie | Stan domyślny | Co robi | Uwagi |
| --- | --- | --- | --- | --- |
| `hw` | 1 | włączone | Dostęp do układu przez blok HAL-a (`TridHalIcd`); wymaga HAL-a w trybie `new` | 0: tylko swrast |
| `vram` | 1 | włączone | Bufory okien jako powierzchnie DirectDraw w pamięci karty (G3) | |
| `tri` | 1 | włączone | Trójkąty, linie i punkty rysuje układ z list ICD (G4) | |
| `tex` | 1 | włączone | Tekstury w pamięci karty, teksturowanie w układzie | |
| `lclear` | 1 | włączone | Clear silnikiem 2D wprost w liście ICD zamiast Blt HAL-a | |
| `lpresent` | 1 | włączone | Kopia na ekran (okno) w liście ICD zamiast Blt HAL-a | |
| `earlyclear` | 1 | włączone | Pełny Clear wysłany od razu do bezczynnego układu | 44,0 → 44,7 fps (okno) |
| `lazy` | 1 | włączone | Lista rośnie, dopóki układ pracuje | |
| `listkb=N` | 1 | 1 KB | Co ile KB sprawdzać, czy uruchomić listę | 4 = stare zachowanie |
| `vreuse` | 1 | włączone | Trójkąt dzielący krawędź z poprzednim wysyła jeden nowy wierzchołek | |
| `cmdreuse` | 0 | wyłączone | Pomija powtórzone nagłówki kolejnych trójkątów w jednej liście. Niezależne od `vreuse`. [Weryfikacja](31-kontynuacja-komend.md) | 4 B na pominięty nagłówek przed wyrównaniem |
| `alphazero` | 1 | włączone (tylko bez ditheringu) | Test alfa > 0 przy mieszaniu, w którym przezroczysty fragment nic nie zmienia | przy `dither=1` sam się wyłącza (inaczej zmieniałby obraz) |
| `sqclip` | 1 | włączone | Światła dynamiczne obcięte do kwadratu tekstury z czarnym brzegiem | 1024×768 22,7 → 23,4 fps |
| `lazyfinish` | 1 | **włączone** (od 20.12.2026, decyzja użytkownika) | `glFlush`, `glFinish` i kopia bez czekania na układ; **odstępstwo od specyfikacji** `glFinish` (profil E, docs/27): wraca przed końcem pracy układu (odczyt pikseli w ICD, GDI w `.drv` i HAL i tak czekają na listy już oddane układowi; program, który tuż po SwapBuffers czyta ekran przez GDI, może jednak zobaczyć poprzednią klatkę, bo ostatnią kopię uruchamia dopiero wątek ICD). Wariant z czekającym `glFinish` nic nie daje w Quake 3, bo gra woła `glFinish` co klatkę (średnio 2,7 ms czekania) | z `flip=1` (20.12.2026): 640×480 pełny ekran 51,1 → 60,0 fps, 1024×768 24,8 → 29,2, okno 640×480 48,3 → 57,5 |
| `flip` | 1 | **włączone** (od 20.12.2026) | W pełnym ekranie zmiana początku obrazu zamiast kopii | sam: 640×480 51,1 → 51,0 fps, 1024×768 24,8 → 25,3; zysk głównie razem z `lazyfinish=1` |
| `flipbufs` | 3 | **trzy bufory** (od 20.12.2026) | Przy `flip=1` potrójny bufor: następna klatka rysuje do bufora zdjętego z ekranu klatkę wcześniej i nie czeka na przyjęcie zmiany ekranu. Bez vsync, więc bez dodatkowego opóźnienia sterowania; 0,6 MB (640×480) do 1,5 MB (1024×768) pamięci karty więcej. Brak pamięci: dwa bufory | Quake 3 640×480 pełny ekran 59,7 → 61,6 fps, 1024×768 bez zmian (29,7); Serious Sam 48,7 → 49,6 |
| `texstage` | 1 | włączone | Zmiana tekstury w użyciu przez bufor pośredni i kopię 2D w liście, bez czekania na układ | Quake 2 z `sgis=1` 39,1 → 42,4 fps |
| `sync2d` | 1 | włączone | Zabezpiecza kopie tekstur i Clear w liście: trójkąty poza ekranem wokół nich i ponowny zapis rejestrów tekstury. Bez tego trójkąt po podmianie potrafi mieć cudzą albo starą teksturę, a układ przy dwóch jednostkach tekstur czasem staje ([docs/07](07-opengl.md), ostatnia sekcja) | szybkość bez zmian; Quake 2 z `sgis=1` bez ciemnych łat i bez zawieszeń |
| `hangreset` | 1 | włączone | Gdy układ stanie na liście ICD, ICD go resetuje i program rysuje dalej. Każdy reset zostawia wiersz w `C:\TRIDTEST\GLHANG.TXT` ([docs/07](07-opengl.md), ostatnia sekcja) | szybkość bez zmian; 505 udanych resetów na 505 postojów wywołanych celowo |
| `agptex` | 1 | włączone (od 20.12.2026) | W 32 bpp nowe tekstury idą od razu do AGP, a zmieniane w trakcie gry wracają do karty ([docs/42](42-opengl-32bpp.md)). W 16 bpp: gdy pamięć karty jest pełna, nowa tekstura trafia do pamięci AGP (sterta DirectDraw, adres AGP w rejestrach poziomów, flaga 2 w 0x2D0C/0x2D04) zamiast usuwania innych; dopiero przy pełnym AGP usuwanie. `agptex=2`: diagnoza, najpierw AGP. `agptex=3`: diagnoza, najpierw AGP tylko tekstury z jednym poziomem (mapy światła; Quake 3 bez zmiany czasu, [38](38-druga-jednostka-tekstur.md)). `agptex=4`: najpierw karta także w 32 bpp. Obraz GLBENCH z teksturami w AGP identyczny ([docs/09](09-wydajnosc-opengl-16bpp.md)) | Quake 3 `r_picmip 0`: 640×480 44,3 → 46,6 fps, 1024×768 22,5 → 23,4, bez usunięć; `r_picmip 1` bez zmian. Wczytywanie do AGP szybkie przy `agpwc=1`. W 32 bpp 640×480 44,1 → 46,0 fps |
| `sgis` | 0 | wyłączone | `GL_SGIS_multitexture` w `GL_EXTENSIONS` | Quake 2 3.14 z nim 42,4 fps, bez 51,3 |
| `zskip=1`/`2` | 0 | wyłączone | Granice Z w RAM; 2 zdejmuje test Z dla udowodnionych trójkątów | 1024×768 −0,33 ms, 640×480 +1,9 ms CPU |

Ustawienia są wspólne dla wszystkich programów, bez wyjątków dla poszczególnych gier.
`flip=1` z `lazyfinish=1` działa także w Serious Samie (od 20.12.2026, docs/09).

## 3. Diagnostyka (bez wpływu na obraz)

| Parametr | Domyślnie | Co robi |
| --- | --- | --- |
| `log` | 0 (do 25.12.2026: 1) | Wyłączony, żeby na co dzień nie pisać po SSD; na czas debugowania `tecractl.py log on`, potem `log off`. Skrypty pomiarowe włączają go same (`tools/tecra/logon.sh`). Log `C:\TRIDTEST\TRIDGL.LOG`: wywołania `Drv*`, liczniki, profil `prof:` przy końcu kontekstu |
| `frametimes` | 0 | Czasy między SwapBuffers do logu (wymaga `log=1`) |
| `coverage=1`/`2`/`3`/`4` | 0 | Profil pola, narożników UV, próbek Z16, trójkątów dla `texstrip` (wymaga `log=1`, włącza `frametimes`) |
| `cpuprof` | 0 | Profil CPU ścieżki tablic, W4.0 (wymaga `log=1`, narzut ok. 0,5 ms na klatkę) |
| `grid` | 0 | 32×32 próbki tylnego bufora przy każdym SwapBuffers do `GRID.BIN` (czeka na układ); próbki tylko w 16 bpp |
| `fullshot=N,N,…` | puste | Przy `grid=1`: pełne zrzuty wskazanych klatek do `Fnnnnn.RAW`, w 16 i 32 bpp (piksele bufora, 2 albo 4 bajty) |
| `delayus=N` | 0 | Czekanie N µs przy SwapBuffers (wyrównanie szybkości przebiegów) |
| `guardlim=N` | 2048 | Granica pasa ochronnego `guard` w pikselach |
| `zmargin=N` | 8 | Zapas Z (jednostki Z16) dla `zskip` i `bgdefer` |
| `zalways` | 0 | Test Z ALWAYS bez zapisu zamiast wyłączonego testu (próba G5) |

## 4. HAL.INI (`trid9910.dll`)

| Sekcja i parametr | Domyślnie | Co robi | Obraz |
| --- | --- | --- | --- |
| `[hal] mode` | `orig` | `orig`: tylko oryginał; `measure`: liczniki i zdarzenia; `new`: nasze callbacki (docs/06). ICD rysuje układem tylko w `new` | bez zmian |
| `[hal] log` | 0 (do 25.12.2026 log był zawsze) | Przy 1 wiersz w `C:\TRIDHAL.LOG` przy każdym `DriverInit` (każdy program z DirectDraw). Przy 0 trafia tam tylko pierwszy błąd startu HAL-a. Czytane raz, przy starcie Windows | bez zmian |
| `[hal] capture=KB` | 0 | Zapis list komend oryginału do pamięci współdzielonej (CAPDUMP) | bez zmian |
| `[new] blt`, `lock`, `flip`, `status`, `queue` | 1 | Grupy podmian N1 (Blt, Lock, Flip, statusy, kolejka zapisów 0x2F00) | bez zmian |
| `[new] novsync` | 0 (na Tecrze 1) | Każdy Flip bez czekania na odświeżenie (dodaje `DDFLIP_NOVSYNC`, także dla Flipa oryginału przy D3D); wymaga `flip=1` | możliwe rozdarcie obrazu (tearing) |
| `[new] forcevsync` | 0 | Diagnoza: zdejmuje `DDFLIP_NOVSYNC` z każdego Flipa (`novsync` ma pierwszeństwo). Przy D3D oryginał i tak nie czeka na odświeżenie, więc tempo Flipów się nie zmienia (GTA3, 19.12.2026) | jak z vsync tam, gdzie Flip robi nasz kod |
| `[new] bus128` | 0 | Diagnoza (docs/33): po każdym `DriverInit` i przy `Flip` ustawia flagę 128-bit w G+0x5E, 0x2126 bit 1 i resetuje jednostkę AGP (CR3A bit 2). Czytane przy każdym `DriverInit`, działa bez restartu Windows. Bez zysku w D3DBENCH (20.12.2026) | bez zmian |
| `[new] agpwc` | 0 | Eksperyment (docs/33, D7): przy każdym `DriverInit` HAL ładuje `TRIDMSR.VXD` z `C:\WINDOWS\SYSTEM` i zmienia typ MTRR1 (F0000000–F1FFFFFF, sterta tekstur AGP DirectDraw) z UC na WC, tylko przy dokładnie takim układzie rejestru jak na Tecrze. Wyłączenie: `agpwc=0` i restart Windows (BIOS ustawia UC). Wczytywanie tekstur do AGP 65 → 543 MB/s, D3DBENCH `upload` 24,1 → 10,0 ms; FPS w stałej scenie bez zmian. Stan w `C:\TRIDHAL.LOG` (`agpwc N`, przy `[hal] log=1`). Sprawdzone na Tecrze 20.12.2026 (`agpwc 1`, `upload` 24,1 → 9,7 ms). Niesprawdzone: dłuższa praca i to, czy coś używa F0000000–F0BFFFFF | bez zmian w próbie |
| `[new] z16` | 0 | Opis urządzenia D3D zgłasza tylko 16-bitowy bufor Z ([44](44-plan-nfs3-d3d.md)). Działa na gry DirectX 5 i starsze, które biorą głębokość z tego opisu; nowsze mają osobną listę formatów i nic się w nich nie zmienia. Czytane przy każdym `DriverInit`, działa od następnego uruchomienia gry. Need for Speed III 1024×768×16: klatka 36,3 → 29,8 ms (25.12.2026) | mniejsza dokładność Z: dalekie powierzchnie mogą migotać |
| `[new] maxq=N` | 2 (0 w v0.2.2) | Najwyżej N klatek D3D naraz w układzie po Flipie, razem z rysowaną; pozostałe czekają na procesorze ([44](44-plan-nfs3-d3d.md)). Do v0.2.4 limit liczył listy, więc `maxq=1` spowalniało bardzo długie klatki (GTA III w mieście, [46](46-plan-direct3d.md) p. 3h). 0: jak oryginał (4 listy, 3 czekają). Opóźnienie obrazu: ok. 5 klatek w oryginale, 3 przy 2, 2 przy 1. Wartość 1 zabiera 2–5% fps w testach 3DMarka 2000 ograniczanych przez procesor. Dotyczy pełnego ekranu: Flipa, a z `kick=1` także gier pokazujących klatki przez `Blt` bez Clippera, np. Half-Life ([46](46-plan-direct3d.md) p. 3e). Czytane przy pierwszym kontekście D3D, działa od następnego uruchomienia gry | bez zmian |
| `[new] opaque` | 1 (0 w v0.2.2) | Direct3D bez mieszania tam, gdzie nic nie zmienia: trójkąty bez tekstury, z alfą 255 i mieszaniem `SRCALPHA`/`INVSRCALPHA` ([44](44-plan-nfs3-d3d.md), krok 3a). Oryginał dostaje poprawioną kopię poleceń `DrawPrimitives2`. W grze, w której to się nie opłaca albo którą hamuje procesor, a nie układ, sprawdzanie samo śpi i co 128 klatek próbuje znowu (p. 4d tamże, [46](46-plan-direct3d.md) p. 3c). Czytane przy pierwszym kontekście D3D, działa od następnego uruchomienia gry. Need for Speed III 1024×768: 16 bpp 29,6 → 27,9 ms, 32 bpp 52,7 → 48,8 ms na klatkę (25.12.2026) | bez zmian |
| `[new] alphazero` | 1 (0 do v0.2.3) | Direct3D pomija całkiem przezroczyste piksele tekstur przy mieszaniu `SRCALPHA` z `INVSRCALPHA` albo `ONE`, gdy gra sama nie używa testu alfa i nie zapisuje Z ([46](46-plan-direct3d.md) p. 3c). Śpi w tych samych grach co `opaque`; `gate=0` wyłącza usypianie obu, tylko do prób. Czytane przy pierwszym kontekście D3D, działa od następnego uruchomienia gry. 3DMark 2000 Helicopter: ok. 3% krótsza klatka, w pozostałych mierzonych grach bez różnicy (26.12.2026) | bez zmian ponad szum układu |
| `[new] texopaque` | 0 | Direct3D bez mieszania `SRCALPHA`/`INVSRCALPHA` dla tekstur, w których każdy teksel jest nieprzezroczysty; HAL sprawdza to przy wgrywaniu tekstury ([46](46-plan-direct3d.md) p. 3d). Wymaga `texup`, `blt=1` i `lock=1`, śpi w tych samych grach co `opaque`. Działa od następnego uruchomienia gry. Need for Speed III 1024×768: 16 bpp 28,1 → 25,7 ms, 32 bpp 47,4 → 42,6 ms na klatkę, w pozostałych mierzonych grach bez różnicy (26.12.2026) | różnica o jeden stopień koloru na takich teksturach |
| `[new] guard` | 1 | Przycina do zakresu układu (−2048…+2047) trójkąty i odcinki, które gra podaje od razu we współrzędnych ekranu; bez tego układ staje na nich na ok. 5 s (GTA III, [45](45-gta3-zaciecia.md)). Czytane przy pierwszym kontekście D3D, działa od następnego uruchomienia gry | bez zmian; 0 przywraca zachowanie oryginału |
| `[new] blendfix` | 1 (po v0.2.5) | Mieszanie `ONE`/`INVSRCCOLOR` jako równoważne `INVDESTCOLOR`/`ONE`, które układ liczy dokładnie ([47](47-unreal-tournament.md) p. 1). Czytane przy pierwszym kontekście D3D, działa od następnego uruchomienia gry | czarne tło celowników, świateł i wybuchów nie przyciemnia już obrazu o stopień; 0 przywraca zachowanie oryginału |
| `[new] edgefix` | 1 (po v0.2.5) | Bez szpary 1 piksela przy lewej i górnej krawędzi ekranu: współrzędne trójkątów większe od 0 o mniej niż 1/512 piksela stają się zerem, bo układ ich sam nie zaokrągla ([47](47-unreal-tournament.md) p. 2). Czytane przy pierwszym kontekście D3D, działa od następnego uruchomienia gry | Unreal Tournament bez ramki; 0 przywraca zachowanie oryginału |
| `[new] dropempty` | 1 (po v0.2.6) | Direct3D bez trójkątów z list indeksowanych, które nie zakrywają żadnego piksela, bo leżą poza ekranem albo między środkami pikseli ([48](48-plan-helicopter.md) p. 3a). Śpi, gdy procesor nie czeka na układ albo pustych jest mało. Czytane przy pierwszym kontekście D3D, działa od następnego uruchomienia gry | 3DMark 2000 Helicopter High 99,2 → 95,3 ms na klatkę; obraz bez zmian; w grach, w których hamuje procesor, bez zysku |
| `[new] nopagelock` | 1 (po v0.2.5) | DirectDraw nie blokuje stron pamięci systemowej przed każdym `Blt` z niej; HAL zgłasza `DDCAPS2_NOPAGELOCKREQUIRED`, bo i tak zawsze kopiuje procesor ([47](47-unreal-tournament.md) p. 3). Dotyczy też gier DirectDraw bez Direct3D. Czytane przy każdym `DriverInit`, działa od następnego uruchomienia gry. Unreal Tournament, najwolniejsze 2 s intra: 3,8 → 19,0 fps (27.12.2026) | bez zmian |
| `[new] texup` | 2 (0 do v0.2.3) | Dogrywanie tekstur w trakcie gry (`TEXBLT`, DirectX 7 i 8) bez zatrzymywania układu ([45](45-gta3-zaciecia.md) p. 4). 1: kopia, gdy układ skończy to, co rysuje. 2: także w trakcie rysowania. 0: jak oryginał. Czytane przy pierwszym kontekście D3D, działa od następnego uruchomienia gry. GTA III: 19 → 0 szarpnięć w 8 s intro, wynik 3DMarka 2000 bez zmian (25.12.2026) | bez zmian |
| `[new] texblt` | 1 (0 do v0.2.3) | To samo dla tekstur wgrywanych przez `Blt` z pamięci systemowej (gry DirectX 5–7, [46](46-plan-direct3d.md) p. 3b). Tekstura w użyciu dostaje nowe miejsce w pamięci karty, więc nikt nie czeka. Wymaga `texup`. Czytane przy pierwszym kontekście D3D, działa od następnego uruchomienia gry. Half-Life: Uplink 17,6 → 15,1 ms, z latarką 22,6 → 17,0 ms na klatkę (26.12.2026) | bez zmian |
| `[new] kick` | 1 (0 do v0.2.3) | Układ zaczyna rysować w trakcie klatki, gdy gra i tak na niego czeka ([46](46-plan-direct3d.md) p. 3a). W pozostałych grach opcja sama śpi. `kickb` (256) to najmniejsza lista w bajtach, `kickus` (500) najkrótszy odstęp między startami w µs. Czytane przy pierwszym kontekście D3D, działa od następnego uruchomienia gry. Carmageddon 2: 35,0 → 25,7 ms na klatkę (26.12.2026) | bez zmian |
| `[new] e1` | 0 | D3D w oknie bez opróżniania potoku (eksperyment E1) | bez zmian w testach; niesprawdzone przełączanie na DOS |
| `[new] win2d` | 1 | Przy dokładnie jednym kontekście D3D w oknie w procesie wołającym Blt (także przycinany) i GetBltStatus idą przez nasz kod MMIO i kolejkę zapisów zamiast przez oryginał, który wkładałby je do swoich list ([11](11-tibia.md)); wymaga `queue=1`. Czytane przy pierwszym kontekście D3D. Główna część zysku Tibii 7.6 w grze 15,8 → 26,4 FPS (22.12.2026) | W2DTEST sprawdza kolejność 2D → 3D, 0 różnic |
| `[new] qmax` | 6000 | Limit kolejki zapisów w tysiącach jednostek kosztu (wiersz 30, operacja 600, powtórzenie 1×1 przy D3D 450; 6000 to ok. 14 ms pracy układu), zakres 500–12000. Czytane przy `DriverInit` i przy pierwszym kontekście D3D. Powyżej 6000 zysk w Tibii 7.6 mieści się w szumie, a rośnie najdłuższe czekanie Locka i GDI ([11](11-tibia.md)) | bez zmian |
| `[new] qold` | 0 | Stary model kosztu kolejki, do porównań; limit najwyżej 6000 | bez zmian |
| `[new] scale3d` | 0 | Skalowanie Blt bez klucza jednym teksturowanym trójkątem silnika 3D zamiast kopii 2D ([11](11-tibia.md)); wymaga `blt=1`. Czytane przy `DriverInit` i przy pierwszym kontekście D3D, działa od następnego uruchomienia gry. Tibia 7.6 w grze 30,8 → 47,9 FPS (22.12.2026) | W2DTEST, DDTEST (19 rozmiarów) i Tibia zgodne co do piksela z HEL |

## 5. Domyślna konfiguracja w skrócie

Włączone i zmieniające obraz: `guard=1`, `bgdefer=1`, `alphaclip=2`, `texstrip=1`, `lodfix=1` (w stronę
OpenGL), oraz `dither=0` i `tex32=0` (wybory jakości 16 bpp). Od 20.12.2026 profil szybki:
`lazyfinish=1` (`glFinish` bez czekania na układ) i `flip=1`; wcześniej profil zgodny z `glFinish`
(`lazyfinish=0`, bez `flip`). Tekstury po zapełnieniu karty w AGP (`agptex=1`), a przy 32 bpp w AGP od razu. W 32 bpp Z ma 24 bity
i jest szablon; `z16=1` i `zslice=8` zamieniają część tej dokładności na szybkość.

## 6. Zakładki „3D Driver” i „Glide” we właściwościach ekranu

`TRIDCFG.DLL` (`cfg/`, `make` w tym katalogu) dodaje zakładki „3D Driver” i „Glide” w Właściwości:
Ekran → Ustawienia → Zaawansowane, obok zakładki Tridenta „Refresh Rate Control”. Rejestracja
jak u Tridenta (`TDisPlus.dll`): CLSID z `InProcServer32` i wpis
`Display\0001\shellex\PropertySheetHandlers\3D Driver` (`cfg/tridcfg.reg`, wyrejestrowanie
`cfg/untridcfg.reg`). Napisy po angielsku (decyzja użytkownika, 19.12.2026).

- Pola wyboru: 17 opcji OpenGL z `TRIDGL.INI` [gl] (`guard`, `bgdefer`, `alphaclip=2`, `lodfix`,
  `dither`, `tex32`, `sqclip`, `alphazero`, `earlyclear`, `texstage`, `sync2d`, `agptex`, `lazyfinish`, `flip`,
  `flipbufs`, `sgis`, `log`) i 18 z `HAL.INI` (`[hal] mode=new`, `[new] novsync`, `blt`, `lock`, `flip`,
  `status`, `queue`, `e1`, `agpwc`, `scale3d`, od 25.12.2026 `texup`, `maxq`, `opaque` i `z16`, a od 26.12.2026,
  po wydaniu v0.2.5, `texblt`, `kick`, `alphazero` i `texopaque`). Pole
  „Description” pokazuje opis zaznaczonej opcji.
- „Smooth texture loading” zapisuje `texup=2`, „Lower input lag” `maxq=2`. Wpisane ręcznie `texup=1` albo `maxq=1`
  też są widoczne jako zaznaczone i zostają, dopóki nie zmieni się tego pola.
- Pole „PCI retry off” (20.12.2026) w grupie DirectDraw/Direct3D: wartość tekstowa
  `PCIRetryOff` = „1” w podkluczu `tConfig` klucza sterownika (`Display\NNNN`, w którym
  `DEFAULT\drv` = `trid9910.drv`; na Tecrze `0001`); puste pole usuwa wpis. Czyta ją oryginalny
  `.drv` przy starcie Windows i wyłącza PCI retry w karcie (CR55 bity 6–7, CR62 bit 6). Zapis
  procesora do pamięci karty 116 → ok. 195 MB/s, gry bez zmian (docs/33). Domyślnie wyłączone,
  jak u Tridenta; na Tecrze włączone od 20.12.2026.
- „Zastosuj” zapisuje do INI tylko wartości inne niż domyślne (domyślną usuwa). Zmiany OpenGL
  działają od następnego startu programu, `scale3d`, `texup`, `texblt`, `kick`, `maxq`, `opaque`, `alphazero`, `texopaque` i `z16` od następnego startu gry,
  a pozostałe opcje HAL-a po restarcie Windows (zakładka przypomina o nim tylko po zmianie takiej opcji).
- „Defaults” ustawia wartości domyślne z tego dokumentu, z nowym HAL-em włączonym (`mode=new`),
  czyli wyłącza też `novsync`.
- Instalacja na Tecrze: `TRIDCFG.DLL` do `C:\WINDOWS\SYSTEM`, `regedit /s TRIDCFG.REG`. Okno
  właściwości ekranu trzyma bibliotekę, więc przed podmianą trzeba je zamknąć.
- Sprawdzone na Tecrze 19.12.2026: zakładka widoczna, napisy mieszczą się w polach. 25.12.2026, po dodaniu czterech pól
  Direct3D (opis przeniesiony na dół strony): pola i opisy się mieszczą, „Zastosuj” wpisuje i usuwa nowe opcje, a „Defaults”
  przywraca wartości domyślne (`cfg/tests/uidrive.c`). 26.12.2026 to samo z polami `texblt`, `kick`, `alphazero`
  i `texopaque`: wiersze są gęstsze, a przycisk „Defaults” stoi pod kolumną OpenGL.
- Nową wersję można sprawdzić bez instalowania: `CFGHOST.EXE CFGNEW.DLL` (`cfg/tests/cfghost.c`) otwiera okno ze stronami
  z podanego pliku. „Zastosuj” zapisuje wtedy do prawdziwych plików INI.

**Zakładka „Glide”** (`cfg/glidepg.c`, 23.12.2026) zapisuje `C:\TRIDTEST\GLIDE.INI`, które biblioteki
`GLIDE2X.DLL`, `GLIDE3X.DLL` i `GLIDE.DLL` czytają przy starcie gry. Zasady wyboru są w
[43](43-plan-glide.md), sekcja 3.

- „Show a Voodoo 3 to”: `[glide] rules` 1 (gry bez OpenGL i Direct3D, domyślnie), 0 (wszystkie), 2 (żadna).
- Lista „Games” pokazuje programy, które już szukały Glide (`[auto]`), i wybory użytkownika (`[games]`), z
  wynikiem i powodem. „Selected game”: Automatic, Show Glide, Hide Glide. „Add…” dodaje grę przed pierwszym
  startem, „Remove” usuwa oba wpisy, więc pliki gry zostaną sprawdzone od nowa.
- Opcje: `vsync`, `bufs`, `dither`, `log` i początkowa gamma. „Defaults” nie rusza listy gier.
- Początkowa gamma: bez wpisu w `GLIDE.INI` liczą się zmienne środowiskowe sterownika 3dfx (`SST_GAMMA`,
  `SST_RGAMMA`, `SST_GGAMMA`, `SST_BGAMMA`), a bez nich 1,3.
- Napis przy przycisku „Defaults” mówi, czy biblioteki są zainstalowane (wpisy `KnownDLLs` i pliki, na które
  wskazują). Gdy inny program podmienił którąś z nich w `SYSTEM`, jest tam przycisk „Repair library”: wstawia
  naszą z powrotem, a obcą odkłada w `SYSTEM\SELER` z rozszerzeniem `.OLD`.
- Okna obsługuje w próbach `cfg/tests/uidrive.c`: otwiera właściwości ekranu, naciska przyciski, robi zrzuty.
  Sprawdzone tak na Tecrze: każdy przełącznik, dodanie i usunięcie gry, „Defaults”, „Repair library” i zapis do
  pliku.
