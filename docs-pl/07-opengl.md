# OpenGL: własny ICD dla Windows 98

Stan z 13.12.2026. Pewność wniosków jak w pozostałych dokumentach: pewne / prawdopodobne / do sprawdzenia na sprzęcie.

## Cel

Sprzętowe OpenGL na Tecrze 8200 z poziomem poprawności i wydajności, jakiego oczekiwało się od sterowników kart klasy Riva TNT2 (1999–2001): pełne OpenGL 1.2 z rozszerzeniami tamtych lat, bez błędów obrazu w grach, bez zawieszeń, a sterownik nie jest wąskim gardłem. Gra docelowa: **Quake 3 Arena**.

Pakiet Toshiby nie ma sterownika OpenGL (ICD), więc dziś OpenGL działa wyłącznie programowo (implementacja Microsoftu, `docs/03`).

## Jak Windows 98 znajduje ICD

- `opengl32.dll` pyta sterownik ekranu escape'em `OPENGL_GETINFO` (0x1101) o nazwę ICD. `.drv` Toshiby obsługuje go (funkcja 1000:B450, pewne z kodu): `QUERYESCSUPPORT` potwierdza 0x1101 i 0x1100, a odpowiedź to wersja 2, wersja sterownika 1 i nazwa `TRID9910` (napis z DGROUP:0x001A). Potwierdzenie wyłącza się w niektórych trybach (bity 0–1 DGROUP:0x663F albo bit 0 DGROUP:0x6580; znaczenie do sprawdzenia, prawdopodobnie 8 bpp).
- Nazwa wskazuje bibliotekę w rejestrze: `HKLM\Software\Microsoft\Windows\CurrentVersion\OpenGLdrivers`, wartość `"trid9910"="nazwa.dll"`. Tak rejestrował się ICD sterownika 6077 (`tridicdf.dll`, kopia `work/tecra/bak6077/OPENGL.REG`).
- Biblioteka eksportuje funkcje `Drv*` (`DrvValidateVersion`, `DrvDescribePixelFormat`, `DrvSetPixelFormat`, `DrvCreateContext`, `DrvSetContext` zwracający tablicę funkcji GL, `DrvSwapBuffers`, `DrvGetProcAddress` i reszta).

Własny ICD podłączamy więc samym wpisem w rejestrze, bez zmian w `.drv`. ICD Tridenta z 6077 rozmawia z `.drv` 6077 przez prywatne escape'y (importuje tylko KERNEL32, USER32, GDI32, ADVAPI32 i MSVCRT), więc z `.drv` Toshiby nie współpracuje i nie jest punktem wyjścia.

## Co potrafi układ (caps oryginału, `docs/03`)

2–3 tekstury w jednym przebiegu (`wMaxSimultaneousTextures` = 3), stencil 8 bit, Z 16 i 32 bit, bufor W, tekstury do 2048×2048, formaty 16 i 32 bpp, paletowe P4/P8, L8, A8L8, DXT1–5, filtrowanie dwu- i trójliniowe oraz anizotropowe 2×, LOD bias, Z bias. HAL nie udostępnia [sprzętowego T&L](12-tnl.md). Zmierzone (`docs/05`): ok. 220 Mpix/s bez tekstury, 123 Mpix/s z teksturą dwuliniową, trójkąt 10×10 px ok. 1,2 µs, lista komend 23 ns na słowo.

## Architektura

`tridgl.dll`, zarejestrowany jako `trid9910`:

| Warstwa | Skąd | Rola |
| --- | --- | --- |
| ICD i WGL | nasza | funkcje `Drv*`, formaty pikseli, konteksty, okno i pełny ekran, SwapBuffers, obcinanie do okna, zmiany trybu, utrata powierzchni |
| rdzeń OpenGL | Mesa 7.8.2 (licencja MIT) | cały stan i semantyka OpenGL, przekształcenia i oświetlenie na CPU (asembler SSE), listy wyświetlania, programowa rasteryzacja dla wszystkiego, czego układ nie umie |
| sterownik sprzętowy | nasz | stan OpenGL na rejestry układu, tekstury w pamięci karty i AGP, wierzchołki prosto do list komend, Clear silnikiem 2D, przełączanie buforów |
| pierścień list i podział silnika | nasz, w HAL-u | jeden pierścień list komend dla ICD i D3D oryginału, uzgodniony z GDI (`.drv`) |

Dlaczego tak: rdzeń Mesy daje poprawność na poziomie specyfikacji (z niego korzystały sterowniki Linuksa dla Voodoo3, G400 i Rage128), a wydajność zależy od naszego sterownika, który programuje układ wprost, bez runtime'u Direct3D. Tłumaczenie OpenGL na Direct3D (GLDirect) odrzucone: część OpenGL nie ma odpowiednika w D3D7, a runtime D3D dokłada narzut.

**Mesa 7.8.2** to ostatnia wersja z rdzeniem w czystym C (od 7.9 kompilator GLSL jest w C++) i z klasycznymi sterownikami sprzętowymi (`tdfx`, `r128`, `mga`, `savage` jako wzory). Źródła pobiera `scripts/fetch-mesa.sh` do `work/ext/` (MD5 zgodne z notą wydania na docs.mesa3d.org); nasze zmiany w Mesie trzymamy jako łatki w `gl/`. GLSL jest wyłączony (Quake 3 i sterowniki klasy TNT2 go nie potrzebują).

## Wymagania Quake 3

- OpenGL 1.1 z `GL_ARB_multitexture` (lightmapy w jednym przebiegu), `GL_EXT_compiled_vertex_array` (`glLockArraysEXT`), `GL_EXT_texture_env_add`, opcjonalnie S3TC.
- Główna ścieżka rysowania: tablice wierzchołków z `glLockArraysEXT` i `glDrawElements`; to ona musi być najszybsza.
- Jasność przez `SetDeviceGammaRamp` (GDI, `.drv`): sprawdzić, czy `.drv` Toshiby ją obsługuje.
- Napis z rozszerzeniami nie może być za długi (stare silniki kopiują go do bufora stałej długości).

## Etapy

| Etap | Zakres | Kryterium |
| --- | --- | --- |
| G0 bramka | Mesa zbudowana MinGW-em pod Windows 98 i Pentium III; koszt rdzenia na wierzchołek zmierzony na Tecrze względem ścieżki D3D (runtime i HAL oryginału) dla tej samej sceny; Mesa z rasteryzacją programową jako ICD `trid9910` | rdzeń nie droższy od ścieżki D3D (albo jasna droga do szybkich ścieżek); ICD ładuje się w Windows 98 |
| G1 opis silnika 3D | rejestry stanu, tekstur i kombinerów: program zmienia po jednym stanie D3D, zapis list (`docs/05`) pokazuje wartości wpisane przez oryginał; opis własnymi słowami | każdy stan potrzebny Quake 3 ma znane kodowanie |
| G2 pierścień list | własny pierścień list w HAL-u, wspólny dla ICD i D3D, uzgodniony z GDI (etap N2 z `docs/06`) | pętla stabilności z GDI i D3D bez błędów |
| G3 szkielet ICD | nasza warstwa ICD/WGL, Mesa z rasteryzacją programową do powierzchni DirectDraw | Quake 3 działa poprawnie (wolno), okno i pełny ekran, zmiana trybu |
| G4 rasteryzacja sprzętowa | trójkąty, linie, punkty, Z, stencil, mieszanie, test alfa, mgła, tekstury (formaty, mipmapy, DXT), multitekstura, Clear, SwapBuffers; reszta programowo | zrzuty zgodne z rasteryzacją programową w granicach dokładności |
| G5 wydajność | wierzchołki prosto do list AGP, szybkie ścieżki dla `glDrawElements` z zablokowanymi tablicami, tekstury przez AGP, bez czekania | Quake 3 co najmniej tak szybki jak ta sama scena w D3D oryginału |
| G6 solidność | testy zgodności OpenGL 1.x (glean), Quake 3 i inne gry, pętle stabilności, przełączanie na DOS, zmiany trybu, wiele kontekstów | bez błędów obrazu i zawieszeń |

## Budowanie i instalacja (stan G0)

- Źródła Mesy: `scripts/fetch-mesa.sh` pobiera `MesaLib-7.8.2.tar.bz2` (sprawdza SHA-256 i MD5
  z notatek wydania) i rozpakowuje do `work/ext/Mesa-7.8.2` (ignorowane przez git).
- `cd gl && make` nakłada łatki z `gl/mesa-patches/` (każdą raz, znacznik `.tridgl-NAZWA`
  w katalogu Mesy; zmiana nałożonej łatki wymaga ponownego rozpakowania), generuje `matypes.h`
  (`gl/gen_matypes.py`: wartości z kompilacji skrośnej przez `-S`, bez uruchamiania programu),
  buduje rdzeń jako `build/libmesacore.a` i linkuje `build/tridgl.dll`. Na końcu
  `tools/pe9x.py fixup-icd` i `check-icd`.
- Łatki Mesy: `0001` SSE bez testu wyjątków (Win98 SE), `0002` paleta tekstury przy
  `glColorTableEXT`, `0003` `Driver.Render.ClipTri` (pas ochronny, W4.1 w docs/27), `0004`
  liczniki czasu w `t_draw.c` (diagnostyka `cpuprof`, bez kosztu przy wyłączonym), `0005` stały
  bufor kontekstu tnl dla tablic przekonwertowanych na float i indeksów zamiast `malloc`/`free`
  przy każdym rysowaniu (W4.2 w docs/27; obraz bez zmian), `0006` dwie szybkie funkcje trójkątów
  z buforem Z w swrast tylko dla buforów samej Mesy ([docs/42](42-opengl-32bpp.md), sekcja 7).
- Nasze pliki: `gl/icd.c` (eksporty `Drv*`, formaty pikseli, log), `gl/swctx.c` (kontekst Mesy,
  bufory programowe, kopia na ekran przez `SetDIBitsToDevice`, tryb null), `gl/crt9x.c`
  (`atexit` i `__mingw_raise_matherr`), `gl/glsl_stub.c` (GLSL wyłączony).
- CRT: nagłówki i biblioteka `msvcrt-os` (`-mcrtdll=msvcrt-os`), czyli systemowe `msvcrt.dll`;
  domyślne w mingw-w64 14 jest ucrt, którego Win98 nie ma. Bez `dllcrt2.o` (TLS, którego Win98
  nie obsługuje w bibliotekach ładowanych przez `LoadLibrary`): wejście to nasz `DllMain`.
  `tools/pe9x.py check-imports gl/build/tridgl.dll work/tecra/sysdll` sprawdza każdą importowaną
  funkcję w kopiach bibliotek z Tecry (KERNEL32, USER32, GDI32, MSVCRT): wszystkie są (pewne).
- Łatka `0001-sse-bez-testu-wyjatkow.patch`: Mesa wyłączała SSE, bo drugi test (niezamaskowany
  wyjątek SIMD) kończy się w Windows 98 SE wyjątkiem nieprawidłowej instrukcji (prawdopodobnie
  brak CR4.OSXMMEXCPT). Pierwszy test (czy system zapisuje rejestry XMM) przechodzi, a Mesa nigdy
  nie odmaskowuje wyjątków SSE, więc drugi test pomijamy. Maska cech Mesy na Tecrze: 0x0b przed,
  0x2b po łatce (bit 5 = SSE) (pewne).
- Instalacja na Tecrze: `TRIDGL.DLL` do `C:\WINDOWS\SYSTEM`, wpis
  `[HKLM\Software\Microsoft\Windows\CurrentVersion\OpenGLdrivers] "trid9910"="tridgl.dll"`
  (`regedit /s`), ustawienia w `C:\TRIDTEST\TRIDGL.INI`: `[gl] log=1` (log wywołań `Drv*` do
  `C:\TRIDTEST\TRIDGL.LOG`), `null=1` (bez rasteryzacji, Clear i kopii na ekran). Usunięcie
  wpisu przywraca programowy OpenGL Microsoftu. Gdy wpis jest, każdy program OpenGL na Tecrze
  dostaje nasz ICD.

## Kontynuacja komendy trójkąta

Eksperymentalne `[gl] cmdreuse=1` pozwala kontynuować identyczną komendę
w tej samej liście. Domyślnie 0. Licznik `saved_dw` w logu przy zamknięciu
kontekstu zlicza pominięte nagłówki przed wyrównaniem. `GLBENCH jk` zapisuje
sumy RGBA i Z po rozgrzewce dla 11 scen. [Metoda i wyniki](31-kontynuacja-komend.md).

## Opcje zmieniające obraz albo zachowanie (`TRIDGL.INI`)

Domyślnie ICD rysuje zgodnie z OpenGL. Opcje poniżej przyspieszają kosztem drobnych zmian
obrazu albo odstępstwa od specyfikacji i są domyślnie wyłączone; ustawia się je w sekcji `[gl]` pliku
`C:\TRIDTEST\TRIDGL.INI` (czytany przy tworzeniu kontekstu, wartość widać w logu w wierszu
`start:`).

| Opcja | Domyślnie | Działanie |
| --- | --- | --- |
| `alphacut=N` (0–255) | 0 (wyłączone) | Przy mieszaniu SRC_ALPHA/ONE_MINUS_SRC_ALPHA i SRC_ALPHA/ONE bez zapisu Z i bez testu alfa aplikacji pomija fragmenty z alfą ≤ N/255, a całe trójkąty, gdy alfa wszystkich wierzchołków ≤ N (dym, krew, zanikające cząstki). Każdy pominięty piksel zmieniłby obraz najwyżej o N/255 różnicy kolorów. Quake 3 `demo001` 1024×768×16: 23,4 fps bez, 23,7 / 23,9 / 24,4 fps przy N = 8 / 16 / 32 (`docs/09`). |
| `alphaclip=1` | 0 (wyłączone) | Duże trójkąty z mieszaniem SRC_ALPHA i aktywnym alphazero są obcinane do ośmiokątnego obrysu niezerowej alfy tekstury RGBA4444. Pozostawia próg alfa bez zmian. Warunki i porównanie próbek w docs/09. |
| `alphaclip=2` | **2 (domyślne od 19.12.2026)** | W2.1 (docs/27). `alphaclip=0` wyłącza. Ta sama otoczka i te same warunki co `alphaclip=1`, ale bez nowych wierzchołków: obrys przyciętego wielokąta w pikselach (zapas 1 px) idzie jako nożyczki układu (0x2C80/0x2C84) tylko dla tego trójkąta, gdy oszczędza co najmniej 4096 px; trójkąt całkiem poza otoczką jest pomijany. Układ zaczyna interpolację od brzegu nożyczek, więc wnętrze może się różnić o 1–2 poziomy RGB565, tak samo jak przy zwykłym `glScissor` aplikacji (GLBENCH v, obraz 243). Quake 3 1024×768 −0,39 ms na klatkę, p95 63,1 → 60,7 ms, bez kosztu CPU w 640×480. |
| `alphaclip=3` | wyłączone (domyślnie 2) | Dodatkowe nożyczki w pasach dla dużych sprite’ów RGBA4444 64×64 o stałym 1/w. GLBENCH u na Tecrze –4,6% czasu klatki, drobne różnice koloru. [Pomiar i ograniczenia](36-rozbryzgi.md). |
| `sqclip=2` | 1 (kwadrat) | Eksperymentalnie obcina także czarne narożniki dużych świateł bez mipmap. Dotyczy kwadratowych tekstur RGB565, ARGB1555 i ARGB4444 o boku 8–64. Nie sprawdzono na Tecrze. |
| `texstrip=1`, `texstrip=2` | **1 (domyślne od 23.12.2026)** | `texstrip=0` wyłącza. Duży trójkąt z teksturą biegnącą w poprzek wierszy ekranu idzie do układu kilka razy, pionowymi pasami nożyczek 16–64 px, żeby tekstura mieściła się w pamięci podręcznej ([docs/41](41-plan-pasy-tekstur.md)). 1: jedna tekstura, trójkąty od 32 768 px, bufor Z bez zmian. 2: także dwie tekstury, od 4096 px; częściej trafiają się wtedy pojedyncze piksele z Z przesuniętym o krok (usterka układu, jest też bez pasów). GLExcess 1024×768 scena 11: 12 → 31 fps, Quake 3 1024×768 `r_picmip 0` z `2`: 27,8 → 28,8 fps. Obraz: do ok. 1% pikseli o jeden poziom RGB565, wyjątkowo więcej. Bez pasów zostają siatka, punkty i przesunięcie Z. |
| `frontsort=1` | 0 (wyłączone) | Eksperymentalne sortowanie grup z dwiema teksturami, zapisem Z16 i LEQUAL, bez mieszania i testu alfa. Grupy mogą się zamieniać przy rozłącznych zakresach X, Y lub Z. Pamięć robocza do 128 KiB na komendy. Pełny ekran Quake 3 `demo001` 1024×768×16 z `flip=1`, `lazyfinish=1`, `dither=0` daje 27,3 → 27,9 fps. Pomiar i ograniczenia dotyczące zgodności obrazu opisano w docs/09. |
| `lazyfinish=1` | 0 (wyłączone) | `glFlush`, `glFinish` i kopia na ekran w SwapBuffers nie czekają na układ; ICD jest najwyżej klatkę przed układem, a zaległą listę po SwapBuffers uruchamia osobny wątek, gdy układ stanie. Obraz bez zmian. Odstępstwo: po `glFinish` układ może jeszcze rysować, więc program, który po nim czyta ekran przez GDI albo mierzy czas samego układu, zobaczy stan sprzed końca pracy (`glReadPixels` i rysowanie programowe dalej czekają). Dla gier, które wołają `glFinish` tylko przed SwapBuffers, jak Quake 3. Quake 3 `demo001` 640×480×16: pełny ekran 48,9 → 57,0 fps, okno 46,2 → 54,0 fps; 1024×768 23,4 → 23,6 fps (`docs/09`). |
| `zalways=1` | 0 (wyłączone) | Tylko diagnostyka G5. Gdy aplikacja wyłączy test Z, a jest bufor Z, ICD ustawia test ALWAYS bez zapisu (`gl/hwtri.c`, `eval_regs`). Obraz bez zmian. Wcześniejsze serie G5 miały ją w INI na Tecrze; `demo001` 1024×768×16 z `flip=1` dawał wtedy 23,8 fps i daje tyle samo bez niej (seria w0, docs/27). Nie zostawiać w INI na Tecrze. |
| `zskip=1`, `zskip=2` | 0 (wyłączone) | W2.3 (docs/27). ICD śledzi w RAM dolne granice Z na kafelkach 16×16 (`gl/zbound.h`): zapis Z obniża granicę do minimum płaszczyzny trójkąta w kafelku, Clear ją ustawia, rysowanie programowe i utrata powierzchni zerują. Trójkąt LESS/LEQUAL bez zapisu Z, bez szablonu i przesunięcia, którego największe Z w każdym kafelku obrysu leży pod granicą, przechodzi test w każdym pikselu. 1: tylko liczniki w logu (`zs`, pole przechodzących kafelków i całych wierszy). 2: dla takich trójkątów test Z zdjęty (0x2C04 bit 20). Obraz bez zmian (GLBENCH z i a, siatka próbek gry w szumie), Quake 3 1024×768 −0,33 ms na klatkę, ale 640×480 +1,9 ms CPU. 3: jak 2 i co 16. klatkę porównanie granic z buforem Z16 w karcie (wolne). |
| `zskip=4`, `zskip=5` | 0 (wyłączone) | [Pasy Z16](32-pasy-z16.md) dla dużych trójkątów z mieszaniem bez zapisu Z. 4 sprawdza osobno poziome pasy, 5 dodatkowo porównuje granice z zawartością Z16 co 16 klatek. Zmiany nożyczek mogą wpływać na zaokrąglenia interpolacji. |
| `zmargin=N` | 8 | Zapas `zskip` w jednostkach Z16, do tego G/256 zależnie od gradientu trójkąta (GLBENCH q). Dla 4 i 5 wartości poza 8–65535 przywracają 8. |
| `grid=1` | 0 (wyłączone) | Diagnostyka obrazu: przy każdym SwapBuffers 32×32 próbki tylnego bufora (siatka ze zmienną fazą) do `C:\TRIDTEST\GRID.BIN`; czeka na układ. Porównanie: `tools/tecra/q3/gridcmp.py` (para przebiegów) i `gridsys.py` (różnice systematyczne wobec kilku przebiegów wzorca, bo demo001 nie jest w pełni powtarzalne). |
| `fullshot=N,N,...` | puste | Przy `grid=1`: w klatkach o tych numerach (jak w GRID.BIN, od 1) pełny tylny bufor do `C:\TRIDTEST\Fnnnnn.RAW` (RGB565, a w 32 bpp 4 bajty na piksel, wiersze od góry). Porównanie: `tools/tecra/q3/rawdiff.py` (para) i `rawsys.py` (różnice systematyczne wobec kilku przebiegów wzorca), dla 32 bpp z `--bpp 32`. |
| `delayus=N` | 0 | Diagnostyka: aktywne czekanie N µs przy każdym SwapBuffers, do wyrównania szybkości przebiegów przy porównaniu obrazu (komunikaty gry zależą od czasu rzeczywistego). |
| `cpuprof=1` | 0 (wyłączone) | Diagnostyka W4.0 (docs/27), tylko przy `log=1` (`gl/cpuprof.c`): czas `glDrawElements` (z walidacją stanu Mesy), `draw_prims`, `RunPipeline`, każdego etapu potoku tnl i budowy wierzchołków; liczba blokad `glLockArraysEXT`, rysowań z blokadą i bez, wierzchołków liczonych przez TNL i powtórzonych w tej samej blokadzie z tą samą pozycją i macierzą, przesunięć bazy i podziałów, wybrany wariant emisji `t_vertex`; wiersze `cpuprof:   tnl …` z liczników łatki Mesy `0004-tnl-draw-liczniki-czasu` (wiązanie tablic, indeksów, konwersje typów, `get_space`, `free_space`, `vbo_rebase_prims` razem z ponownym rysowaniem). Obraz bez zmian. |
| `guard=1` | **1 (domyślne od 19.12.2026)** | W4.1 (docs/27). `guard=0` wyłącza. Pas ochronny: indeksowany trójkąt, który Mesa musiałaby obciąć tylko do boków viewportu, idzie do układu bez obcinania, gdy wszystkie wierzchołki mieszczą się w `-guardlim`…`guardlim-1` px (domyślnie 2048, jak D3D HAL-a, docs/03), a viewport obejmuje prostokąt nożyczek. Wymaga łatki Mesy 0003 (`Driver.Render.ClipTri` przed `clip_tri_4` w `clip_elt_triangles`). Quake 3 profil Z: 640×480 27,21 → 26,69 s, 1024×768 54,21 → 53,34 s (p95 60,1 → 58,7 ms). Obraz: inna interpolacja w trójkątach przecinających krawędź ekranu (0,1–0,9 % pikseli klatki, wizualnie bez różnic). |
| `guardlim=N` | 2048 | Granica pasa ochronnego dla `guard=1` (diagnostyka). |
| `texstage=1` | 1 | Zmiana prostokąta tekstury, której układ może jeszcze używać, przez bufor pośredni w karcie i kopię 2D w liście (bez czekania na układ, sekcja „Quake 2”). `texstage=0`: synchronizacja jak dawniej. Obraz pewny dopiero razem z `sync2d=1`. |
| `sync2d=1` | 1 | Zabezpiecza operacje 2D między trójkątami jednej listy: trójkąt poza ekranem przed grupą kopii i po niej oraz ponowny zapis rejestrów tekstury po zmianie jej treści. Bez tego trójkąt po podmianie potrafi mieć cudzą albo starą teksturę, a układ przy dwóch jednostkach tekstur czasem staje (sekcja „Podmiany tekstur w trakcie klatki: `sync2d`”). Szybkość gier bez zmian. |
| `hangreset=1` | 1 | Gdy układ stanie na liście ICD, ICD go resetuje i rysuje dalej (`gl/hang.c`, ostatnia sekcja). `hangreset=0`: bez tego, układ podnosi najwyżej `GPUWD.EXE`. |
| `sgis=1` | 0 | `GL_SGIS_multitexture` w `GL_EXTENSIONS` (wrappery na funkcje ARB są zawsze). Domyślnie nie, bo Quake 2 3.14 jest z nim wolniejszy (sekcja „Quake 2”). |
| `bgdefer=1` | **1 (domyślne od 19.12.2026)** | W3.1 (docs/27). `bgdefer=0` wyłącza. Po pełnym Clear Z16 do 0xFFFF (przez układ) trójkąty ze stałym Z=1 (niebo z `glDepthRange(1,1)`), LEQUAL z zapisem Z, bez mieszania, testu alfa, szablonu i przesunięcia, idą do RAM zamiast do listy, z tym samym stanem i tymi samymi pasami wierzchołków. Wysyłane są przed pierwszym rysowaniem, które mogłoby zależeć od koloru tła: mieszanie bez EQUAL, maska koloru, Clear Z, linie i punkty, swrast, kopia na ekran, Flip, Finish, zmiana tekstur. Po drodze dozwolone tylko trójkąty nieprzezroczyste z LESS/LEQUAL i zapisem Z oraz trójkąty EQUAL, z Z wierzchołków poniżej 0xFFFF z zapasem (`zmargin` + G/256, dla trójkątów zdegenerowanych i stromych `zmargin`+1 z GLBENCH d). Tło rysuje się wtedy tylko tam, gdzie nic go nie zakryło, z tym samym Z co w oryginale. Quake 3 1024×768 profil Z: 56,04 → 54,22 s (24,0 → 24,8 fps), p95 61,0 → 60,0 ms; 640×480: 27,61 → 27,09 s. Obraz: kolor nieba przy krawędziach zasłon różni się w kilkudziesięciu pikselach na klatkę o 1–2 poziomy (do 9/255), bo układ liczy teksturę inaczej obok pikseli odrzuconych testem Z; to samo daje zmiana kolejności rysowania w samym programie (GLBENCH n, obrazy 255/256). |
| `flip=1` | 0 (wyłączone) | W pełnym ekranie (okno na cały ekran, na pierwszym planie, niczym niezasłonięte, 16 albo 32 bpp) SwapBuffers nie kopiuje obrazu, tylko na końcu listy klatki zmienia początek obrazu (0x216C) na bufor, do którego rysowano; następna klatka rysuje do drugiego bufora, dopiero gdy układ przyjmie zmianę. Na czas Flipa CR51 bit 2 (bez czekania na odświeżenie, jak przy kopii); przy wyjściu z pełnego ekranu, zmianie rozmiaru, utracie powierzchni i końcu procesu ekran wraca na pulpit. Obraz bez zmian. Zysk tylko razem z `lazyfinish=1`, gdy granicą jest układ: Quake 3 `demo001` 1024×768×16 23,6 → 27,3 fps, 640×480 bez zmian (57,0) (`docs/09`). |

Bez zmiany obrazu i domyślnie włączone są m.in. `lodfix=1` (wybór mipmapy jak w OpenGL) i
`sqclip=1` (obcinanie świateł dynamicznych do kwadratu tekstury); opis i pomiary w `docs/09`.

## Wyniki G0 (13.12.2026)

`GLBENCH.EXE` (`tools/tecra/bench/glbench.c`), okno 640x480, pulpit 16 bpp, PIII-M 847 MHz.
Klatka: Clear koloru i Z, scena, SwapBuffers; 2000 trójkątów, czas do `glFinish`.

| Test | Microsoft GDI Generic | Mesa programowo | Mesa null, bez SSE | Mesa null, SSE |
| --- | --- | --- | --- | --- |
| 1 clear (µs/klatkę) | 11 544 | 24 255 | 24 | 28 |
| 2 imm | 27 159 | 51 927 | 3 666 | 2 829 |
| 3 arrays | 27 054 | 49 113 | 2 688 | 1 368 |
| 4 elts | 25 192 | 48 423 | 2 113 | 1 076 |
| 6 culled | 14 661 | 26 534 | 2 665 | 1 460 |
| 7 tex | 92 581 | 376 094 | 2 719 | 1 397 |
| 8 q3 | brak rozszerzeń | 1 000 272 | 987 | 550 |
| 9 q3pass | 450 820 | 960 177 | 2 018 | 1 125 |

- ICD działa w Windows 98: opengl32 znajduje go przez escape 0x1101 (`.drv` odpowiada: wersja 2,
  sterownik 1, nazwa `TRID9910`), pokazuje 3 nasze formaty przed 24 formatami Microsoftu,
  kontekst, `wglGetProcAddress` dla rozszerzeń i wszystkie testy bez błędów GL (pewne).
- Koszt rdzenia (tryb null: API, vbo, przekształcenie, przycinanie, budowa wierzchołka
  sprzętowego 36 B przez `_tnl_build_vertices`) z SSE: 0,28 µs na trójkąt w scenie q3
  (`glLockArraysEXT` + `glDrawElements`, 66 wierzchołków na 100 trójkątów, dwie tekstury),
  0,54 µs indeksowane, 0,68 µs bez indeksów, 1,4 µs w trybie natychmiastowym (pewne).
- Wniosek bramki (prawdopodobne): rdzeń nie będzie wąskim gardłem. Układ potrzebuje ok. 1,2 µs
  na trójkąt 10x10 px (`docs/05`), czyli ponad czterokrotnie więcej niż rdzeń w scenie q3.
  Bezpośredniego porównania z D3D na nieprzekształconych wierzchołkach (T&L runtime'u) jeszcze
  nie ma; ścieżka D3D z gotowymi wierzchołkami TL kosztuje w HAL-u 0,19 µs na trójkąt.
- `q3pass` kosztuje dwa razy tyle co `q3`. Mesa 7.8 nie zachowuje przekształconych wierzchołków
  między wywołaniami w obrębie `glLockArraysEXT`. Multitekstura pozwala nałożyć mapę światła
  w pierwszym przebiegu. Powtórzenia pozycji w innych przebiegach z EQUAL opisuje
  [analiza śladu i obsługi blokad](14-opengl-mesa-i-koszt-klatki.md).
- Rasteryzacja programowa Mesy jest ok. 2 razy wolniejsza od Microsoftu (Clear z kopią
  RGBA8888 do DIB-u 565 i `SetDIBitsToDevice` 24 ms zamiast 11,5 ms). Bez znaczenia: w G3
  bufory przejdą do pamięci karty.
- Raz (przebieg po podmianie DLL-a) opengl32 nie załadował ICD i użył formatów Microsoftu,
  bez śladu w logu `tridgl`; następny przebieg bez zmian zadziałał. `GLBENCH` zapisuje teraz
  odpowiedź `.drv` na escape 0x1101, żeby przy powtórce rozstrzygnąć, czy to `.drv`
  (warunek w 1000:B450: DGROUP:0x663F & 3 = 0 i G+0x56 bit 0 = 0) (do sprawdzenia).

### Quake 3 Arena Demo (1.11) na ścieżce programowej

`C:\Q3ADEMO\QUAKE3.EXE +set r_fullscreen 0 +set r_mode 3 +set logfile 2 +set nextdemo quit
+timedemo 1 +demo demo001` (wynik w `DEMOQ3\QCONSOLE.LOG`); zrzuty klatek przez
`+set cl_avidemo 1` zamiast `+timedemo 1` (TGA w `DEMOQ3\SCREENSHOTS`).

- Pierwszy przebieg: gra nie znalazła `GL_EXT_compiled_vertex_array` ani `GL_EXT_texture_env_add`,
  choć Mesa je zgłaszała. Quake 3 1.11 kopiuje `GL_EXTENSIONS` do bufora 1024 znaków i szuka
  w kopii, a pełny napis Mesy ma ok. 3250 znaków w kolejności alfabetycznej (pewne, z logu gry:
  napis urwany po ok. 1000 znakach). Gra rysowała wtedy wierzchołek po wierzchołku
  (`glArrayElement`): 57,8 fps w trybie null.
- Poprawka w `gl/swctx.c`: własna lista rozszerzeń w ustalonej kolejności (30 pozycji, ok. 800
  znaków, najważniejsze dla Quake 3 na początku), tylko spośród włączonych w Mesie; GLSL
  wyłączony całkiem, więc `GL_VERSION` = 1.5; granice jak w sprzęcie klasy TNT2: tekstury do
  2048x2048 i dwie jednostki tekstur (trzecia jednostka układu do decyzji w G1).
- Po poprawce gra używa multitekstury, `GL_EXT_compiled_vertex_array` i `GL_EXT_texture_env_add`
  oraz rysuje jednym `glDrawElements` na powierzchnię. `timedemo demo001` w trybie null:
  1346 klatek w 17,3 s, **77,7 fps**. To górna granica od strony CPU (gra i rdzeń Mesy, bez
  rysowania) w oknie 640x480 na PIII-M 847 MHz (pewne).
- Ścieżka programowa: 68 klatek `cl_avidemo` w 163 s (ok. 2 s na klatkę z zapisem TGA). Zrzuty
  poprawne: tekstury z mipmapami, mapy światła, modele, smuga raila (mieszanie addytywne), HUD
  i czcionki (pewne, oglądane). Zrzut czyta bufor przez `glReadPixels`, więc sprawdza
  rysowanie Mesy; kopię na ekran sprawdził `GLBENCH`.
- Format pikseli wybrany przez grę: 1 (16 bpp, Z 16, bez szablonu; demo ma `r_stencilbits 0`).
- G0 zamknięte. Dalej G1: opis rejestrów silnika 3D potrzebnych Quake 3.

## Wyniki G1 (13.12.2026)

Przemiatanie stanów D3D7 (`STATESWP.EXE`, 385 eksperymentów) z zapisem list oryginału i
`tools/tecra/g1map.py`. Opis rejestrów: `docs/08-rejestry-3d.md`.

- Znane kodowanie (pewne, z zapisu list) wszystkiego, czego Quake 3 używa: format wierzchołka i
  komenda trójkąta, cel rysowania i bufor Z (adres, pitch, format, funkcja, zapis), test alfa,
  współczynniki mieszania, culling, Z-bias (naklejki), tekstury (13 formatów z DXT, rozmiary
  1–2048 także prostokątne, gniazda poziomów mipmap, adresowanie, filtry, przesunięcie LOD) i
  kombinery dwóch jednostek (tabele operacji i argumentów; odpowiedniki GL_REPLACE, GL_MODULATE,
  GL_DECAL, GL_ADD). Do tego szablon i mgła.
- Układ ma dwie jednostki tekstur ze wspólną pulą co najmniej 10 gniazd na poziomy mipmap.
- Do sprawdzenia obrazami w G4: wierzchołek koloru przy cieniowaniu płaskim, punkty i linie, alfa
  celu i cel 32 bit, dwa banki 0x2D00, klucz koloru, indeks tablicy mgły, liczba gniazd.
- G1 zamknięte w zakresie Quake 3. Dalej G2 (wspólny pierścień list) i G3 (rysowanie do
  powierzchni DirectDraw).

## G2: dostęp ICD do układu

ICD działa w procesie gry, poza callbackami DirectDraw, a z układu korzystają też GDI (`.drv`
Toshiby) i HAL. Trzeba więc wiedzieć, co chroni rejestry przed równoczesnym zapisem.

**Pomiar (13.12.2026).** `W16TEST.EXE` sprawdził funkcje blokady Win16 z kernel32 (eksportowane
tylko numerem, `hal/w16lock.h`): `_ConfirmWin16Lock` zwraca, ile razy wątek ją trzyma, para
`_EnterSysLevel`/`_LeaveSysLevel` kosztuje 107 ns. Pośrednik HAL-a pyta o blokadę przy wejściu do
każdego callbacku (`tecractl.py stats`, kolumna W16). Po `DDTEST` i `D3DBENCH` w oknie i w pełnym
ekranie: 53 021 wywołań pod blokadą, 42 bez niej, wszystkie bez niej to CreateSurfaceEx, które nie
dotyka układu. DrawPrimitives2, Blt, Flip, Lock i reszta callbacków silnika zawsze pod blokadą
(pewne). GDI jako kod 16-bitowy działa pod nią zawsze.

**Wniosek: Win16Mutex jest blokadą silnika.** Projekt:

- ICD buduje listy komend w pamięci bez blokady, a każdy dostęp do układu (uruchomienie listy,
  zapis MMIO, odczyt stanu, czekanie) robi pod Win16Mutex. Blokadę trzyma krótko: GDI i USER stoją
  w tym czasie, więc czekanie na układ zwalnia ją między odczytami.
- Pod blokadą ICD robi to samo co HAL: G+0x88 = 0xFF na czas zapisów (VDD nie przełączy wtedy na
  DOS), sprawdza G+0x56 bit 0 i bit 10 (Windows w tle, pamięć VGA u DOS-a) i wtedy nie dotyka układu.
- Adresy (MMIO, pamięć karty, bufory AGP) i stan silnika (czy oryginał ma kontekst D3D, czy jego
  pierścień jest pusty) ICD dostaje od naszego HAL-a przez pamięć współdzieloną, tak jak dziś agent
  i programy testowe (`tridev.h`: G, MMIO, framebuffer).
- Gdy działa kontekst D3D oryginału, silnik należy do niego (`docs/06`); ICD czeka albo rysuje
  programowo. W zwykłym użyciu (jedna gra) się to nie zdarza.

**Interfejs HAL → ICD (zrobiony 13.12.2026).** Nagłówek `hal/tridicd.h`, po stronie HAL-a
`hal/newhal.c`, po stronie ICD `gl/hw.c`.

- **Blok `TridHalIcd`:** nazwane odwzorowanie pliku stronicowania, które nasz HAL tworzy przy
  `DriverInit` (w `DDHELP.EXE`, więc żyje do końca sesji), tylko w trybie `new`. Zawiera G, MMIO,
  adres i rozmiar pamięci karty, liczbę kontekstów D3D oryginału, pole `owner` i opis buforów list.
  ICD otwiera je przy pierwszym kontekście; gdy bloku nie ma, tworzy obiekt DirectDraw
  (`ddraw.dll` ładowany dopiero wtedy), co wywołuje `DriverInit`, i próbuje drugi raz.
- **Protokół `owner`** (kto mógł zostawić w układzie niedokończoną pracę), zmieniany pod
  Win16Mutex:
  - HAL na wejściu każdego callbacku, przed oryginałem i przed naszym kodem: jeśli właścicielem
    jest ICD, czeka na koniec transferu listy (0x2370 bit 8) i bezczynność (0x2800 bity 0 i 31),
    potem właścicielem jest HAL. Gdy nic nie czeka, to jeden odczyt pamięci.
  - ICD przy wejściu (`tgl_hw_enter`): bierze Win16Mutex; odmawia, gdy istnieje kontekst D3D
    oryginału albo G+0x56 ma bit 0 lub 10; zapala G+0x88. Jeśli właścicielem był HAL, czeka na
    opróżnienie kolejki zapisów i bezczynność silnika 2D, wyłącza kolejkę (0x2C04 bit 22; listy
    działają bez niej, jak u oryginału) i zostaje właścicielem. Bit kolejki sprawdza przy każdym
    wejściu, nie tylko przy przejęciu, bo `.drv` włącza kolejkę sam, gdy znika ostatni obiekt
    DirectDraw (przebieg Quake 3 w G3 skończył z włączoną kolejką). HAL włącza kolejkę z powrotem przy
    swoim następnym blicie, jak dotąd.
  - GDI przy obiekcie DirectDraw czeka przed każdą operacją na koniec list i bezczynność (`.drv`,
    `docs/03`), więc listy ICD go nie wyprzedzą. W drugą stronę ICD, tak jak oryginał, nie czeka na
    ostatnią operację GDI przed uruchomieniem listy (prawdopodobne, że układ to obsługuje: oryginał
    robi tak samo).
- **Bufory list:** ICD pisze w bufory AGP oryginału, ale tylko gdy jego pierścień jest pusty (brak
  kontekstu D3D) i tylko w te, których nie dotknie (wszystkie poza bieżącym i następnym). Maskę
  wolnych buforów HAL liczy przy `DriverInit` i po ostatnim ContextDestroy, a przy ContextCreate ją
  zeruje (`list_gen` mówi ICD, że trzeba wybrać od nowa). Adresy danych oryginału jak w `LISTTEST`,
  więc tylko dla znanej wersji 6.50.6046.

**Wynik na Tecrze (13.12.2026, `GLBENCH`, HAL w trybie `new`):**

| Co | Wynik |
| --- | --- |
| blok od HAL-a | G 0x8031158A, MMIO 0xCC952000, pamięć karty 0xCCD92000 (16 MB) |
| bufory list oryginału | 4 po 3 MB (AGP 0xF2000000–0xF2BFFFFF), start 0xA0001; wolne dla ICD bufory 2 i 3 (6 MB) |
| pierwsze wejście (przejęcie od HAL-a) | 3,8–5,5 µs |
| para `tgl_hw_enter`/`tgl_hw_leave` z silnikiem już u ICD | 126 ns |
| liczniki po dwóch przebiegach | przejęć przez ICD 2, ustąpień HAL-a 1, przekroczonych limitów 0 |

Stan układu przy przejęciu: 0x2120 = 0x04, 0x2370 = 0, 0x2800 = 0x84AA8AFF (bezczynny),
0x2C04 = 0x029C05C0 (kolejka wyłączona). Liczba buforów różni się od `docs/03` (5 × 3 MB albo
4 × 2 MB): na Tecrze jest 4 × 3 MB (pewne, odczyt z danych oryginału).

## G3: bufory okna w pamięci karty (13.12.2026)

Pliki: `gl/surf.c` (DirectDraw i bufory jako renderbuffery Mesy), zmiany w `gl/swctx.c` i
`gl/icd.c`. Ustawienie `[gl] vram=1` w `TRIDGL.INI` (domyślne); `vram=0` wraca do buforów
programowych z G0.

- **DirectDraw w procesie gry.** Jeden obiekt DirectDraw 7 na proces (`DDSCL_NORMAL`, bez okna),
  wspólny dla kontekstów, z powierzchnią główną. Formaty Z z `IDirect3D7::EnumZBufferFormats`
  (Tecra: Z16, Z24 z 8 bitami szablonu, Z32).
- **Bufory.** Kolor to powierzchnia pozaekranowa `OFFSCREENPLAIN | 3DDEVICE` w pamięci lokalnej
  karty (gdy brakuje miejsca: pamięć systemowa), Z to powierzchnia `ZBUFFER`. Z z szablonem to
  jedna powierzchnia Z24S8 podpięta w Mesie jako bufor głębi i szablonu. Mesa rysuje do nich
  programowo pod adresem z Lock (`DDLOCK_NOSYSLOCK`), z odwróconymi wierszami, bo OpenGL liczy y od
  dołu. Przedni bufor przy podwójnym buforowaniu jest programowy (tylko `glDrawBuffer(GL_FRONT)`
  i odczyt).
- **SwapBuffers** to Blt powierzchni na ekran z clipperem okna (DirectDraw sam przycina do
  widocznych części okna), potem czekanie na koniec Blt, bo procesor zaraz rysuje w tym samym
  buforze. Utracone powierzchnie (zmiana trybu) są odtwarzane przy MakeCurrent i po SwapBuffers.
- **Formaty pikseli:** drugi format 16-bitowy ma teraz Z24 i 8 bitów szablonu (wcześniej Z16
  i szablon), bo układ zna szablon tylko w Z24S8 (`docs/08`).

**Wyniki** (`GLBENCH` w oknie 640×480, kolor 16 bpp, Z16; µs na klatkę):

| Test | G0 (pamięć systemowa) | G3 (pamięć karty) |
| --- | --- | --- |
| clear | 25 119 | 13 350 |
| imm | 52 252 | 113 312 |
| arrays | 49 792 | 111 365 |
| tiny | 30 779 | 20 693 |
| culled | 26 985 | 15 305 |
| tex | 373 744 | 421 994 |
| q3 | 964 511 | 1 185 509 |
| q3pass | 927 647 | 1 645 579 |

Pełny ekran daje te same czasy. Z Z24S8 clear trwa 251 ms, a imm 435 ms na klatkę: czyszczenie
samego Z z zachowaniem szablonu czyta pamięć karty.

- **Zapis do pamięci karty jest szybki, odczyt przez procesor bardzo wolny.** Clear i małe
  trójkąty są szybsze, a kopia na ekran to blit układu zamiast `SetDIBitsToDevice`.
  `glReadPixels` 640×480 trwa ok. 250 ms, czyli ok. 0,8 µs na piksel (pewne, pomiar).
  Rasteryzacja programowa czyta Z przy każdym pikselu i kolor przy mieszaniu, więc jest
  wolniejsza. Nie ma to znaczenia, bo od G4 rysuje układ; przypadki, które zostaną programowe, nie
  mogą czytać pamięci karty piksel po pikselu.
- **Poprawność:**
  - Zrzuty ekranu `GLBENCH` (okno, Z24S8, pełny ekran) są identyczne co do piksela z G0 w testach
    1–8.
  - q3pass różni się najwyżej o 15/255 na kanał. Bufor koloru ma teraz naprawdę 5-6-5 bitów,
    więc mieszanie wieloprzebiegowe zaokrągla po każdym przebiegu; G0 trzymał 8 bitów na kanał
    i zaokrąglał dopiero na ekranie. Tak samo zachowuje się każda karta w 16 bpp (prawdopodobne).
  - `glReadPixels` zwraca to samo co ekran we wszystkich 9 testach; okno i pełny ekran dają
    identyczne obrazy.
  - Quake 3 (`demo001`, zrzuty `cl_avidemo`): 34 klatki z tą samą treścią co w G0, różnice do
    39/255 z tego samego zaokrąglania. Wczytywanie mapy trwa 59 s zamiast 31–34 s (przyczyna do
    sprawdzenia, prawdopodobnie odczyty z pamięci karty).
- **Wygaszony ekran (do sprawdzenia w G6).** W trakcie przebiegu Quake 3 Tecra wygasiła ekran,
  a potem zasnęła. Przez ostatnie 20 klatek przed uśpieniem Blt na ekran zwracał
  `DDERR_SURFACEBUSY`, odczyt bufora w pamięci karty dawał same jedynki (białe zrzuty), a DirectDraw
  nie zgłaszał utraty powierzchni (pewne, log ICD i zrzuty). Nie wiadomo, czy to DirectDraw
  przełącza swoje odwzorowanie pamięci karty na stronę zastępczą, czy układ w trybie oszczędzania
  nie odpowiada. Do sprawdzenia: co wtedy czyta się z MMIO (ważne dla G4: same jedynki wyglądają
  jak „silnik bezczynny”) i czy po powrocie rysowanie wraca do normy. Wygaszanie da się wywołać
  bez usypiania (`SC_MONITORPOWER`). Agent v5 nie pozwala Tecrze zasnąć ani wygasić ekranu
  (`SetThreadExecutionState`).
- **Adresy do G4.** Lock z `DDLOCK_NOSYSLOCK` daje adres aliasu (np. 0x833EDC00), inny niż adres
  pamięci karty z G+0x20 (0xCCD92000). Przesunięcie powierzchni w pamięci karty, potrzebne układowi,
  trzeba liczyć względem aliasu powierzchni głównej albo z opisu powierzchni w DirectDraw.

## G4: rysowanie przez układ (13.12.2026)

Pliki: `gl/hwtri.c` (trójkąty i stan układu), `gl/hwtex.c` (tekstury w pamięci karty), lista
komend w `gl/hw.c`, wypełnienia i powierzchnie tekstur w `gl/surf.c`. Ustawienia w `TRIDGL.INI`:
`tri=1` (domyślne; 0 = rysuje swrast jak w G3), `tex=1` (domyślne; 0 = teksturowane trójkąty
rysuje swrast), `tex32=0` (tekstury bez rozmiaru w 16 bitach; 1 = w 32 bitach), `dither=1`,
`listkb=128` (w G4, zmienione w G5).

**Jak to działa** (pewne, sprawdzone obrazami):

- **Wierzchołki.** Potok tnl Mesy liczy wierzchołki od razu w formacie układu (`docs/08`):
  x, y w pikselach celu z y od góry i środkiem piksela w liczbach całkowitych (x − 0,5,
  H − y − 0,5), z w [0, 1], 1/w, kolor ARGB, potem u, v jednostek 0 i 1. Trójkąt to słowo komendy
  i trzy wierzchołki kopiowane do listy. Culling i `glPolygonOffset` liczy CPU, cieniowanie płaskie
  to kolor ostatniego wierzchołka wpisany we wszystkie trzy.
- **Listy.** ICD pisze listy w wolnych buforach AGP oryginału (blok `TridHalIcd`), dwa odcinki
  na zmianę, uruchomienie co 128 KB, przy `glFlush`, SwapBuffers i przed każdym dostępem swrast
  do buforów. Lista zaczyna się pełnym stanem, potem idą tylko zmiany.
- **Stan.** Z (16 bit i 24+8), funkcja Z, zapis Z, dithering, mieszanie (współczynniki
  dla celu 565, równanie dodawania), test alfa, dwie jednostki tekstur z trybami `glTexEnv`
  REPLACE, MODULATE, DECAL i ADD według formatu bazowego (tabela GL 1.3), filtry i mipmapy,
  zawijanie, lustro i obcięcie. Blok rejestrów tekstur idzie w kolejności oryginału z zapisu G1:
  jedna jednostka, potem druga z bitem 7 rejestru 0x2D00.
- **Tekstury.** Każdy poziom to powierzchnia DirectDraw `DDSCAPS_TEXTURE` w pamięci karty,
  przydzielana przy pierwszym rysowaniu. Mesa trzyma kopię w formacie o układzie bajtów formatu
  układu (565, 1555, 4444, 8888, L8, A8L8; GL_ALPHA i GL_INTENSITY jako A8L8), więc ładowanie to
  kopia wierszy. Gdy brak miejsca, wypadają tekstury najdawniej użyte. Przed zapisem do poziomu,
  który układ mógł jeszcze czytać, ICD czeka na koniec pracy układu. Utrata powierzchni (zmiana
  trybu, DOS) wymusza ponowne załadowanie.
- **Clear** koloru i Z16 to wypełnienia przez Blt naszego HAL-a.
- **Do swrast** (po opróżnieniu listy i czekaniu na układ) idą: mgła, szablon, operacje
  logiczne, maska koloru, `GL_BLEND` i `GL_COMBINE`, tekstury rzutowe, inne cele niż 565
  w pamięci karty, tryby wypełnienia inne niż pełny, wygładzanie, wzorki, linie i punkty oraz
  nożyczki węższe niż okienko widoku. Nożyczki obejmujące okienko widoku nic nie zmieniają, bo
  tnl obcina do okienka (Quake 3 rysuje tak głowy postaci w HUD-zie).

**Wyniki `GLBENCH`** (okno 640×480, 16 bpp, Z16, 3 klatki na test, µs na klatkę):

| Test | G3 (swrast w pamięci karty) | G4a (bez tekstur) | G4b, tekstury 16 bit | G4b, tekstury 32 bit |
| --- | --- | --- | --- | --- |
| clear | 13 350 | 4 058 | | 3 763 |
| imm | 113 312 | 9 534 | | 10 198 |
| arrays | 111 365 | 8 706 | | 8 837 |
| elts | 117 764 | 8 513 | | 8 331 |
| tiny | 20 693 | 6 487 | | 6 651 |
| culled | 15 305 | 5 618 | | 5 558 |
| tex | 421 994 | (swrast) | 8 660 | 8 468 |
| q3 | 1 185 509 | (swrast) | 13 624 | 17 053 |
| q3pass | 1 645 579 | (swrast) | 18 015 | 20 129 |

**Poprawność obrazów `GLBENCH`** (porównanie z G3):

- Testy 1, 4, 6 identyczne co do piksela.
- W testach 2, 3, 5 i 7 różnią się tylko piksele, których środek leży dokładnie na krawędzi
  trójkąta: układ przypisuje je inaczej niż swrast (w teście 2: 10 137 pikseli, wszystkie po
  stronie układu). GL dopuszcza obie reguły, wspólne krawędzie (elts) nie mają szczelin (pewne).
- q3 i q3pass różnią się najwyżej o 16/255 (tekstury 16 bit, filtrowanie układu).
- Wybór poziomu mipmapy przez układ zgadza się z GL: przesunięcie LOD o +0,5 (eksperyment)
  nie zmieniło testu tex, a w q3 dało o 50% pikseli więcej różnych o ponad 16 (pewne).

**Quake 3 Arena Demo 1.11** (`timedemo demo001`, okno 640×480, 16 bpp, tekstury 16 bit):

| Wersja | fps |
| --- | --- |
| G0 tryb null (granica CPU: gra i rdzeń bez rysowania) | 77,7 |
| G3 (swrast w pamięci karty) | ok. 0,5 |
| G4b, nożyczki do swrast | 16,9 |
| G4b, nożyczki obejmujące okienko widoku na układzie | **32,1** |

W całym demie 3,9 mln trójkątów (1,8 mln odrzuconych przez culling), 5 471 Clear przez układ,
121 721 bloków rejestrów tekstur (ok. 90 na klatkę), tekstury 6,5 MB w karcie bez usuwania, żadnego
przekroczenia limitu czekania. Zrzuty `cl_avidemo` (6 z 68 klatek porównane z G0): ta sama treść,
w tym naklejki krwi (przesunięcie Z i mieszanie), napisy HUD-u, głowy postaci, wybuchy
(mieszanie addytywne), broń z odbiciem otoczenia i mapy światła; różnica ponad 48/255 w 0,03–0,15%
pikseli (krawędzie), ponad 16/255 w 0,6–9,6% (tekstury 16 bit).

**Bufory list przy ponownym `DriverInit` (naprawione, pewne).** Gdy proces zwolni ostatni obiekt
DirectDraw w systemie, następny program DirectDraw lub OpenGL wywołuje `DriverInit` od nowa. Przed
poprawką liczba buforów list oryginału malała z każdym takim startem (4, 3, potem brak list), więc
co trzecie uruchomienie programu OpenGL po restarcie rysowało programowo.

- **Przyczyna była w naszym HAL-u.** Poza D3D trzymamy zapalony bit 18 pola G+0x56 (oryginał na
  MMIO, `docs/06`). Oryginał przy `DriverInit` z tym bitem pomija przydział AGP (IOCTL 0x8002)
  i ustawienie liczby buforów, ale i tak zmniejsza ją o jeden (kod: liczba 5 ustawiana tylko
  w gałęzi z listami, zmniejszenie zawsze). Wcześniejsza hipoteza o zbyt małej aperturze AGP była
  błędna: przydział to zawsze pełne 15 MB.
- **Naprawa** (`new_pre_init` w `hal/newhal.c`, wołane przez pośrednika przed `DriverInit`
  oryginału):
  - przy ponownym `DriverInit` HAL bierze Win16Mutex, czeka na listy ICD, gasi
    `TRIDICD_F_LISTS` (ICD zamknie listy przy najbliższym uruchomieniu i otworzy je od nowa)
    i gasi bit 18, żeby oryginał ustawił pierścień jak przy starcie; po `DriverInit` bit wraca;
  - mini-VDD przy każdym IOCTL 0x8002 zwalnia poprzedni obszar AGP i rezerwuje nowy. HAL podmienia
    `DeviceIoControl` w tablicy importów oryginału: pierwszy przydział idzie do mini-VDD, a każdy
    następny dostaje zachowany wynik. Obszar list nie zmienia więc położenia przez całą sesję
    Windows i ICD nie może pisać do zwolnionej pamięci (zamknięcie uchwytu w mini-VDD niczego nie
    zwalnia, pewne z kodu).
- **Sprawdzone na Tecrze:** sześć uruchomień `GLBENCH` pod rząd z `D3DBENCH` w środku i trzy
  uruchomienia Quake 3: zawsze 4 bufory po 3 MB, ICD ma 2 wolne, przydział AGP 15 MB doszedł
  do mini-VDD raz. `q3` w `GLBENCH` 13,5–13,7 ms we wszystkich sześciu, Quake 3 32,2, 32,2
  i 32,1 fps. `D3DBENCH` w pełnym ekranie z czasami jak pomiar bazowy oryginału.

**Poprawione przy okazji:** zmiana stanu w środku listy szła do układu dopiero na początku
następnej listy (G4a). Teraz każda zmiana stanu zaznacza go do wysłania przed najbliższym
trójkątem.

**Dalej:** G5 niżej.

## G5: wydajność, część 1 (13.12.2026)

**Profil.** ICD liczy czas RDTSC w kategoriach (`tgl_prof` w `gl/hw.c`, wynik w `TRIDGL.LOG`
przy zamknięciu kontekstu: µs na klatkę i wywołania na klatkę). Quake 3 `demo001`, okno
640×480, stan po G4:

| Kategoria | µs na klatkę |
| --- | --- |
| Clear (3 na klatkę): uruchomienie listy i wypełnienie przez Blt HAL-a | 9 519 |
| w tym Blt HAL-a (czeka na koniec list ICD, potem na swoje wypełnienie) | 5 733 |
| czekanie na koniec poprzedniej listy przed uruchomieniem następnej | 6 107 |
| SwapBuffers: Blt na ekran przez HAL (czeka na koniec list ICD) | 2 270 |
| przeliczanie stanu (`hwtri_update`, 118 na klatkę) | 1 020 |

Każdy Blt HAL-a zatrzymywał procesor do końca pracy układu, a potem układ stał, dopóki
procesor nie zapisał następnej listy.

**Zmiany:**
- **Clear w liście** (`lclear=1`, domyślnie): wypełnienie silnikiem 2D wprost w liście ICD,
  tymi samymi zapisami co Clear oryginału w D3D (zapis list `D3DBENCH`, test clear): 0x2150
  cel, 0x2158 kolor, 0x215C = ~0, 0x2138, 0x2140, 0x2128 = 0x4004, komenda 0x2124, a po nim
  dwa wypełnienia 1×1 jak u oryginału. Tylko bufory 16-bitowe (565 i Z16); inne przez Blt.
- **Kopia na ekran w liście** (`lpresent=1`, domyślnie): prostokąty obcinania okna
  z obcinacza DirectDraw, każdy kopiowany silnikiem 2D (0x2154 źródło, 0x213C jego pozycja,
  0x2128 = 4, ROP 0xCC) z bufora koloru do pamięci ekranu. SwapBuffers nie czeka na układ.
  GDI przy obiekcie DirectDraw czeka na koniec list (`docs/03`), więc nie pisze do ekranu
  w trakcie kopii. Kodowanie kopii w liście to nasze przeniesienie kopii MMIO z HAL-a
  (oryginał w zapisach kopii w liście nie ma), sprawdzone zrzutami ekranu przez GDI.
- **Listy po 32 KB** (`listkb=32`, w części 1, było 128): układ zaczyna pracę wcześniej
  w klatce (128 KB: 33,5 fps, 32 KB: 34,9, 16 KB: 34,1 przy samym Clear w liście).

**Wyniki** (Quake 3 `demo001`, okno 640×480, 16 bpp, dithering włączony):

| Wersja | fps |
| --- | --- |
| G4 (Clear i SwapBuffers przez Blt HAL-a, listy 128 KB) | 31,9–32,2 |
| Clear w liście | 33,5 |
| Clear w liście, listy 32 KB | 34,9 |
| Clear i kopia na ekran w liście, listy 32 KB | **37,7–37,8** |
| to samo przy 320×240 | 54,6 (z listami 16 KB i kopią przez HAL) |

Po zmianach SwapBuffers kosztuje 75 µs, Clear 11 µs na klatkę. `GLBENCH` (`tex` 8,7 → 6,9 ms,
`imm` 9,8 → 7,1 ms, `q3` 13,5 → 12,6 ms), zrzuty ekranu przez GDI identyczne co do piksela
z G4.

**Granica jest teraz w układzie (prawdopodobne).** Zostało ok. 9,7 ms na klatkę czekania na
koniec poprzedniej listy, a w 320×240 (cztery razy mniej pikseli) tylko ok. 2 ms przy klatce
18 ms czasu procesora. W 640×480 układ potrzebuje więc ok. 26 ms na klatkę Quake 3 (wypełnianie
z teksturami, mieszanie, dwie jednostki), a procesor ok. 16 ms. Ustawienia gry są domyślne
(`GL_LINEAR_MIPMAP_NEAREST`, `picmip 1`), filtr odpowiada im w układzie.

**Pełny ekran** (`r_fullscreen 1`, tryb 640×480×16): **39,6 fps**. Zmiana trybu ekranu wywołuje
ponowne `DriverInit`, listy zostają (4 bufory, przydział AGP oddany z zachowanego, `docs/07` G4).
Kopia na ekran działa tu tak samo jak w oknie (okno gry zajmuje cały ekran).

**Jeden nowy wierzchołek na trójkąt** (`vreuse=1`, domyślnie): gdy trójkąt dzieli krawędź
z poprzednim w tej samej liście (indeksy w VB tnl, bez wierzchołków z obcinania, bez cieniowania
płaskiego i przesunięcia Z), komenda z kodem gniazd (`docs/08`) i tylko nowy wierzchołek: 10 słów
zamiast 28 przy dwóch jednostkach. W Quake 3 to połowa trójkątów (1,98 mln z 3,95 mln), list
na klatkę 8 zamiast 11, **38,3 fps** (było 37,8). Mało, bo układ ogranicza wypełnianie pikseli,
nie pobieranie. Obraz: `GLBENCH` identyczny co do piksela, klatki `cl_avidemo` z Quake 3 różnią
się od `vreuse=0` o 0–61 pikseli, tyle samo co dwa przebiegi `vreuse=0` (0–52, losowe efekty).

**Następna lista przed bezczynnością układu (pytanie 1 z `docs/06`): nie warto (pewne co do
zysku).** Z 9,8 ms czekania na klatkę 9,5 ms to czekanie na koniec pobierania poprzedniej listy
(0x2370 bit 8), a tylko 0,3 ms od pobrania do bezczynności: kolejka poleceń w układzie jest
płytka i pobieranie idzie w tempie wykonywania. Uruchamianie zaraz po pobraniu dałoby najwyżej
0,3 ms, przy ryzyku zawieszenia; ICD dalej czeka na bezczynność jak oryginał.

**GDI obok OpenGL.** `GDISTRES` z Quake 3 jako programem potomnym: 0 złych pikseli na 114 768
sprawdzonych, gra 35,0 fps przy stałym rysowaniu GDI obok. Pierwsze przebiegi zgłaszały ok. 2 000
złych pikseli także w trybie `null` (ICD nie dotyka układu) i ze starą ścieżką: dolna część okna
`GDISTRES` leżała pod paskiem zadań. Okno przesunięte wyżej (y = 480).

## G5: wydajność w 16 bpp, część 2 (13.12.2026)

**Rosnące listy** (w tej serii `lazy=1`, `listkb=4`). Po każdych 4 KB ICD sprawdza,
czy poprzednia lista jeszcze działa. Jeśli tak, procesor dopisuje do bieżącej listy
aż do kolejnego sprawdzenia lub końca odcinka AGP. Jeżeli układ jest wolny, ICD wysyła
listę. Jawne opróżnienie nadal wymusza wysłanie i przechodzi przez te same kontrole
bezczynności oraz własności silnika. Powrót do części 1 przez `lazy=0` i `listkb=32`.

Quake 3 `demo001`, okno 640×480×16, Z16, `picmip 1`, `GL_LINEAR_MIPMAP_NEAREST`,
światła dynamiczne włączone. W jednej serii stałe 32 KB dały 38,2 fps, rosnąca
lista sprawdzana co 32 KB dała 40,3 fps, co 8 KB 42,6 fps i co 4 KB **43,2 fps**.
Dziewięć zrzutów GLBENCH zgodnych ze wzorcem według porównania w pierwszej sesji.

Próby wycofane lub bez zysku:

- Odroczenie wysyłania przy SwapBuffers z dodatkowym wątkiem dało 42,7 zamiast
  43,2 fps, przy 320×240 odpowiednio 57,7 i 59,5 fps.
- Pełny ekran 640×480, eksperymentalna wersja z przełączaniem buforów dała 46,1 fps
  wobec 45,8 fps z kopią. Po GLBENCH pozostał ustawiony bit 2 CR51. Kod usunięty,
  po przywróceniu kopii wykonano restart.
- Dithering włączony i wyłączony dał w oknie po 43,3 fps.

**Profil klatek.** `[gl]` w TRIDGL.INI, `log=1` i `frametimes=1` (domyślnie 0).
Przy zamykaniu kontekstu ICD wypisuje do TRIDGL.LOG pierwsze 2048 odstępów między
SwapBuffers. Po słowie `times` jest indeks od zera i do 16 czasów w µs. Profil jest
wspólny dla procesu. W logu narastającym należy brać ostatni start ICD. Histogram
obejmuje też ładowanie gry. W poniższej serii z 1378 odstępów bierzemy ostatnie
1345 między 1346 klatkami dema. Ich suma zgadza się z czasem z konsoli gry.

Porównanie plików z tej samej sekwencji klatek:

```sh
python3 -I tools/tecra/frametimes.py --last 1345 work/results/g5/diag/0.log work/results/g5/diag/4.log
```

**Koszt grup trójkątów.** Tymczasowa wersja ICD pomijała wybraną grupę w `hw_tri`
po odrzuceniu tylnych ścian. Zostają transformacje i część pracy nad stanem. Zmienia
się obraz, także zawartość Z i koszt kolejnych przejść. Wyników nie można sumować.
Ostatnia kolumna to średnia dla tych samych 68 odstępów, które były najdłuższe
w pierwszym przebiegu kontrolnym. Pliki lokalne w `work/results/g5/diag/`.

| Plik | Pominięta grupa | fps | p99 (ms) | ≥40 ms | 68 odstępów (ms) |
| --- | --- | ---: | ---: | ---: | ---: |
| 0 | żadna | 43,3 | 44,3 | 30 | 40,21 |
| 1 | mieszanie ONE, ONE | 44,5 | 42,4 | 17 | 38,22 |
| 2 | mieszanie z celem ONE, źródło inne niż ONE | 45,9 | 39,7 | 14 | 35,65 |
| 4 | mieszanie z celem innym niż ONE | 52,0 | 28,5 | 0 | 24,59 |
| 7 | całe mieszanie | 56,8 | 22,8 | 0 | 19,42 |
| 8 | bez mieszania, dwie jednostki tekstur | 51,9 | 39,0 | 13 | 35,16 |
| 16 | bez mieszania, najwyżej jedna jednostka | 45,1 | 44,3 | 25 | 40,02 |
| 0b | żadna, powtórzenie | 43,2 | 44,3 | 30 | 40,17 |

W okolicy odstępów 937–942 (numeracja od zera po odcięciu ładowania) grupa 4
odpowiada za dużą część spadku płynności. Po jej pominięciu czasy spadają z ok.
50 do 20 ms i brakuje części HUD. Nie ustalono, które efekty są w tym miejscu
widoczne. Pomijanie trójkątów służyło wyłącznie do diagnozy.

**Próby bez pomijania geometrii.** Ograniczenie powtórzeń w bloku rejestrów
tekstur (plik 256) wyeliminowało 1 160 857 zapisów w przebiegu, ale dało 43,2 fps.
W połączeniu z testem alfa (288) wyszło 43,9 fps wobec 44,0 z samym testem
alfa (32). Wersja z ograniczeniem zapisów wycofana.

**Odrzucanie przezroczystych pikseli** (`alphazero=1`, domyślnie włączone tylko przy nieaktywnym ditheringu sprzętowym).
Przy równaniu ADD i współczynnikach SRC_ALPHA i ONE_MINUS_SRC_ALPHA lub ONE
fragment o zerowej alfie pozostawia kolor celu. Wtedy ICD może włączyć sprzętowy
test alfa GREATER 0, jeśli aplikacja nie używa własnego testu, nie zapisuje Z i układ nie wykonuje ditheringu.
Szablon trafia do swrast. Test nie zmienia współczynników mieszania.

Ważne ograniczenie potwierdzone zrzutami. GLBENCH pkz, testy 116 i 117, osiem
warstw tekstury RGBA z przezroczystym pasem i gradientem alfa. Pierwsza wersja
bez warunku na dithering (`a0` i `a1`) dawała w Quake 3 43,3 i 44,0 fps, ale
z ditheringiem w obu testach GLBENCH zmieniała 46 800 z 307 200 pikseli.
Bez ditheringu (`d0` i `d1`) pary BMP są identyczne. Dlatego kod sprawdza
bit EN_DITHER przy składaniu stanu. W tej serii domyślne było `dither=1`.
Obecnie `gl/icd.c` przyjmuje domyślnie `dither=0`.
Wymuszenie `alphazero=0` wyłącza optymalizację niezależnie od ditheringu.

Końcowy ICD, `dither=0`, porównanie `g0.log` i `g1.log` w tej samej wersji DLL:

| alphazero | fps | p99 (ms) | maks. (ms) | ≥40 ms | średnia 68 najwolniejszych z g0 (ms) |
| --- | ---: | ---: | ---: | ---: | ---: |
| 0 | 43,2 | 44,3 | 51,7 | 30 | 40,18 |
| 1 | 43,9 | 42,6 | 48,2 | 19 | 38,35 |

Zrzuty GLBENCH 116 i 117 zgodne bajt w bajt przy `dither=0` (g0/g1) oraz
przy `dither=1` (gd wobec a0, czyli wersji kontrolnej bez optymalizacji).
Porównanie nie obejmowało zrzutów Quake 3. Na Tecrze po testach przywrócono
poprzedni ICD, INI z `dither=0` i poprzedni GLBENCH.

**GLBENCH p.** We wcześniejszych pomiarach `z` i `zodrz` miały odwróconą kolejność
głębokości, `q3` odrzucał siedem z ośmiu warstw, a w `addz` wszystkie przechodziły
(brak zapisu Z i głębokość mniejsza od wartości Clear). Po poprawce 30 klatek
na test w oknie 640×480, osiem warstw z Clear i SwapBuffers, czasy na klatkę
z `work/results/g5/diag/fill.txt`:

| Test | Wynik (ms) |
| --- | ---: |
| z, osiem zapisanych warstw | 23,59 |
| zodrz, tylko pierwsza zapisana | 11,34 |
| q3, dwie tekstury i osiem zapisanych warstw | 39,21 |
| q3add, test Z bez zapisu, mieszanie ONE, ONE | 34,53 |
| addz, odrzucenie wszystkich warstw przez Z | 9,60 |

Dalsze pomiary G5, w tym ustawienie `coverage=1`, opisuje
[analiza wydajności OpenGL w 16 bpp](09-wydajnosc-opengl-16bpp.md). Rysowanie układem przy pulpicie
32 bpp (od 23.12.2026): [docs/42](42-opengl-32bpp.md).

## Co wnosi ICD Tridenta z 6.50.6077 (13.12.2026, `scripts/analyze-6077.sh`, `work/out6077/`)

Nowszy sterownik Tridenta (kopia z Tecry, `work/tecra/bak6077/`) ma własny ICD `TRIDICDF.DLL`
na kodzie przykładowym OpenGL (ścieżki „OG”, geometria na CPU z MMX). Opis własnymi słowami,
bez przenoszenia kodu.

**Budowa.** Bufory to powierzchnie DirectDraw (jak u nas, G3), SwapBuffers przez Blt. Z `.drv`
rozmawia escape'em 0x1100 (`ExtEscape`, wejście 0x2C bajtów), stamtąd bierze adresy; blokada
Win16Mutex przez KERNEL32 o numerach 93, 97, 98 (jak `hal/w16lock.h`). Rysuje albo przez port
wierzchołka MMIO (0x2818–0x2864), albo przez listy komend z tymi samymi pakietami, co HAL.
Nie potwierdzono w ICD pakietów 0x7FD0–0x7FD2. Wcześniejsze dopasowania
bajtów w TRIDICDF.DLL obejmowały m.in. granice instrukcji i adresy w tablicach.
Próby ścieżki C z HAL-a opisuje [docs/12](12-tnl.md). Rozszerzenia skromniejsze
od naszych: `ARB_multitexture`, `EXT_abgr`, `EXT_bgra`, `EXT_compiled_vertex_array`,
`EXT_packed_pixels`, `EXT_paletted_texture`, `EXT_vertex_array`, `WIN_swap_hint`.

**Rzeczy, które nasz ICD robi dziś programowo (swrast), a układ umie (pewne z kodu ICD,
działanie na Tecrze do sprawdzenia):**

| Funkcja OpenGL | Jak robi to ICD Tridenta | U nas dziś |
| --- | --- | --- |
| nożyczki i prostokąty obcinania okna | 0x2C80 = dół \| góra << 16 \| 0x8000, 0x2C84 = prawa \| lewa << 16, 0x2C88 = 0xFFFFFFFF; przy kilku prostokątach okna rysuje partię raz na prostokąt | nożyczki mniejsze od okienka widoku: swrast (`F_SCISSOR`); 0x2C80/0x2C84 ustawiamy tylko na cały bufor |
| `glColorMask` | 0x2C94 = maska bitów piksela złożona z masek kanałów według formatu celu | swrast (`F_MASK`) |
| `glPolygonMode` LINE i POINT | pole prymitywu w słowie formatu: 0x20 trójkąty, 0x40 linie, 0 punkty | swrast |
| linie i punkty | te same kody prymitywu (prawdopodobne dla `GL_LINES`, `GL_POINTS`) | swrast z czekaniem na układ przed każdą partią |
| mgła GL | 0x2C08–0x2C14 i tablica 0x2CBC/0x2CC0 (kodowanie już w `docs/08`) | swrast (`F_FOG`) |
| szablon | 0x2C60–0x2C70 (kodowanie już w `docs/08`) | swrast (`F_STENCIL`) |
| przesunięcie Z | 0x2C1C/0x2C20 z flagą w 0x2C00 | CPU, działa |
| culling | bit 16 komendy wybiera odrzucaną orientację, kierunek z `glFrontFace` | CPU, działa (taniej: trójkąt w ogóle nie trafia do listy) |
| płaski kolor bez tekstury | 0x2C90 = kolor ARGB, wierzchołek to tylko x, y (2 słowa) | pełny wierzchołek 5 słów |
| tekstury paletowe | paleta przez port 0x2CC0 | brak rozszerzenia |

Dla Quake 3 to nic nie zmienia (granica w wypełnianiu, a gra tych funkcji prawie nie używa),
ale każda z nich usuwa przejście na rysowanie programowe, które w innych programach kosztuje
dziesiątki razy więcej (G6, solidność). HAL 6077 różni się od 6046 tylko listą gier z profilami
i usuniętymi ustawieniami `EnableAGPAdjust`, `ViewPortAdjust`; zestaw rejestrów ten sam.

### Funkcje z ICD Tridenta w naszym ICD (13.12.2026, `gl/hwtri.c`, `GLBENCH x`)

Zrobione własnym kodem, w kilku miejscach inaczej niż u Tridenta:

| Funkcja | Jak u nas | Wynik na Tecrze |
| --- | --- | --- |
| nożyczki | prostokąt obcinania 0x2C80/0x2C84 z nożyczek przyciętych do bufora; puste nożyczki: nic nie idzie do układu | obraz 220 jak swrast (różnice tylko na krawędziach szerokich linii) |
| `glColorMask` | 0x2C94 w układzie ARGB 8888 (inaczej niż zakładało `docs/07`: maska 565 zapisywała zły kanał) | 221: różnice najwyżej 15/255 (zaokrąglenie gradientu) |
| linie, punkty | czworokąty w liście (szeroka linia i punkt GL), bez kodu prymitywu linii układu; dawniej swrast z opróżnieniem listy i czekaniem na układ | 20 000 linii: 28 ms na klatkę zamiast 314 ms, punkty 27 ms zamiast 270 ms |
| `glPolygonMode` LINE/POINT | krawędzie i wierzchołki z flagami krawędzi tnl jako linie i punkty powyżej; przesunięcie Z dla linii i punktów dalej przez swrast | 223 jak swrast poza pikselami na granicach |
| mgła GL | współczynnik na wierzchołek z tnl w alfie koloru zwierciadlanego (tryb 0x10); także w swrast mgła na wierzchołek, żeby obie ścieżki dawały ten sam obraz (GL dopuszcza to przy każdej wskazówce) | 224 jak swrast (różnice filtrowania tekstur) |
| kolor zwierciadlany | słowo koloru zwierciadlanego, 0x2C04 bit 3 | 224 |
| szablon | 0x2C60–0x2C70 przy buforze 24+8, jedna strona; przy włączonym szablonie bez `alphazero` i `sqclip` (fragmenty bez wpływu na kolor zmieniają szablon) | 225: różnice najwyżej 15/255 |
| Clear Z 24 bit, szablonu, koloru z maską | czworokąt 3D (Z ALWAYS, szablon REPLACE z maską zapisu, kolor przez 0x2C94). Od 23.12.2026 całe słowo Z24S8 czyści wypełnienie 2D 32 bit, a czworokąt zostaje dla samego szablonu, maski zapisu i nożyczek ([docs/42](42-opengl-32bpp.md)) | 226 identyczny ze swrast |

Rejestry mgły i szablonu idą do układu dopiero od pierwszego użycia w kontekście, więc Quake 3
dostaje te same listy co wcześniej: 9 obrazów `GLBENCH z` identycznych ze wzorcem, `demo001`
640×480 49,0 fps w pełnym ekranie (bez zmian) i 46,3 fps w oknie.

**Linie na granicy pikseli.** Linia o współrzędnych całkowitych w oknie leży dokładnie na krawędzi
czworokąta, a wybór kolumny albo wiersza zależałby od szumu zaokrągleń. ICD przesuwa czworokąt o
1/16 piksela wzdłuż krótszej osi: kolumna w prawo (jak swrast), wiersz w górę okna. Swrast
rozstrzyga wiersz zależnie od kierunku linii (reguła rombu), więc prostokąt z `GL_LINE_LOOP` na
współrzędnych całkowitych może mieć dolną krawędź o wiersz wyżej niż w swrast. Punkty o parzystym
rozmiarze rysujemy według specyfikacji (środek floor(x + 1/2)); swrast przesuwa je o wiersz.

Zostaje przez swrast: linie z wzorkiem i wygładzane, punkty z tłumieniem i sprite'y, szablon
dwustronny, operacje logiczne. Kod prymitywu linii układu (0x10 albo 0x40) i tablice mgły (tryby
0x1A, 0x1B) nie są potrzebne. COMBINE, ramka tekstury i palety: następna sekcja.

### GL_COMBINE, ramka tekstury, palety i licznik swrast (14.12.2026, `GLBENCH c`)

Trzy rzeczy, które ICD zgłaszał w `GL_EXTENSIONS`, a rysował programowo, idą teraz przez układ.
Kod własny, kodowanie rejestrów z `docs/08`.

- **`GL_ARB/EXT_texture_env_combine`** (`gl/hwtri.c`, `comb_chan`): REPLACE, MODULATE ze skalą
  1/2/4, ADD, ADD_SIGNED ze skalą 1/2, SUBTRACT oraz INTERPOLATE, gdy trzecim argumentem jest alfa
  (operacje BLEND*ALPHA układu; przy `ONE_MINUS_SRC_ALPHA` argumenty zamienione). Źródła TEXTURE,
  PRIMARY_COLOR, PREVIOUS, CONSTANT; operandy z dopełnieniem i alfą w kolorze. Stała
  (`GL_TEXTURE_ENV_COLOR`) idzie do 0x2D08, który układ ma jeden dla obu jednostek: dwie jednostki
  z różnymi stałymi rysuje swrast. Programowo zostają też DOT3, INTERPOLATE kolorem, skala przy
  REPLACE/ADD/SUBTRACT i źródła innych jednostek (crossbar).
- **`GL_CLAMP_TO_BORDER`**: kod obcięcia z bitem ramki (0x2D10 bity 15/14 dla jednostki 0, 0x2D38
  dla jednostki 1), kolor w 0x2D28 jak teksel formatu bazowego (np. tekstura RGB ma ramkę z alfą 1).
  Kolor jest jeden dla obu jednostek: różne kolory ramki rysuje swrast.
- **Tekstury z paletą** (`GL_EXT_paletted_texture`, `GL_EXT_shared_texture_palette`,
  `gl/hwtex.c`): przy ładowaniu do karty indeksy zamieniają się na kolory palety, format według
  palety (RGB i RGBA bez przezroczystości 565, alfa tylko 0 albo 1 → 1555, inna alfa 4444 albo
  8888 przy `tex32`, L8, A8L8). Po zmianie palety obiektu albo wspólnej tekstura ładuje się od nowa.
  Mesa 7.8.2 przy `glColorTableEXT(GL_TEXTURE_2D, …)` nie podawała sterownikowi obiektu tekstury
  (swrast czyta paletę wprost, więc tego nie widać); poprawia to łatka
  `gl/mesa-patches/0002-colortable-paleta-tekstury.patch`. `GL_EXT_paletted_texture` doszło do
  listy rozszerzeń (738 znaków).
- **Licznik rysowania programowego** (`log=1`): przy zamknięciu kontekstu log ma wiersze
  `hwtri: swrast: powody …, <przyczyna> (jednostka u: a b c): przebiegów, wierzchołków, ms`
  z czasem potoku tnl i swrast według powodu (np. tryb combine, adresowanie, mieszanie). Dla nowej
  gry od razu widać, co ją spowalnia. Bez `log=1` licznik nic nie kosztuje.

Wyniki na Tecrze (`tools/tecra/q3/glfx.sh NAZWA "ini" c`, wzorzec `tri=0`):

| Obraz | Zgodność ze swrast |
| --- | --- |
| GLB230: 10 kafelków combine (jedna i dwie jednostki) i 2 przez swrast | wszystkie kafelki w granicach zaokrąglenia 565 (≤ 16 poziomów) |
| GLB231: ramka, filtr liniowy i najbliższy, jedna i dwie jednostki | poza jednym pikselem przejścia tekstura–ramka przy filtrze liniowym (inna faza filtra, do 79 poziomów) w granicach zaokrąglenia |
| GLB232: palety RGBA z testem alfa, RGB, L, A, wspólna, zmiana palety po użyciu | w granicach zaokrąglenia 565 i 4444; przy filtrze najbliższym różnice na granicach tekseli (jak w innych obrazach z tym filtrem) |

Regresja: 9 obrazów `GLBENCH z` identycznych ze wzorcem; Quake 3 `demo001` 640×480 48,9 fps
w pełnym ekranie i 46,2 fps w oknie (było 49,0 i 46,3, w granicach rozrzutu), licznik nie pokazał
w grze żadnego rysowania przez swrast.

## Ryzyka

| Ryzyko | Co robimy |
| --- | --- |
| Niepełny opis silnika 3D | G1 zrobione dla stanów Quake 3 (`docs/08`); otwarte punkty sprawdzamy obrazami w G4, czego nie umiemy, robi Mesa programowo |
| ICD rysuje poza callbackami DirectDraw, równolegle z GDI | zbadane (G2): GDI i callbacki silnika działają pod Win16Mutex, ICD bierze tę samą blokadę na czas dostępu do układu; protokół `owner` z HAL-em działa (`hal/tridicd.h`) |
| ICD a pierścień list oryginału | bufory tylko przy pustym pierścieniu i poza bieżącym i następnym; przy ContextCreate HAL zabiera je ICD (maska 0) i najpierw czeka na listy ICD |
| Bufory list oryginału przy ponownym `DriverInit` | naprawione: bit 18 G+0x56 gaszony przed `DriverInit`, przydział AGP zachowany na całą sesję (G4) |
| CRT MinGW-w64 a Windows 98 | sprawdzać importy względem bibliotek z Tecry (`tools/pe9x.py`) |
| SSE na Windows 98 | Mesa sprawdza obsługę SSE przez system w czasie działania; kod kompilowany bez SSE, asembler SSE tylko po wykryciu; test niezamaskowanych wyjątków pominięty łatką (G0) |
| Koszt rdzenia Mesy na CPU | bramka G0; szybkie ścieżki w sterowniku |

## Quake 2 (19.12.2026)

**Instalacja.** Quake 2 Demo 3.14 (`q2-314-demo-x86.exe` z mirrora Yamagi, MD5
`4d1cd4618e80a38db59304132ea0856c` jak w dokumentacji Yamagi; `pak0.pak`
`27d77240466ec4f3253256832b54db8a`). Samorozpakowujący ZIP rozpakowany na Macu (`unzip`, bez
uruchamiania instalatora) do `work/games/q2x/`; na Tecrę w `C:\Q2DEMO` tylko `QUAKE2.EXE`,
`REF_GL.DLL`, `REF_SOFT.DLL` i `BASEQ2` (`PAK0.PAK`, `GAMEX86.DLL`, `PLAYERS`). Nagrane demo
`demos/q2demo1.dm2` jest w `pak0.pak`.

**Pomiar.** `tools/tecra/q2/q2run.sh NAZWA [cvar wartość ...]`: `timedemo` w oknie 640×480 przez
renderer OpenGL. Komendy po `map` Quake 2 odkłada do wejścia klienta do gry, którego przy demie
nie ma, więc gra po demie zostaje w konsoli. Uruchamia ją `LOGWAIT.EXE`
(`tools/tecra/bench/logwait.c`): czyta `QCONSOLE.LOG` (`logfile 2`) i po wyniku wpisuje do okna
gry `quit` jako komunikaty klawiszy; zabija proces dopiero, gdy gra nie wyjdzie (kod 4).
Quake 2 zapisuje cvary w `config.cfg`, więc skrypt zawsze ustawia `gl_ext_multitexture 1`.

**Punkty (cząstki).** Quake 2 rysuje cząstki jako punkty z `GL_EXT_point_parameters`
(rozmiar 40, min 2, max 40, tłumienie 0,01 + 0,01 d²) i `GL_POINT_SMOOTH`. ICD wysyłał takie
punkty do swrast (`hwpoints` wykluczało wygładzanie i tłumienie), a `to_sw` podawał stały
rozmiar zamiast rozmiaru wierzchołka: każda cząstka była kołem 40 px rysowanym programowo
(1,2 fps, 65 247 punktów przez swrast). Teraz rozmiar jak `get_size` w swrast (rozmiar
wierzchołka z etapu tnl, granice użytkownika i implementacji), punkt bez wygładzania jako
kwadrat, wygładzony jako koło: wielokąt wewnętrzny (promień r − 0,707) z alfą wierzchołka
i pierścień do r + 0,707 z alfą 0 (pokrycie mnoży alfę jak w `smooth_point` swrast), 12–24
boków obróconych o pół kroku, promień między wielokątem wpisanym a opisanym. Przy małym
promieniu wewnętrznym wachlarz ze środka. GLBENCH 227 (`x`): duże koła, kwadraty z tłumieniem
i brzegi z mieszaniem prawie jak swrast; najmniejsze punkty (1–3 px) mają trochę inny kształt.
Sprite'y punktowe (`PointSprite`) dalej przez swrast.

**Tekstury zmieniane w trakcie klatki** (docs/15, zadanie 01). Z multiteksturą Quake 2 przy
światłach dynamicznych zmienia mapę świateł (`glTexSubImage2D`, np. 16×16 w 128×128)
przed każdą oświetloną powierzchnią. ICD ładował wtedy cały poziom i przedtem czekał na koniec
pracy układu: 20 685 załadowań (638 MB) w demie, `texload` 6,9 ms na klatkę, 14 synchronizacji
i ponad 100 uruchomień list na klatkę.
- `hwtex.c` pamięta sumę zmienionych prostokątów poziomu (`part`, `rect`) i ładuje tylko ją
  (metadane `sqclip`/`alphaclip` liczone dalej z całego poziomu w RAM): 5,4 MB zamiast 638 MB.
- Gdy tekstura może być w użyciu (`texstage=1`), teksele idą do bufora pośredniego w karcie
  (512×256 w 16 bpp, wiersze przydzielane po kolei, wolne po skończeniu listy z kopią), a do
  listy trafia kopia 2D do tekstury (`tgl_list_copy2d`), więc zmiana następuje w kolejności
  z rysowaniem. Format piksela podaje sama komenda 2D, więc działa to także przy pulpicie 32 bpp
  (sprawdzone 23.12.2026, wcześniej ICD ograniczał to do 16 bpp); teksele 8 i 32
  bit jako połówki albo pary pikseli 16 bit. GLBENCH 228 (zmiany prostokątów między
  rysowaniami w klatce, 565, 4444, dwie jednostki): ten sam obraz co przy synchronizacji,
  różnice wobec swrast tylko z zaokrąglenia 16 bit. Starych tekseli tu nie widać, bo każdy czworokąt
  czyta całą teksturę (8 KB) i wypycha poprzednią treść z pamięci podręcznej (ok. 4 KB, [40](40-potoki-i-szyna.md)).
  Przy małym prostokącie zostaje w niej stara treść: sekcja „Podmiany tekstur w trakcie klatki: `sync2d`”.

**Rozszerzenia z logu gry.** `GL_SGIS_multitexture` (Quake 2 3.14 nie zna ARB): wrappery
`glSelectTextureSGIS`, `glSelectTextureCoordSetSGIS`, `glMTexCoord2fSGIS` (też
`glMultiTexCoord2fSGIS` i wersje `fv`) na funkcje ARB, jednostki jak w grach id
(0x835E, 0x835F). Nazwy SGIS ICD sprawdza przed Mesą, bo `_glapi_get_proc_address` zwraca dla
nieznanej nazwy pusty wpis zamiast NULL (pierwsza wersja wywaliła grę). Z SGIS Quake 2 wymienia
mapę świateł przy każdej powierzchni (410 przeliczeń stanu na klatkę zamiast 80, ok. 5,4 µs
każde) i jest wolniejszy niż w dwóch przejściach, więc nazwa w `GL_EXTENSIONS` tylko przy
`sgis=1`. `WGL_EXT_swap_control` (Quake 2 i Quake 3 pytają o `wglSwapIntervalEXT`) do zrobienia;
`WGL_EXT_gamma_control` i `WGL_3DFX_gamma_control` zbędne (Quake 3: „GAMMA: hardware” przez
`SetDeviceGammaRamp`, Quake 2 przelicza tekstury). `GL_S3_s3tc` (Quake 3, kompresja przy
wgrywaniu) wymaga kompresora DXT w ICD i zmienia obraz: osobna decyzja.

| `q2demo1.dm2`, okno 640×480 | fps |
| --- | ---: |
| przed (punkty przez swrast) | 1,2 |
| punkty przez układ | 48,9 |
| z tym oraz fragmentami tekstur i kopią w liście, dwa przejścia (domyślnie) | 51,3 |
| `sgis=1`: tylko punkty | 28,1 |
| `sgis=1`: fragmenty tekstur | 39,1 |
| `sgis=1`: fragmenty i kopia w liście | 42,4 (`listkb=4`: 45,9) |

## Half-Life: Uplink (19.12.2026)

**Instalacja.** `hluplink.exe` z archive.org (dwie niezależne kopie, `hluplink` i
`Half-lifeUplink`, ten sam MD5 `498afa6af130a64ff5966774654b0f18`, 50 872 079 B). To instalator
Wise: pliki są kolejnymi strumieniami deflate, każdy z CRC32 (po niektórych jeden bajt
wypełnienia). Rozpakowany na Macu własnym skryptem w Pythonie (bez uruchamiania instalatora), nazwy
plików ze skryptu instalatora w tej samej kolejności; wszystkie 83 pliki z poprawnym CRC, w
`work/games/hlx/`. Na Tecrze w `C:\HLDEMO` bez `unwise.exe`; `pak0.pak` (79 MB) w dwóch częściach
złączonych `copy /b` (agent przyjmuje do 64 MB). W `pak0.pak` nie ma nagranych dem (mapy
`hldemo1`–`hldemo3` i szkolenie `t0a0*`), więc do `timedemo` demo trzeba nagrać w grze
(`record NAZWA` … `stop`, plik `valve\NAZWA.dem`).

**Wybór OpenGL.** Opcja `-gl` w tej wersji nie istnieje; silnik i tryb gra bierze z rejestru
`HKCU\Software\Valve\HLDemo\Settings`: `EngineType` 1 = programowy, 2 = OpenGL (`hw.dll`,
`opengl32.dll`), `EngineMode` to numer trybu (0 = 320×240, 3 = 640×480; `EngineModeW/H` nie
decydują). `tools/tecra/hl/hlgl.reg` ustawia OpenGL 640×480×16 w pełnym ekranie, `hlrun.sh` wgrywa
go przed każdym przebiegiem. Gra pyta tylko o `glColorTableEXT` i `glBindTextureEXT` (bez
multitekstury), oba ICD ma.

**Skróty na pulpicie** (`MKLINK.EXE`, `IShellLink`): Quake 2 (OpenGL, pełny ekran 640×480),
Quake 3 Arena Demo, Half-Life Uplink, Opposing Force Demo (`-game gearbox -opengl -width 640 -height 480 -full`).

## Half-Life: Opposing Force Demo z `timedemo blast` (19.12.2026)

**Źródło.** Do Uplink nie ma w sieci gotowego dema do pomiarów. Paczka „Opposing Force with BLAST”
z archive.org (`opposing-force-with-blast`, `Opposing Force with BLAST.rar`, 79 532 154 B, MD5
`45de1506627ed0919ea8b28bf0750df3` zgodne z archive.org; jedna kopia, wrzucona przez osobę
prywatną) to zainstalowane demo Opposing Force z dodanymi `gearbox\blast.dem` (3,2 MB, 4843
klatki) i `blast2.dem`. Autor podaje 49 fps na Pentium II 450 z Voodoo2 w 800×600. Archiwum
rozpakowane 7-Zipem na Tecrze bez folderu `goodies` (instalatory i sterowniki innych kart, w tym
własne `opengl32.dll`); gra w `C:\OFDEMO` nie ma `opengl32.dll`. Plik startowy w paczce nazywał się
`ofdemo -dev -console.exe`, przemianowany na `OFDEMO.EXE`.

**Start.** `OFDEMO.EXE` to program startowy z oknem menu (MFC); silnik rusza po przycisku, a
polecenia z linii (`+timedemo`) wykonuje dopiero wtedy. `LOGWAIT.EXE -click Console` naciska
przycisk „Console” (`BM_CLICK` na oknie potomnym o tym napisie). Opcje silnika: `-game gearbox
-opengl -width 640 -height 480 -full -condebug` (ta wersja ma je w linii poleceń, w odróżnieniu
od Uplink). Start dema otwiera konsolę na pół ekranu, więc `+toggleconsole` idzie po `+timedemo`.
Skrypt `tools/tecra/of/ofrun.sh NAZWA [DEMO [polecenia]]`. `timedemo` pokazuje każdą klatkę
nagrania, więc przy niskim fps akcja wygląda na zwolnioną.

**Tekstury z paletą.** Silnik ma `GL_EXT_paletted_texture` i `GL_EXT_shared_texture_palette` i przed
każdą teksturą ustawia paletę wspólną na jej własną (122 308 zmian w demie). ICD rozpoznawał paletę
po liczniku zmian, więc każda zmiana przeładowywała całą teksturę: 209 649 wgrań poziomów (1,9 GB),
`texload` 6,3 ms i `update` 11,7 ms na klatkę. Teraz `hwtex.c` pamięta skrót zawartości palety
(FNV-1a z formatem i rozmiarem) i przeładowuje teksturę tylko wtedy, gdy zawartość różni się od
tej, z którą ją wgrano (licznik w logu: „zmian palet …, przeładowań …”). GLBENCH `c` (230–232) bez
różnic obrazu; test zmiany zawartości palety dalej przeładowuje.

| `blast`, 640×480×16, pełny ekran | fps | `update` ms/klatkę | `texload` ms/klatkę |
| --- | ---: | ---: | ---: |
| przed, konsola na pół ekranu | 20,4 | 11,7 | 6,3 |
| `gl_palette_tex 0` (gra bez palet), konsola | 25,2 | 5,4 | 0,2 |
| skrót palety, bez konsoli | 34,0 | 3,5 | 0,2 |

## Podmiany tekstur w trakcie klatki: `sync2d` (24.12.2026)

Kopie tekstur w liście (`texstage=1`) i wypełnienia (Clear) trafiają w OpenGL na te same słabe punkty układu co w Glide
([43](43-plan-glide.md), „Zawieszenia układu i ich przyczyna”), a do tego ICD miał jeden własny błąd. Opcja `sync2d=1`
w `TRIDGL.INI` (zakładka „3D Driver”, „Safe texture copies”) usuwa wszystkie trzy przyczyny. Jest włączona domyślnie.

| | Co się dzieje bez opcji | Co robi `sync2d=1` |
| --- | --- | --- |
| A | Pierwszy trójkąt po operacji 2D czeka na silnik 2D, ale zapisy rejestrów za nim już nie. Pojedynczy trójkąt rysuje się więc ze stanem następnych, a przy zmianie liczby jednostek tekstur układ potrafi stanąć | zaraz za stanem następnego trójkąta idzie trójkąt poza ekranem i to on dostaje cudzy stan |
| B | Operacja 2D prosto za trójkątem potrafi zatrzymać układ, gdy procesor pisze do pamięci karty | drugi taki trójkąt przed grupą operacji, w stanie ostatniego |
| C | Kopia do tekstury nie czyści pamięci podręcznej tekstur układu. Gdy następny trójkąt ma te same rejestry tekstury, ICD ich nie wysyła i układ czyta starą treść | po każdej kopii blok rejestrów tekstury idzie do listy jeszcze raz, także z tymi samymi wartościami |

A i B to zachowanie układu, C to błąd ICD, który z wyłączoną opcją nadal występuje. Dopóki układ nie stanie, w logu ich
nie widać, dlatego przy `log=1` wiersz `hwtri: sync2d=…` liczy miejsca, w których A i C mogły się zdarzyć.

### Dowód: `GLTEXCP`

`tools/tecra/bench/gltexcp.c` używa tylko zwykłych wywołań OpenGL. Tecra, wersja z 24.12.2026, okno 640×480×16, a w wierszu
32 bpp pełny ekran z Z24S8:

| Próba | `sync2d=0` | `sync2d=1` |
| --- | ---: | ---: |
| A: jeden trójkąt zaraz po K = 1…6 kopiach, po 1200 na K (`img=1 heavy=128`) | 1001, 826, 667, 679, 467, 241 złych | 0 z 7200 |
| C: ta sama tekstura zmieniana przed każdym trójkątem (`same=2`) | 6304 złe z 19 200 | 0 z 19 200 |
| C, gdy zmienia się też tekstura drugiej jednostki | 0 z 9600 | 0 z 9600 |
| A w 32 bpp, tekstury w pamięci karty (`full=1 bpp=32 zb=24`, `agptex=0`) | 1012, 826, 739, 617, 497, 533 złych | 0 z 7200 |
| losowe podmiany jak w grze, 45 s (`play=45 seed=11`) | 23 zawieszenia na 92 tys. podmian | 0 na 137 tys. |

- **Sterownik sprzed zmian** zachowuje się tak samo jak nowy z `sync2d=0`: w ostatniej próbie 11 zawieszeń na 116 tys.
  podmian.
- **A:** wystarcza jedna kopia, gdy układ ma jeszcze zaległą pracę (tu prostokąt 128×128).
- **C jest w pełni powtarzalne:** licznik w logu pokazał 6304 podmiany bez zapisu rejestrów i dokładnie tyle było złych
  trójkątów. Przy trójkątach o boku 158 px to 11 z każdych 12.
- **Każda część z osobna:** sam trójkąt za operacjami usuwa złe trójkąty (A), sam trójkąt przed nimi nie. Zawieszenia w tej
  próbie usuwa każdy z nich; oba zostają, bo B zostało zmierzone osobno przy Glide.

### Gry

640×480×16, w nawiasach liczba klatek. Miejsca A i C według licznika w logu, z przebiegów z opcją.

| Gra | A | C | fps bez opcji → z opcją |
| --- | ---: | ---: | ---: |
| Quake 2, domyślnie (633) | 5 | 0 | 52,9 → 53,0 |
| Quake 2 z multiteksturą, `sgis=1` (633) | 518 | 5137 | 43,6 → 43,4 |
| Opposing Force, `blast2` (1925) | 8 | 183 | 30,8 → 30,6 |
| Quake 3, `demo001` (1346) | 1 | 0 | 57,4 → 57,5 |
| Serious Sam, intro i dema (4544) | 179 | 0 | 47,0 → 48,1 |

- **Quake 2 z `sgis=1` bez opcji stanął** w jednym z trzech przebiegów, w tym samym stanie rejestrów co `GLTEXCP`
  (0x2120 = 4, 0x2370 = 0x100, 0x2800 = 0x9D400A00). Z opcją przeszedł 14 razy na 14.
- **Obraz też był zły:** ciemne łaty na podłodze i suficie przy strzałach (C) i pojedynczy trójkąt słupa z teksturą kraty (A).
  Z opcją całe demo zgadza się z `texstage=0`: różnią się najwyżej 2 z 1024 próbek na klatkę, a bez części C różniło się
  do 82.
- **Opposing Force:** od 183 do 326 miejsc C na całe demo, więc stara treść tekstury mogła się tam pojawić w zwykłych
  ustawieniach. Czy było to widać, nie wiadomo: demo nie odtwarza się co do klatki, a przebiegi bez opcji, z opcją i z
  `texstage=0` różnią się między sobą tak samo (ok. 350 z 1600 klatek). Kolejne przebiegi mają od 29,7 do 32,0 fps.
- **Pełny ekran:** Quake 3 640×480 z opcją ma 62,0 fps w 16 bpp i 45,8 w 32 bpp, przed nią 61,7 i 46,0
  ([42](42-opengl-32bpp.md)).
- `GLBENCH` (46 obrazów): opcja włączona i wyłączona dają to samo co poprzednia wersja, poza kilkudziesięcioma pikselami w
  czterech obrazach, które różnią się tak samo między dwoma przebiegami jednej wersji.

### Skąd się wzięły zawieszenia

Zawieszeń ma nie być wcale. Pojawiły się z naszego powodu: od 19.12.2026 (`texstage=1`) ICD wstawia kopie tekstur między
trójkąty jednej listy, a wcześniej przy takiej podmianie czekał, aż układ skończy. Układ sam nie pilnuje kolejności 2D i 3D
w liście, a `sync2d=1` ją zapewnia.

O tym, czy zła kolejność tylko psuje trójkąt, czy zatrzymuje układ, decyduje stan następnego trójkąta. Zmierzone na Tecrze z
`sync2d=0`, po 86 400 trójkątów (`GLTEXCP img`, `two=0/1/2`):

| Następny trójkąt ma | Złe trójkąty | Zawieszenia |
| --- | ---: | ---: |
| tyle samo tekstur | 45 571 | 0 |
| mniej tekstur | 122 | 0 |
| więcej tekstur | 56 996 | 18 |

Wstrzymany trójkąt dostaje wtedy włączoną drugą jednostkę, choć jego wierzchołki nie mają dla niej współrzędnych, i układ czeka
na nie bez końca. Stąd wrażenie, że sterownik się nie zawieszał: gra musi podmieniać tekstury w trakcie klatki i przełączać
się między jedną teksturą a dwiema.

Postój ma dwa obrazy w rejestrach:

| | 0x2120 | 0x2800 | Kiedy |
| --- | --- | --- | --- |
| A | 0x04, rzadko 0x84 (za 3D czeka już następna operacja 2D) | stoi w miejscu | stoi 3D, jak wyżej; wszystkie zawieszenia w OpenGL poza jednym |
| B | 0xA4 (silnik 2D zajęty, następna operacja w kolejce) | bity 0, 1 i 17 migoczą, reszta stoi | stoi silnik 2D na operacji prosto za trójkątem. W OpenGL zdarzyło się raz, a w osobnej próbie bez trójkąta przed operacjami ani razu na 587 tys. podmian |

**Z ustawieniami domyślnymi zawieszeń nie ma:**

- **Próby, które bez poprawki zawieszają układ** ok. 2 razy na sekundę: 0 zawieszeń na 2,6 mln podmian tekstur (okno i
  pełny ekran, 16 i 32 bpp, z rysowaniem przez GDI w tle), a scena kontrolna po nich jest bez zmian.
- **Kontrola wszystkich list.** `make LISTCHECK=1` buduje ICD, który przed wysłaniem czyta każdą listę słowo po słowie i liczy
  złamania zasad A, B i C (`gl/lcheck.h`, wynik w logu w wierszu `listcheck:`). Dzięki temu widać też złą kolejność, która
  akurat niczego nie zepsuła. To wersja tylko do prób, bo gry zwalnia.

| Próba | Listy | Operacje 2D | Złamane zasady A / B / C |
| --- | ---: | ---: | ---: |
| `GLTEXCP play=10`, `sync2d=0` | 7049 | 36 198 | 1028 / 7687 / 59, w tym 443 z drugą jednostką; 19 zawieszeń |
| `GLTEXCP play=10`, `sync2d=1` | 22 314 | 106 524 | 0 / 0 / 0 |
| `GLTEXCP img two=2`, `sync2d=1` | 42 050 | 605 163 | 0 / 0 / 0 |
| Quake 2, domyślnie i z `sgis=1` | 81 600 | 64 959 | 0 / 0 / 0 |
| Quake 3, 16 i 32 bpp | 5034 | 37 080 | 0 / 0 / 0 |
| Opposing Force, `blast2` | 294 170 | 8478 | 0 / 0 / 0 |
| Serious Sam, intro i dema | 160 069 | 44 088 | 0 / 0 / 0 |
| `GLBENCH`, 46 obrazów | 16 490 | 4572 | 0 / 0 / 0 |

Na granicy dwóch list nic nie grozi: ICD uruchamia następną dopiero, gdy układ jest całkiem bezczynny.

### Próby grożące zawieszeniem

Przebieg z `sync2d=0`, w którym gra często podmienia tekstury, nadal puszczamy pod strażnikiem `GPUWD.EXE`
([05](05-testy-na-tecrze.md), „Zawieszenia”), z limitem 8000 ms, żeby pierwszy zadziałał reset w ICD.

## Reset układu po zawieszeniu: `hangreset` (24.12.2026)

Zatrzymany układ blokuje cały Windows: GDI czeka na niego bez limitu i trzyma przy tym Win16Mutex. ICD rozpoznaje więc
postój i sam resetuje silnik (`gl/hang.c`, `hangreset=1`, domyślnie włączone). To zabezpieczenie na nieznane przyczyny; znane
usuwa `sync2d`.

**Kto pilnuje.** Wątek, który czeka na listę, sprawdza układ po swoim limicie. Gdy sam stoi w GDI, robi to osobny wątek, co
100 ms. Nie bierze Win16Mutex i przed resetem nie dotyka plików.

**Postój a długa praca.** Długa lista nie jest błędem, więc sam czas nic nie znaczy. Układ stoi, gdy przez 100 ms ciągłego
odczytu ani razu nie był wolny, a `0x2800 & 0xC1FD77FC` i 0x2120 zmieniły się mniej niż 4 razy:

| Układ | Zmian w 100 ms |
| --- | ---: |
| rysuje trójkąty | ok. 53 000 |
| same wypełnienia 2D (najmniej ze zmierzonych) | 196 |
| stoi, postój A albo B | 0 |

- Pominięte są bity 0, 1 i 17, bo przy postoju B migoczą. Pierwsza wersja patrzyła na wszystkie i zauważyła taki postój dopiero po
  17 s.
- Odczyt musi iść bez przerw. Przy wypełnieniach 0x2800 zmienia się tylko na kilka µs na końcu każdej operacji, więc próbki co
  1 ms ich nie widzą, a druga wersja przez to przerwała zdrową listę.
- Przy zmianie trybu ekranu rejestry przez ok. 0,2 s pokazują same jedynki. To nie postój.
- Lista, która trwa ponad 10 s, uchodzi za postój bez względu na rejestry.

**Reset.** Kolejność jak w Glide ([43](43-plan-glide.md)): zapis rejestrów i listy do pamięci, reset, 2 ms przerwy, drugi
reset. Lista, na której układ stanął, przepada, więc tekstury z kopiami w niej ładują się od nowa, a następny Clear Z jest
prawdziwy. Po trzech resetach bez skutku z rzędu ICD przestaje próbować.

**Ślad.** Każdy reset dopisuje wiersz do `C:\TRIDTEST\GLHANG.TXT`, także bez logu: data, program, klatka, lista, rejestry i wynik.
Pierwszy w programie zapisuje też listę do `GLHANG.BIN`, którą czyta `glide/tests/hangdec.py`. Jeśli taki plik pojawi się przy
ustawieniach domyślnych, jest to błąd do wyjaśnienia.

**Sprawdzone na Tecrze** (postoje wywołane celowo przez `sync2d=0`):

- **Reset:** 505 na 505 postojów, każdy udany za pierwszym razem, z tego 109 w wersji końcowej. W 16 z nich cały Windows
  stał w GDI. Scena po próbach jest bez zmian.
- **Zdrowe długie listy:** 11 rodzajów pracy, w tym listy po 2–4 s: 0 resetów i żadnej zgubionej.
- **Prawdziwa gra:** Quake 2 z `sgis=1;sync2d=0` stanął w dwóch z czterech przebiegów. Za każdym razem ICD podniósł układ i demo
  przeszło do końca, a `GPUWD.EXE` nie miał nic do zrobienia. Wcześniej tego dnia takie zawieszenie wymagało przycisku zasilania.
- **Koniec programu w trakcie postoju:** układ zresetowany, Windows działa dalej.
- **Pełnoekranowy DOS** przez 8 s w trakcie rysowania, w oknie i na pełnym ekranie: żadnego resetu, rysowanie wraca samo.
- **Gry** z ustawieniami domyślnymi: ani jednego resetu, szybkość bez zmian (Quake 2 52,9 fps, z `sgis=1` 44,0;
  Quake 3 62,3 na pełnym ekranie, 57,3 w oknie i 45,8 w 32 bpp; Opposing Force 30,6; Serious Sam 51,6 wobec 51,1 w v0.1.14).
- **`GLBENCH`** (46 obrazów): tak samo jak v0.1.14, poza kilkudziesięcioma pikselami w czterech obrazach, które różnią się też
  między dwoma przebiegami jednej wersji. Do takich porównań trzeba `lazyfinish=0` i `flip=0`: inaczej zrzut ekranu bywa
  zrobiony, zanim klatka się na nim pojawi.

**Czego nie obejmuje:** program zabity w trakcie postoju (Ctrl+Alt+Del) albo zakończony z innego wątku niż rysujący. Windows
kończy wtedy najpierw wątek, który pilnuje układu.

**Przy okazji naprawione**, oba błędy są też w v0.1.14 i oba pokazywały okno „nieprawidłowa strona w TRIDGL.DLL”:

- **Koniec programu bez zamknięcia OpenGL.** Windows woła wtedy ICD jeszcze raz, już po zwolnieniu jego pamięci.
- **Program DOS-owy uruchomiony w trakcie gry, która podmienia tekstury.** Windows zabiera wtedy układ (już na ok. 20 ms przy
  otwarciu okna DOS), a listy ICD przepadają. Numer listy się nie zmieniał, więc zapisy bufora pośredniego (`stage_rows` w
  `gl/hwtex.c`) nigdy się nie zwalniały i po 64 podmianach psuły sąsiednią pamięć. Błąd od 19.12.2026 (`texstage=1`). W próbie
  v0.1.14 wywracała się za każdym razem (2 na 2), poprawiona wersja przeszła 6 na 6.
