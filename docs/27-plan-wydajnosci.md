# Plan prac wydajnościowych na podstawie listy priorytetów (19.12.2026)

Plan wykonawczy dla [15 — wspólna lista priorytetów](15-priorytety-wydajnosci.md).
Kolejność wynika z celu projektu ([10](10-przekazanie.md)): Quake 3 w 16 bpp
(640×480 i 1024×768), solidność jak w kartach klasy TNT2, potem inne programy.
Sekcja 1 zawiera weryfikację dokumentu 15 i jego źródeł (13, 14, 16) na kodzie
i danych. Bez nowych pomiarów na Tecrze. Na hoście uruchomiono tylko testy
z `tools/tecra/tests/` (texlayout, alphaclip, clipplane, front, overdraw: wszystkie kod 0).

## 1. Weryfikacja dokumentu 15

### Zgodne z kodem (pewne)

| Twierdzenie z 13/15 | Miejsce w kodzie |
|---|---|
| ICD bierze wolne bufory list z maski HAL-a, ale nie zajmuje ich we wspólnym bloku. Dwa procesy ICD mogą wybrać te same | `gl/hw.c:374–392` (`tgl_list_open`), `hal/newhal.c:331` |
| Pokolenie list jest sprawdzane dopiero przy uruchomieniu, po zapisie do AGP | `gl/hw.c:524` |
| `list_speed` pisze 64 KiB do drugiego odcinka, a minimalny odcinek to 4096 DWORD (16 KiB) | `gl/hw.c:321`, `gl/hw.c:396` |
| `present_list` po błędzie przy dalszym prostokącie zwraca sukces z brakującą częścią okna | `gl/surf.c`, pętla w `present_list` (`return i == 0 ? 0 : 1`) |
| Lock w trybie `new` czeka bez rozróżnienia DONOTWAIT, `new_quiesce` gubi błąd `eng_drain`, `new_yield_icd` po przekroczeniu czasu i tak oddaje silnik HAL-owi | `hal/newhal.c:639`, `:238`, `:368` |
| Sprzętowy cel tylko RGB565 | `gl/hwtri.c:234` (`eval_buffers`) |
| `0xFFFFFFFF` oznacza jednocześnie biel i brak stałej koloru tekstury | `gl/hwtri.c:772–776` (`eval_tex`) |
| Łańcuch mipmap obcinany do 10 gniazd bez sprawdzenia osiągalności poziomów | `gl/hwtri.c:84` (`NSLOT`), `:665` (`build_tex_block`) |
| `glTexSubImage2D` oznacza cały poziom, `pb_copy` porównuje i zamienia R/B piksel po pikselu | `gl/hwtex.c:789`, `:740` |
| ICD używa globalnej `_tnl_render_tab_elts` | `gl/hwtri.c:1790`, `gl/swctx.c:647` |
| `lazyfinish`: Flush i Finish tylko uruchamiają listę w bezczynny układ | `gl/hwtri.c:2160–2190` |

Liczby w tabelach 15 zgadzają się ze źródłami: 3327 → 1663 µs (N1), 9,7 → 6,7 ms (E1),
7416 = 3604 + 3812 trójkątów EQUAL, 479 trójkątów = 83,69% pola, 35 z 43 klatek,
36,70 → 35,86 ms (frontsort), brak 13,45 ms i 6,91 ms do 35 fps (14 §1, 09).

### Korekty

1. **P0, „poprawność formatów”.** Problem nie dotyczy białej *ramki*, tylko stałej koloru
   tekstury (`GL_TEXTURE_ENV_COLOR`, rejestr 0x2D08). Kolor ramki ma osobną flagę `bord`
   i jest sprawdzany poprawnie. Przykład błędu: jednostka 0 ma białą stałą, jednostka 1
   inną. Wtedy `h->tfactor` przejmuje stałą jednostki 1 i jednostka 0 dostaje złą wartość
   (pewne z kodu, niezaobserwowane w grze).
2. **23 (pobieranie geometrii przez GPU) jest zamknięte do czasu nowego śladu.** Dokumenty
   [24](24-tnl-pomiary-9910.md)–[26](26-tnl-wybor-wierzcholka.md) powstały po 15. W badanym
   stanie silnika 9910 czyta pakiety 7FDx jako dane wierzchołka. Oryginalny HAL 6046
   z `VertexBufEnable` dał uszkodzony obraz (83,6% pikseli). Nie stosować 7FDx w ICD.
3. **15 i 19 (tekstury w AGP) nie dotyczą Quake 3.** Szczyt to 6580 KiB tekstur bez
   wyrzuceń, a [10](10-przekazanie.md) wymienia tekstury w AGP wśród prób bez zysku.
   Zostają tylko dla programów przekraczających 16 MiB.
4. **11 i 16 nakładają się na próby już odrzucone** („selektywne aktualizacje stanu”
   i „wcześniejsze uruchamianie list” w 10). Wracać do nich tylko z nowym argumentem.
   11 oszczędza CPU (historycznie ok. 0,84 ms na klatkę), więc w 1024×768 przy granicy
   układu tego nie zobaczymy. 16 ma sens tylko w profilu ze zgodnym Finish, gdzie układ
   stoi po SwapBuffers (ok. 5,5 ms na klatkę w 640×480, 09).
5. **08 i część 06 już istnieją jako opcje.** `frontsort=1` to 08, `alphaclip=1` to wariant
   06 z nowymi wierzchołkami. Brakuje kontroli obrazu i, dla 06, wersji bez zmiany
   wierzchołków. Nie trzeba ich pisać od zera.
6. **Pomiary odniesienia mają zanieczyszczony INI.** Na Tecrze w `TRIDGL.INI` jest
   `zalways=1` (10, seria `goal35`). Ta opcja diagnostyczna zamienia wyłączony test Z na
   ALWAYS bez zapisu (`gl/hwtri.c:844`) i nie ma jej opisu w `docs/07`. Nie wiadomo,
   które wyniki z 09 i 14 ją miały.
7. **Domyślna ścieżka zmieniła się bez sprawdzenia na sprzęcie.** Według 09 („Dalsze zmiany
   lokalne po q35-aclip”) nowe obcinanie wielokątów dotyczy też domyślnego `sqclip=1`.
   Testy hosta przechodzą, na Tecrze nie było kontroli obrazu ani czasu. Te zmiany nie
   są też w żadnym commicie.
8. Drobne: 10 wymienia trzy wpisy `git stash`. Są dwa, `stash@{0}` DXT1 i `stash@{1}`
   cacheattrs/kickdraw. Stary Flip przeniesiono do kodu jako `flip=1`.

### Co wnoszą dokumenty 16–26

16 jest już w 15 jako zadanie 26. Dokumenty 17–26 (T&L, XP2, XP4, 7FDx) nie zmieniają
planu dla Quake 3. HAL-e 9910 nie wystawiają sprzętowego T&L. Próby 7FDx na Tecrze
dały tylko echo listy. Przy granicy wypełniania w 1024×768 T&L i tak by nie pomogło (10).
Jedna wskazówka dla ICD z 26: jeden krok float32 w Y wierzchołka na poziomej krawędzi
zmienia cały wiersz pikseli. Ważne przy 06 i 13: porównywać obrazy bit w bit, nie z tolerancją.

## 2. Zasady wspólne dla wszystkich etapów

- **Profil docelowy Z (decyzja użytkownika z 19.12.2026).** Z (zgodny): `flip=1`,
  `lazyfinish=0`, glFinish czeka na koniec pracy układu. Cel 35 fps, decyzje o domyślnym
  włączeniu i poprawność oceniamy w Z. E (`flip=1`, `lazyfinish=1`) mierzymy pomocniczo,
  bo pokazuje granicę układu bez przerwy po glFinish.
- **Bramka przed kodem.** Każdy etap zaczyna się od taniego pomiaru, który może go
  zamknąć. Bez spełnienia warunku bramki nie implementujemy.
- **Warunek domyślnego włączenia.** `glbz.sh` 9/9, `gldl.sh` bez różnic, porównanie próbek
  klatek gry (siatka jak w `q35-grid`, 09) bez różnic względem wersji bez zmiany. Brak
  regresji w 640×480, czasy Quake 3 w obu profilach. Opcje zmieniające obraz tylko w
  `TRIDGL.INI`, domyślnie wyłączone (10).
- **Metryki** (kryterium z 15): średnia, p50, p95, p99, odstępy ≥40 ms, grupa 68 wolnych
  odstępów, odstępy 937–942 i 151 scen od 2 Mpix mieszania (14 §1). CPU osobno od
  czekania na układ. Nie sumować zysków z tych samych pikseli ani tego samego czekania.
- Bez ditheringu, bez zmian zegarów, pytać przed commitem i przed uruchomieniem na Tecrze (10).

## 3. Etapy

### W0. Porządek i punkt odniesienia

1. Commit zaległej pracy po zgodzie użytkownika, w osobnych commitach: dokumenty 12–27,
   narzędzia T&L (`geoprobe.c`, `tlprobe.c`, `tnlcaps.c`, `vbtrace.*`, `vbhal.py`,
   `tnlcompare.py`, `tecra_vbios.py`), zmiany ICD (`gl/`, testy w `tools/tecra/tests/`).
2. Na Tecrze sprawdzić i przywrócić czysty INI (`glini.sh` bez argumentu). Opisać `zalways`
   w `docs/07` jako opcję diagnostyczną albo ją usunąć.
3. Sprawdzić bieżący ICD na Tecrze: `glbz.sh`, `gldl.sh` (światła, `sqclip`), siatka
   próbek względem ICD z `goal35-exit`.
4. Tabela odniesienia: 640×480 pełny ekran, 640×480 okno, 1024×768 pełny ekran, w obu
   profilach, po dwa przebiegi. Zapisać definicję grup 68, 937–942 i 151 w skrypcie
   (`tools/tecra/q3/impact.py` albo `frametimes.py`), żeby kolejne porównania liczyły to samo.

Kryterium: dwa przebiegi w każdej konfiguracji różnią się najwyżej o 0,2 fps.

### W1. P0: bezpieczeństwo przed dalszym buforowaniem

To zadania z 15 P0 i 13 §2, §6. Same mogą nie dać fps. W2–W4 dokładają buforowanie
i odroczoną pracę, więc obecne luki stałyby się groźniejsze.

1. **Własność list.** Jeden autor list na urządzenie. ICD zajmuje bufory we wspólnym bloku
   (`hal/tridicd.h`) pod Win16Mutex i zwalnia je przy zamknięciu. Drugi proces ICD dostaje
   odmowę i używa dotychczasowej drogi zapasowej. Przy tworzeniu kontekstu D3D HAL nie
   odbiera bufora w trakcie zapisu: ustawia żądanie zwrotu i czeka z limitem, aż autor
   skończy zapis. Poprawić `list_speed`, żeby pisał najwyżej długość odcinka.
2. **HAL i limity czasu.** Lock z DONOTWAIT przy zajętej powierzchni zwraca
   `DDERR_WASSTILLDRAWING`. Błąd `eng_drain` w `new_quiesce` przechodzi do wywołującego.
   Po przekroczeniu czasu w `new_yield_icd` nie zmieniamy po cichu właściciela, tylko
   wstrzymujemy kolejne zapisy i odzyskujemy znany stan. Tak samo `impl_blt` po błędzie `eng_ready`.
3. **Prezentacja.** `present_list` sprawdza cały region i rezerwuje miejsce przed emisją.
   Przy niepowodzeniu cała klatka idzie drogą zapasową (Blt). W profilu E `glFlush` bez
   późniejszego SwapBuffers też przekazuje listę wątkowi (gwarancja postępu),
   a `glFinish` czeka również na pracę już przekazaną wątkowi.
4. **Formaty.** Osobna flaga zajęcia stałej koloru tekstury (korekta 1). Przed obcięciem
   łańcucha do 10 gniazd sprawdzić, czy odcięte poziomy są osiągalne (filtr, MinLod/MaxLod,
   BaseLevel). Jeśli tak, rysować przez swrast. Współczynniki mieszania z DST_ALPHA
   sprawdzić dla celu bez alfy (13 §4).

Testy: `glbz.sh`, dwa GLBENCH naraz, GLBENCH razem z D3DBENCH, `GDISTRES`, Alt+Tab, zmiana
trybu. Test przełączania na DOS wymaga użytkownika przy Tecrze (temat G6 z 10).
Kryterium: wszystkie testy bez zawieszeń i martwych oczekiwań, tabela W0 bez regresji.

### W2. Quake 3 1024×768: spadki przy efektach (15: 06 → 09 → 10)

**Bramka W2.0, pomiary bez zmiany obrazu.**
- GLBENCH: duży trójkąt SRC_ALPHA / ONE_MINUS_SRC_ALPHA z teksturą, scissor obejmujący
  100, 50, 25 i 10% pola, także jako 4 pasy. Pytanie: czy czas maleje proporcjonalnie do
  odciętego pola? Jeśli nie, z 06 zostaje tylko pomijanie całych trójkątów.
- GLBENCH: ten sam stan z Z LEQUAL bez zapisu (test przechodzi), z wyłączonym testem i z
  ALWAYS. Dotychczasowe 3,11 ns/px dotyczy ONE/ONE (14 §3). Jeśli wyłączenie testu nie daje
  wyraźnej różnicy, 09 odpada.
- Liczniki przy `log=1`: pole po obcięciu i emisji osobno dla obu grup mieszania, dodatkowe
  słowa listy, zmiany stanu (14 §7).

**W2.1. Zadanie 06, etap A: jeden scissor zamiast nowych wierzchołków.** Prostokąt z
istniejącej otoczki niezerowej alfy (`gl/alphaclip.h`, osiem półpłaszczyzn), przecięty ze
scissorem aplikacji. Warunki z 14 §3 (pole od 16 384 px, jedna tekstura, `alphazero`,
osiągalne poziomy mipmap). Nowa opcja INI, domyślnie wyłączona. Mocne kryterium obrazu:
wierzchołki są nietknięte, więc siatka próbek ma dać **0 różnic** względem wersji bez opcji.
Obecne `alphaclip` dało 147 różnic. Przy zerze różnic i zysku w scenach 937–942 i 151
ciężkich: włączyć domyślnie, `alphaclip` usunąć.

*W2.1 wykonane 19.12.2026 jako `alphaclip=2` (sekcja 6). Kryterium 0 różnic okazało się
nieosiągalne dla każdego użycia nożyczek układu, także `glScissor` aplikacji.*

**W2.2. Pasy (4–8 na trójkąt),** tylko gdy W2.1 dało zysk, a W2.0 pokazało proporcjonalną
oszczędność. Próg: kilka tysięcy pomijanych pikseli na dodatkową emisję (14 §3).

**W2.3. Zadanie 09,** dolne granice Z regionów w RAM. Tylko po pozytywnej bramce Z z W2.0. *Wykonane 19.12.2026 jako `zskip` (sekcja 6): obraz bez zmian, ale zysk 0,33 ms
na klatkę w 1024×768 przy koszcie CPU 1,9 ms w 640×480; opcja domyślnie wyłączona, W2.3 i W2.4
zamknięte do czasu tańszego śledzenia.*

**W2.4. Zadanie 10** (górne granice Z i pomijanie zasłoniętych grup) dopiero po 09.
Wymaga ścisłej przewagi Z i taniej klasyfikacji.

### W3. Quake 3 1024×768: średnia (15: 07 → 08 → 10 → 16)

**Bramka W3.0.** Na hoście, ze śladu `work/order/tri.bin` i logiki `frontsort`
(`tools/tecra/tests/front.c`): ile pola tła Z=1 zostaje po obecnym sortowaniu.
Skala z 14 §4: 226 tys. px na klatkę daje ok. 0,81 ms. Jeśli po sortowaniu zostaje
niewiele, 07 odpada.

**W3.1. Zadanie 07, wariant prosty:** tło Z=1 bezpośrednio po pełnym Clear do 1, bez testu
i zapisu Z. Wartość Clear sprawdzać na faktycznej powierzchni. Wariant z odroczeniem do
EQUAL tylko przy wyraźnym zysku prostego. *Wynik bramki W3.0 (sekcja 6): wariant prosty
przegrywa z `frontsort`, zrobiony wariant z odroczeniem (`bgdefer`).*

**W3.2. Zadanie 08:** pełna kontrola obrazu `frontsort` (całe klatki zamiast siatki próbek
w scenach z 09), potem decyzja o domyślnym włączeniu. Znany zysk: 36,70 → 35,86 ms.

**W3.3. Zadanie 16.** W profilu Z układ stoi po glFinish ok. 5,3 ms na klatkę w 1024×768
(W0, sekcja 6). W tej przerwie mieści się już `earlyclear`. Zysk dają tylko prace
niezależne od zakończonej klatki, bez łamania semantyki glFinish. Niski priorytet.

### W4. CPU: 640×480 i wiele modeli (15: 05 → 11 → 26 → 12 → 13)

**Bramka W4.0.** Licznik generacji LockArraysEXT w `main/varray.c` (łatka Mesy): ile Draw
przypada na jedną blokadę i jaki odsetek wierzchołków TNL liczy ponownie. Profil CPU
w 640×480, profil E (TNL, emisja, gra). Który wariant emisji z `t_vertex.c` wybiera
Quake 3 (generator SSE czy ścieżka ogólna, 14 §5).

1. **05** (pamięć pozycji w obrębie generacji Lock), jeśli powtórzeń jest dużo.
2. **26** (prywatna tablica `PrimTabElts` z własną pętlą dla GL_TRIANGLES). Mała
   i niezależna zmiana, można ją zrobić wcześniej, na rozgrzewkę.
3. **11, 12, 13** według zmierzonego zysku. 12 i 13 wymagają tych samych zaokrągleń:
   przejścia EQUAL (światła Quake 3) muszą zostać bit w bit.

Kryterium: zysk w 640×480 w obu profilach, bez regresji w 1024×768.

### W5. Inne programy

Kolejność jak w 15. Tekstury dynamiczne, GUI, pbuffer: 01 → 04 → 14 → 15, punkt odniesienia
Tibia (11). 04 zamyka też otwarty temat 32 bpp z 10. DirectDraw i D3D: 02 → 03 → 13,
03 (E1) czeka na test DOS z użytkownikiem.

### Poza planem

- 17–25 z 15 (P3) czekają na warunki podane w 15. 23 zamknięte (korekta 2).
- Pozostaje lista „poza planem zgodnego sterownika” z 15 (wymiana Mesy, pełny prepass Z,
  kafelki, mniejsza rozdzielczość efektów, dodatni próg alfa, osłabienie Finish).
- Dalsze próby T&L tylko z nowym śladem albo dokumentacją (26, „Co dalej”).

## 4. Czego się spodziewać

W profilu Z do 35 fps w 1024×768 brakuje ok. 13,45 ms. W profilu E bez opcji
eksperymentalnych 8,13 ms (14 §1). Znane skale zysków: frontsort ok. 0,8 ms, tło Z=1
ok. 0,81 ms przed sortowaniem, 3,1 ms na milion pewnych przejść Z (ONE/ONE). 06 dotyczy
głównie najgorszych scen: 68 najdłuższych odstępów skróconych do 28,57 ms dałoby
najwyżej 2,76 s z potrzebnych 9,30 s. Te zyski częściowo dotyczą tych samych pikseli.
**Nie ma podstaw do prognozy 35 fps w profilu Z** (tak samo 14 §7). Realny cel dla W2–W3
to krótsze p95/p99 i kilka ms średnio. W Z dochodzi przerwa układu po glFinish
(ok. 5,3 ms na klatkę w 1024×768, sekcja 6). Do 35 fps praca układu musiałaby spaść o ok. 37%.
W 640×480 CPU i układ są blisko równowagi (W4.2): oszczędność CPU w części GL klatki skraca
klatkę tylko o ok. 30 %, resztę zjada czekanie na układ.

## 5. Decyzje dla użytkownika

1. Profil celu 35 fps: **Z** (zgodny z glFinish), rozstrzygnięte 19.12.2026.
   W Z układ stoi po glFinish ok. 5,3 ms na klatkę (sekcja 6, W0). Tej przerwy nie
   wypełni praca następnej klatki, więc W3.3 ma ograniczony potencjał.
2. Commity dokumentów i narzędzi T&L z W0.1 zrobione 19.12.2026. Zmiany ICD w `gl/`
   razem z opisami w `docs/07` i `docs/09` czekają na kontrolę obrazu na Tecrze (W0.3).

## 6. Przebieg

### W0 (19.12.2026)

**Stan Tecry przed serią.** `TRIDGL.INI`: `log=1`, `null=0`, `vram=1`, `zalways=1`.
HAL bez zmian (`mode=new`, grupy `blt lock flip status queue`). Na Tecrze był ICD
sprzed zmian lokalnych z 09 (sha256 `649312ed…`), kopia w `C:\TRIDTEST\TRIDGL_W0OLD.DLL`
i `work/results/w0/tridgl-tecra.dll`. `zalways` opisano w 07 jako opcję diagnostyczną.

**Kontrola obrazu nowego ICD** (sha256 `67303d20…`, bieżące źródła z nowym obcinaniem
wielokątów i układem tekstur). Wszystko przy `dither=0`.

| Test | Wynik |
| --- | --- |
| `glbz.sh` (GLBENCH z, wzorzec `g4b/vr1`) | 9/9 obrazów bez różnic |
| `gldl.sh` (światła, `sqclip=1`), stary i nowy ICD | 3/3 bez różnic. Pominiętych trójkątów 4077 zamiast 1812, dodatkowych 19 026 zamiast 21 744. Czas klatki bez zmian (12,7 ms) |
| `glfx.sh` x (nożyczki, maska, linie, mgła, szablon, Z24) | 7/7 bez różnic, linie 1180 zamiast 1240 ns |
| `glfx.sh` c (GL_COMBINE, ramka, palety) | 3/3 bez różnic |

Nowy ICD zostaje na Tecrze. `sqclip=2`, `alphaclip` i `frontsort` dalej nie mają
kontroli obrazu w grze.

**Tabela odniesienia** Quake 3 `demo001`, 16 bpp, `dither=0`, `flip=1`, `frametimes=1`,
po dwa przebiegi (logi `work/results/q3/w0-*`). Czasy z ostatnich 1345 odstępów.

| Konfiguracja | Profil | fps | p50 ms | p95 ms | p99 ms | ≥40 ms |
| --- | --- | ---: | ---: | ---: | ---: | ---: |
| 1024×768 pełny ekran | Z | 23,8 / 23,8 | 39,5 | 62,9 | 84,8 | 633 |
| 1024×768 pełny ekran | E | 27,3 / 27,3 | 34,0 | 57,3 | 79,0 | 395 |
| 640×480 pełny ekran | Z | 48,8 / 48,9 | 19,6 | 29,0 | 36,7 | 11 |
| 640×480 pełny ekran | E | 56,6 / 56,8 | 17,2 | 23,9 | 32,7 | 0 |
| 640×480 okno | Z | 46,2 / 46,1 | 20,6 | 30,8 | 39,7 | 14 |
| 640×480 okno | E | 54,1 / 54,0 | 17,4 | 27,3 | 38,7 | 12 |

Powtórzenia różnią się najwyżej o 0,2 fps. Kryterium W0 spełnione. E zgadza się
z `goal35-exit` (49,36 s), więc ani `zalways`, ani nowe obcinanie nie zmieniły czasu.

**Grupy scen 1024×768** (`impact.py --lag 2 q35-persp.tridgl goal35-exit.tridgl …`,
grupy wybrane według `goal35-exit`; nowa grupa „≥2 Mpix” liczy 151 scen z 14 §1).

| Grupa, średnio ms | goal35-exit (E) | w0 E | w0 Z | Z − E |
| --- | ---: | ---: | ---: | ---: |
| całość (1343) | 36,73 | 36,74 | 42,08 | 5,34 |
| szybkie (671) | 28,46 | 28,49 | 34,35 | 5,86 |
| środek (604) | 42,05 | 42,04 | 47,28 | 5,24 |
| 68 wolnych | 70,94 | 70,95 | 72,12 | 1,17 |
| 937–942 | 96,02 | 95,98 | 91,87 | −4,11 |
| ≥2 Mpix (151) | 58,87 | 58,87 | 63,12 | 4,25 |

**Wniosek dla profilu Z.** glFinish dokłada prawie stałe ok. 5,3 ms na klatkę.
To przerwa, w której gra liczy następną klatkę, a układ stoi (09: `TP_GAP`).
W najcięższych scenach Z nie jest wolniejsze, a w 937–942 nawet szybsze, bo
E i tak czeka tam na układ. Do 35 fps w Z (28,57 ms) brakuje 13,5 ms. Przy przerwie
ok. 5,3 ms praca układu na klatkę musiałaby spaść z ok. 36,7 do ok. 23 ms, czyli o 37%.
Zgodnie z zasadą glFinish przerwy nie wypełnimy pracą następnej klatki. Zostaje
skrócenie pracy układu (W2, W3) i części CPU przed pierwszą listą klatki. W3.3 ma
w Z mniejszy potencjał, niż zakładała sekcja 5: wcześniejszy Clear już działa,
a dalsza praca zależy od poleceń gry.

### W1 (19.12.2026)

**Zmiany.**

| Punkt | Co zrobiono | Gdzie |
| --- | --- | --- |
| 1, własność list | Jeden autor list ICD na urządzenie: nazwany blok `TridGlListOwner` z PID-em, zajmowany pod Win16Mutex w `tgl_list_open`, zwalniany w `tgl_list_close`. Proces, który nie żyje, nie blokuje. Drugi proces rysuje bez list i przejmuje je po zwolnieniu. HAL bez zmian w bloku `TRIDICD` | `gl/hw.c` (`owner_claim`) |
| 1, odebranie list | Pokolenie list sprawdzane bez blokady przed każdym przedłużeniem listy, uruchomieniem i uzupełnieniem NOP-ami. Po odebraniu zapisy idą do bufora w RAM (`list_sink`), nigdy do AGP. Wcześniej `reserve` w `hwtri.c` mogło pisać za koniec odcinka, bo nie sprawdza wyniku `tgl_list_room`. Zebrane grupy `frontsort` przepadają | `gl/hw.c`, `hwtri_front_discard` |
| 1, `list_speed` | Zapis najwyżej długości odcinka | `gl/hw.c` |
| 2, HAL | Lock i Flip z `DDLOCK_DONOTWAIT` / `DDFLIP_DONOTWAIT` przy zajętej powierzchni zwracają `DDERR_WASSTILLDRAWING`. Blt bez `DDBLT_WAIT` po błędzie `eng_ready` tak samo (z WAIT jak dotąd oryginał). `new_quiesce` zwraca wynik. Po limicie w `new_yield_icd` silnik zostaje przy ICD | `hal/newhal.c` |
| 3, prezentacja | `present_list` sprawdza wszystkie prostokąty i rezerwuje miejsce przed pierwszą kopią: całe okno albo nic (wtedy Blt). Przy `lazyfinish` `glFlush` wołany przez program przekazuje listę wątkowi. Flush z Finish i SwapBuffers nie, bo dawał 3,8 przekazania na klatkę i 55,2 zamiast 56,7 fps | `gl/surf.c`, `gl/swctx.c`, `gl/hwtri.c` |
| 4, formaty | Zajętość stałej koloru tekstury osobno od wartości. Obcięcie łańcucha mipmap do 10 gniazd zostaje (inaczej rysowanie programowe każdej tekstury 1024 z mipmapami), z wpisem w logu, gdy obcięty poziom jest osiągalny według MaxLod. DST_ALPHA dla celu 565 już było poprawne (1 i 0); do zmiany przy celach z alfą (04) | `gl/hwtri.c` |

**Kontrola na Tecrze** (HAL i ICD z W1, `dither=0`).

| Test | Wynik |
| --- | --- |
| `glbz.sh`, `gldl.sh`, `glfx.sh` x i c | 9/9, 3/3, 7/7, 3/3 bez różnic, limitów 0 |
| Dwa GLBENCH naraz | Oba kod 0. Drugi: „listy ICD ma inny proces”, 111 przebiegów programowo, potem przejął listy po pierwszym |
| GLBENCH i D3DBENCH w oknie naraz | Oba kod 0. „HAL zabrał bufory list (pokolenie 12, było 11)”, ICD rysował programowo, po D3D wrócił do list |
| GDISTRES z GLBENCH | 9248 iteracji GDI, 0 złych pikseli |
| DDTEST, FLIPTEST | Czasy jak w N1 (np. Lock 2,1 µs, klatka 2D z kluczem 1518 µs), 0 złych pikseli |
| Quake 3 `demo001` | 1024×768: Z 23,8, E 27,3. 640×480 pełny ekran: Z 48,9, E 56,6. Okno E 53,9. Jak w W0 |

Nie sprawdzono: przełączenia na DOS, Alt+Tab i zmiany trybu w trakcie OpenGL (wymagają
użytkownika przy Tecrze), `DONOTWAIT` w programie (żaden z testów go nie używa).
Ograniczenie: zapis do bufora odebranego przez HAL jest możliwy do następnego sprawdzenia
pokolenia (najwyżej jedno przedłużenie listy). Oryginał dochodzi do tych buforów dopiero po
zapełnieniu dwóch innych. Pełna wyłączność wymagałaby list w RAM albo przepięcia pierścienia
oryginału.

### W2.0 i W2.3 (19.12.2026)

**Bramka W2.0** (GLBENCH a, okno 640×480, 8 warstw tekstury RGBA 64×64, czas klatki po
odjęciu pustej klatki 3624 µs, dwa przebiegi zgodne co do kilku µs, `work/results/w2/gate*.txt`).

| Pomiar | Netto [µs] | Udział pełnego | Wniosek |
| --- | ---: | ---: | --- |
| SRC_ALPHA, Z LEQUAL bez zapisu (przechodzi) | 18 688 | 100% | 7,60 ns/px |
| to samo, test Z wyłączony / ALWAYS | 12 403 / 12 456 | 66% | test Z to 2,55 ns/px, 34% czasu piksela; ALWAYS = brak testu |
| LEQUAL z zapisem | 30 344 | 162% | |
| ONE/ONE, LEQUAL / wyłączony | 22 950 / 14 777 | | test Z 2,92 ns/px (14 §3 szacował 3,11) |
| nożyczki: pas poziomy 50/25/10% | 9370 / 4530 / 1808 | 50 / 24 / 10% | proporcjonalnie do pola |
| pas pionowy 50/25/10% | 10 168 / 4602 / 1634 | 54 / 25 / 9% | obcięcie w poziomie też |
| prostokąt na środku 50/25/10% | 10 368 / 5188 / 2056 | 55 / 28 / 11% | |
| sama geometria pasa pionowego 50/25/10% | 10 396 / 4916 / 1860 | 56 / 26 / 10% | nożyczki nie gorsze od geometrii |
| 4 pasy pionowe 50/25/10% (4 emisje) | 9714 / 6339 / 2871 | 52 / 34 / 15% | pasy 16–40 px: ok. 100–150 ns na początek wiersza |

Pewne: nożyczki skracają rasteryzację proporcjonalnie do pola (W2.1 ma sens), zdjęcie
przechodzącego testu Z oszczędza 1/3 czasu piksela przy mieszaniu (bramka 09 dodatnia).

**W2.3: dowód przejścia testu Z** (`zskip`, `gl/zbound.h`, test `tools/tecra/tests/zbound.c`).
Kolejność zmieniona względem planu, bo bramka Z dała więcej niż obcinanie (alphaclip dał
ok. 1% czasu dema). Opis opcji w 07.

| Kontrola | Wynik |
| --- | --- |
| GLBENCH a, `zskip=2` | `zleq` 16 045 µs = `zoff`; `addleq` 18 413 = `addoff` |
| GLBENCH az (24 zrzuty), `zskip=0` i `2` | 0 różnic |
| GLBENCH z, `zskip=2` | 9/9 bez różnic (kandydaci to drugie przejścia na tej samej płaszczyźnie, 0 dowodów) |
| `zskip=3` w demo001 (86 odczytów bufora Z16) | 0 granic powyżej rzeczywistego minimum kafelka |
| GLBENCH q (Z układu wobec płaszczyzny, 25,5 mln px) | pokrycie bez błędu, próbka w środku piksela (regresja ≤ 0,01 px). Błąd do 2 jednostek Z16 przy G < 4096, 6 przy < 16 384, 23 przy < 65 536, 70 przy < 262 144, powyżej do 31 090 (cienkie trójkąty, także poza zakresem Z wierzchołków) |
| siatka próbek gry (`grid=1`, 1024×768, 1,38 mln próbek na przebieg) | Różnice systematyczne wobec pięciu przebiegów wzorca: `zskip=2` 11, kontrola `zskip=1` (obraz z konstrukcji jak 0) 9. Pierwsza wersja z zapasem 8 bez gradientu też miała tylko różnice obecne w kontrolach. Obszar komunikatów różni się z szybkością przebiegu |

Pierwsza wersja (zapas stały 8) udowadniała 339 mln px w demie, wersja z zapasem
z pomiaru q (8 + G/256, cienkie zapisy zerują granice) 137 mln px. Po kafelkach przechodzi
754 mln px z 1186 mln px kandydatów, w całych wierszach kafelków 430 mln px.

| demo001, profil Z | Suma 1345 odstępów [s] | p95 / p99 [ms] | fps |
| --- | ---: | ---: | ---: |
| 1024×768, w0 | 56,58 / 56,57 | 63,1 / 84,8 | 23,8 |
| 1024×768, `zskip=2` | 56,11 / 56,15 | 62,2 / 83,9 | 24,0 / 24,0 |
| 640×480 pełny ekran, w0 | 27,56 | 29,1 / 36,6 | 48,8 |
| 640×480 pełny ekran, `zskip=2` | 30,24 / 30,05 | 31,3 / 37,5 | 44,5 / 44,8 |

Wniosek: zysk układu ok. 0,33 ms na klatkę w 1024×768, koszt CPU śledzenia ok. 1,9 ms
na klatkę w 640×480. `zskip` zostaje opcją, domyślnie 0. Górna granica z podziałem trójkątów
nożyczkami (pole przechodzących kafelków) to ok. 560 tys. px na klatkę, czyli ok. 1,4 ms
w 1024×768, przy tym samym koszcie CPU. Dalsza praca nad 09/10 ma sens dopiero
z tańszym śledzeniem (np. sam obrys i zmin dla małych trójkątów, płaszczyzna tylko dla dużych)
i z podziałem na pasy. Na razie W2.3 i W2.4 zamknięte.

Narzędzia: GLBENCH a (bramka), q (dokładność Z), `grid=1` z `gridcmp.py` i `gridsys.py`.
Uwaga przy pomiarach: Quake 3 zapisuje cvary z linii poleceń w `q3config.cfg`
(`cg_draw2D 0` zostało na kolejne przebiegi). Po próbach przywrócić `+set cg_draw2D 1`.

### W2.1 (19.12.2026)

`alphaclip=2` (opis w 07, kod `asc_tri` w `gl/hwtri.c`): otoczka niezerowej alfy jak
w `alphaclip=1`, ale do układu idzie oryginalny trójkąt z nożyczkami zawężonymi do obrysu
przyciętego wielokąta (zapas 1 px). Nożyczki stanu wracają przed każdym prymitywem, Clear
i przeliczeniem stanu.

**Obraz.** GLBENCH v (nowa opcja: 40 sprite'ów 64×64 z plamą alfy, z mipmapami i bez,
w perspektywie). Same przebiegi `alphaclip=0` powtarzalne (0 różnic). `alphaclip=2`: 163, 49
i 94 piksele w zrzutach 240–242, największa różnica kanału 15/255; `alphaclip=1`: 441, 139
i 487. Różnice leżą wewnątrz sprite'ów, nie przy otoczce. Ten sam obraz 240 z nożyczkami
aplikacji na prostokąt 440×360 (zrzut 243, bez naszej logiki) różni się wewnątrz
prostokąta w 60 pikselach, także do 15/255. Pewne: układ liczy interpolację od brzegu
nożyczek i zaokrągla inaczej. Kryterium „0 różnic” z planu jest więc nieosiągalne;
przyjęte kryterium: różnice tej klasy co przy zwykłych nożyczkach. Gra (`grid=1`, pięć
przebiegów wzorca): 17 różnic systematycznych, z tego 11 do 16/255, największa 66/255;
kontrole bez zmian obrazu mają 9–12 z największą 74–98. `alphaclip=1` dawał w grze
różnice ponad 150/255 (09).

| demo001, profil Z | Suma [s] | p95 / p99 [ms] | 5% najwolniejszych [ms] | fps |
| --- | ---: | ---: | ---: | ---: |
| 1024×768, w0 | 56,58 / 56,57 | 63,1 / 84,8 | 76,96 / 76,70 | 23,8 |
| 1024×768, `alphaclip=2` | 56,06 / 56,05 | 60,9 / 84,7, 60,6 / 84,2 | 74,75 / 74,67 | 24,0 / 24,0 |
| 640×480 pełny ekran, w0 | 27,56 / 27,56 | 29,1 / 36,6 | 33,77 / 33,80 | 48,8 / 48,9 |
| 640×480 pełny ekran, `alphaclip=2` | 27,53 / 27,42 | 28,4 / 37,5 | 33,34 / 33,13 | 48,9 / 49,1 |

12 292 zawężenia i 592 pominięte trójkąty w demie, 463 mln px obrysów poza nożyczkami
(ok. 340 tys. px na klatkę). Zysk tej samej skali co wierzchołki `alphaclip=1` (0,5 s
w profilu E, 09), bez dodatkowych wierzchołków i bez kosztu CPU. Opcja zmienia obraz
(na poziomie zwykłych nożyczek); użytkownik zdecydował 19.12.2026: domyślnie włączona
(`alphaclip=2`). Po zmianie domyślnej GLBENCH z 9/9, l 3/3, x 7/7 i c 3/3 bez różnic
względem W1 (te sceny nie mają kandydatów).

**W2.2 (pasy)** nie ma sensu: prostokąt obejmuje już tyle co wielokąt `alphaclip=1`,
a wąskie pasy kosztują 100–150 ns na początek wiersza (W2.0). W2 zakończone: razem z
`zskip` układ zyskuje w 1024×768 najwyżej ok. 0,7 ms na klatkę, daleko od 13,5 ms
potrzebnych do 35 fps w profilu Z.

### W3.0 i W3.1 (19.12.2026)

**Bramka W3.0** (model na hoście `tools/tecra/q3/skyz1.cpp`, ślad `work/order/tri.bin`,
43 klatki, 1024×768, rasteryzacja przybliżona jak w `visibility.cpp`). Tło: trójkąty stanu
115 z trzema Z równymi 1 (35 z 43 klatek).

| Kolejność | Tło sprawdzone [px/klatkę] | Tło zapisane | Zapisane, potem zakryte |
| --- | ---: | ---: | ---: |
| gra | 226 171 | 226 171 | 207 844 |
| `frontsort` | 226 171 | 120 969 | 103 542 |
| odroczenie do pierwszego rysowania z mieszaniem | 226 171 | 25 500 | |
| jak wyżej, stromy lub zdegenerowany trójkąt kończy odroczenie | 226 171 | 190 787 | |

Skala z 14 §3–4 (dwie tekstury: 14,47 ns/px z Z, 10,89 bez, odrzucenie Z 2,42): gra ok.
3,3 ms tła na klatkę, `frontsort` ok. 2,0, wariant prosty z planu (tło bez Z, przed
światem) ok. 2,5, odroczenie ok. 0,8. Wariant prosty przegrywa więc z samym `frontsort`;
zrobione odroczenie (wariant „ciekawszy” z 14 §4), opcja `bgdefer=1` (opis w 07).

**W3.1, `bgdefer`.** Odroczone tło zostaje z LEQUAL i zapisem Z: rysuje się tylko na
pikselach z Z = 0xFFFF i zapisuje tam to samo Z co oryginał. Po drodze dozwolone tylko
rysowanie, które całkowicie zastępuje kolor (nieprzezroczyste z zapisem Z) albo nie trafi
w tło (EQUAL), z Z wierzchołków z zapasem pod 0xFFFF; każde jawne uruchomienie listy,
Clear Z, swrast, kopia, Flip i zmiana tekstur najpierw wysyłają tło. Wysyłanie potrzebowało
`tgl_list_room_big` (`gl/hw.c`): przy `listkb=1` nowa lista ma tylko 256 słów, a tło klatki
ok. 1000.

Trójkąty zdegenerowane (pole < 0,5 px, w śladzie wszystkie „strome”) kończyły odroczenie
w 1282 z 1345 klatek. GLBENCH d (nowa opcja; ok. 25 tys. trójkątów zdegenerowanych,
cienkich i stromych, Z 0,5–0,99995, rozstęp do 0,41, `work/results/w3/degen*.txt`): Z
układu najwyżej 1 jednostkę ponad największe Z wierzchołków, ani jednego zapisu 0xFFFF.
Duże błędy z GLBENCH q (do 31 090) dotyczą odchylenia od płaszczyzny, nie zakresu
wierzchołków. Takie trójkąty dostają zapas `zmargin`+1.

| demo001, profil Z | Suma [s] | p95 / p99 [ms] | ≥ 40 ms | fps |
| --- | ---: | ---: | ---: | ---: |
| 1024×768, `bgdefer=0` | 56,04 | 61,0 / 84,5 | 613 | 24,0 |
| 1024×768, pierwsza wersja (zdegenerowane kończą) | 54,99 / 55,02 | 60,4 / 83,0 | 552 | 24,5 |
| 1024×768, `bgdefer=1` | 54,22 / 54,23 | 60,0 / 82,2 | 519 / 524 | 24,8 |
| 640×480, `bgdefer=0` | 27,61 | 28,6 / 36,6 | 11 | 48,7 |
| 640×480, `bgdefer=1` | 27,12 / 27,06 | 28,2 / 36,3 | 10 | 49,6 |

W 1024×768 −1,35 ms na klatkę (największy zysk z dotychczasowych zmian W1–W3), w 640×480
−0,39 ms. Log: 59 440 trójkątów tła, 1,38 mln słów w 1095 wysłaniach, zamknięcia: 1286
przez stan (mieszanie), 57 przez Z blisko 1.

**Obraz.** GLBENCH z 9/9, l 3/3, x 7/7, c 3/3 bez różnic. GLBENCH n (nowa scena: niebo,
świat, EQUAL, sprite'y; niebo w częściach, płaskie cieniowanie, test alfa, osobny Clear
koloru): różnice w szumie układu (12–23 px na obraz także między przebiegami
kontrolnymi), czas klatki sceny 20,30 → 17,10 ms. Gra: siatka (`grid=1`) i pełne zrzuty 12
klatek (`fullshot`, nowe `rawdiff.py` i `rawsys.py`). Same przebiegi kontrolne różnią się
o 8–84 px na klatkę. Z `bgdefer=1` dochodzi ok. 20–40 px na klatkę w niebie, przy
krawędziach zasłon, prawie wyłącznie o 1 poziom składowej (do 9/255). Wykluczone: szybkość
przebiegu (`delayus=1490` wyrównuje czas; `bgdefer=1` przy 61,2 s ma te same piksele,
`bgdefer=0` przy 63,1 s ich nie ma), kolejność wierzchołków (te same pasy co zwykła droga,
bez zmian) i zapis Z (GLBENCH n 253/254: niebo z zapisem i bez identyczne; po niebie Z16
= 0xFFFF w każdym pikselu). Przyczyna w układzie: GLBENCH n 255/256 to samo niebo przed
i po ścianie z innymi teksturami, bez udziału ICD, daje 92 px różnicy (do 15/255) w niebie
obok ściany. Prawdopodobnie układ liczy teksturę (LOD lub interpolację) inaczej obok
pikseli odrzuconych testem Z. Każda zmiana kolejności (także `frontsort`) ma ten efekt.

Opcja zmienia obraz na poziomie zmiany kolejności rysowania; użytkownik zdecydował
19.12.2026: domyślnie włączona (`bgdefer=1`, `bgdefer=0` wyłącza). Następne: W3.2 (`frontsort`, kontrola pełnymi zrzutami) i ich
połączenie z `bgdefer`.

### W3.2 (19.12.2026)

`frontsort` i `bgdefer` działają razem bez zmian w kodzie: zebrane tło trafia do listy za
zarezerwowanymi grupami `frontsort`, a grupy sortowane (nieprzezroczyste, LEQUAL z zapisem
Z) są dozwolone w czasie odroczenia. Przy domyślnym `bgdefer=1` sortowanie nic już nie daje
(demo001, profil Z, przebiegi na przemian):

| Konfiguracja | Suma [s] | p95 / p99 [ms] | ≥ 40 ms |
| --- | ---: | ---: | ---: |
| 1024×768, `bgdefer=1` | 54,24 / 54,16 | 60,0 / 81,9–82,3 | 524 / 517 |
| 1024×768, `bgdefer=1`, `frontsort=1` | 54,33 / 54,39 | 60,0–60,2 / 82,2–82,3 | 530 / 533 |
| 640×480, `bgdefer=1` | 27,06 | 28,1 / 36,5 | 10 |
| 640×480, `bgdefer=1`, `frontsort=1` | 27,79 | 28,8 / 37,2 | 11 |

Zysk z sortowania pochodził głównie z tła, które teraz odracza `bgdefer`; zostaje koszt CPU
(+0,5 ms na klatkę w 640×480). `frontsort` zostaje wyłączony, kontrola obrazu niepotrzebna
(logi `work/results/q3/w32-*`, zrzuty `work/results/w3/full-w32-*`). W3.3 (praca w przerwie
po glFinish) ma niski priorytet i czeka; dalej W4.

### W4.0 (19.12.2026)

Profil CPU `cpuprof=1` (nowe `gl/cpuprof.c`, opis w 07): czasy `glDrawElements`,
`draw_prims`, etapów tnl, budowy wierzchołków, obcinania Mesy i części ICD, liczniki blokad
CVA i powtórzonych pozycji. Średnie od 100. klatki (bez wczytywania). Narzut profilu ok.
0,5 ms na klatkę. demo001 640×480, profil Z, `bgdefer=1`, 20,1 ms na klatkę:

| Część | ms/klatkę |
| --- | ---: |
| gra przed pierwszym rysowaniem (`frontend` w `prof`) | 5,6 |
| `glDrawElements` razem (112 wywołań) | 7,6–8,3 |
| — walidacja stanu Mesy i vbo (w tym `update` ICD 1,37) | 1,8 |
| — import i wiązanie tablic (`draw_prims` bez potoku) | 1,6 |
| — transformacja, test obcinania, dzielenie | 0,64 |
| — budowa wierzchołków (`t_vertex`, emisja SSE, nigdy ogólna) | 0,54 |
| — `hw_tri` (4377 wywołań, w tym `tgl_list_room` 0,40) | 2,0 |
| — obcinanie Mesy: `Interp` 0,55 (948 wywołań), `ClippedPolygon` 0,55 | ok. 1,4 |
| `update` ICD: `eval_tex` 0,66–0,69 (w tym `hwtex_validate` 0,28–0,31), reszta po 0,02–0,09 | 1,37 |
| czekanie na układ: `finish` 1,4, `kickwait` ok. 2,0 | 3,4 |

Wnioski:
- **05 zamknięte.** Blokad 93 na klatkę, 1,25 rysowania na blokadę; w tej samej blokadzie,
  z tą samą pozycją i macierzą powtarza się 722 z 7274 wierzchołków (9,9 %). Cały etap
  transformacji to 0,64 ms, więc pamięć pozycji dałaby najwyżej ok. 0,06 ms.
- **22 zbędne.** Emisja wierzchołków zawsze przez gotowe funkcje albo generator SSE.
- **Obcinanie Mesy** to największa pojedyncza pozycja do usunięcia: VB z obcinaniem (46 na
  klatkę) kosztują w etapie render 2,65 ms wobec 1,52 ms dla 59 VB bez obcinania; 382
  trójkąty na klatkę dają 1353 wierzchołki wielokątów. Układ ma pas ochronny (D3D:
  −2048…+2047, docs/03), więc to nowe zadanie W4.1, przed 26.
- **26** dotyczy `hw_tri` i pętli Mesy (2,0 ms + część z ok. 1,4 ms), **11** `update`
  (1,37 ms, połowa w `eval_tex`).

### W4.1, pas ochronny (19.12.2026)

Nowe zadanie z bramki W4.0 (poza listą 15, bliskie 26 i 13). Łatka Mesy
`gl/mesa-patches/0003-cliptri-pas-ochronny.patch` dodaje `Driver.Render.ClipTri`, wołane
w `clip_elt_triangles` przed `clip_tri_4`. ICD (`hw_clip_tri` w `gl/hwtri.c`, opcja
`guard=1`) przyjmuje trójkąt, gdy maska obcinania ma tylko bity boków viewportu, każdy
wierzchołek ma w > 0, a jego współrzędne okna mieszczą się w −2048…+2047 (pas D3D HAL-a,
docs/03). Mesa zeruje współrzędne rzutowane wierzchołków poza viewportem, więc ICD liczy je
z `ClipPtr` tym samym wzorem co `t_vertex`, a kopie wierzchołków kładzie za `VB->Count`, jak
obcinanie Mesy (bez ponownego użycia przez pasy). Mesa obcina do viewportu, układ do
nożyczek, więc pas działa tylko, gdy viewport obejmuje cały prostokąt nożyczek.

GLBENCH e (nowa opcja): kliny 50…2100 px za każdym bokiem, pokój w perspektywie, drugi
przebieg EQUAL, mniejszy viewport. Kliny do 2040 px rysują się poprawnie; 2100 px obcina
Mesa. Obraz deterministyczny (powtórzenia bez różnic), od obcinania Mesy różni się
interpolacją w trójkątach przecinających krawędź (260: 8921 px do 15/255, 261: 15 425 px do
47/255, w powiększeniu bez widocznych różnic), mniejszy viewport (263) bez różnic. Względem
rysowania programowego oba warianty mają ten sam rząd błędu (suma różnic +0,4–1,6 % dla
pasa). Czas sceny z dwoma przebiegami 17,5–18,6 → 17,6 ms.

| demo001, profil Z | Suma [s] | p95 / p99 [ms] | ≥ 40 ms |
| --- | ---: | ---: | ---: |
| 640×480, `guard=0` | 27,29 / 27,13 | 28,1–28,3 / 36,8–37,7 | 11 / 10 |
| 640×480, `guard=1` | 26,66 / 26,71 | 27,7–27,8 / 35,6–36,1 | 8 / 9 |
| 1024×768, `guard=0` | 54,23 / 54,19 | 60,1–60,2 / 81,8–82,2 | 518 / 523 |
| 1024×768, `guard=1` | 53,32 / 53,36 | 58,6–58,9 / 80,5–80,8 | 482 / 484 |

640×480 −0,39 ms na klatkę, 1024×768 −0,65 ms (mniej trójkątów i wierzchołków w liście:
wachlarze po obcięciu zamiast jednego trójkąta). W pasie 98 % trójkątów, które Mesa
obcinała (414 784 wobec 8393 poza pasem w przebiegu 640×480). Pełne zrzuty 12 klatek
1024×768 (`full-w41-i1a` wobec `full-w32-i0a`): 177–7104 różnych pikseli na klatkę
(kontrole: 0–70), w trójkątach przecinających krawędź (broń gracza, ściany przy bokach) i w
napisach zależnych od czasu; w powiększeniu bez widocznych różnic. Wielkość zmian (po
odrzuceniu pikseli różnych już między kontrolami): 0,39 % pikseli, z tego 95 % o 1–2 stopnie
RGB565 (3–15/255), 3,7 % o 16–63, 1,5 % o 64 i więcej (prawdopodobnie głównie napisy zależne
od czasu). Użytkownik zdecydował 19.12.2026: domyślnie włączona (`guard=1`, `guard=0`
wyłącza).

### W4.2 (19.12.2026)

**Szybka akceptacja tła** (`bg_tri`, przy `bgdefer=1`): trójkąt z Z wszystkich wierzchołków
poniżej `65535 − ZB_MARGIN − ZB_GWRITE/256 − 2` (w jednostkach Z16) nie może zależeć od
odroczonego tła, więc nie liczy obwiedni. Test bg w `hw_tri` 0,43 → ok. 0,1 ms; Quake 3
640×480 26,68 / 26,62 s, 1024×768 53,39 / 53,34 s (w szumie wobec W4.1). Obraz: GLBENCH n
(niebo) 33–42 px w 250–252, tyle co szum między wcześniejszymi przebiegami (`w3def-n` wobec
`w41g-n`: 26–38 px, max 191/255); x 0 różnic. Zostaje.

**Rozbicie `hw_tri`** (1,9–2,0 ms na klatkę, 4213 wywołań): rezerwacja miejsca w liście 0,96
(w tym `tgl_list_room` 0,38–0,45, emisja stanu ok. 0,5), zapis wierzchołków do AGP 0,51, test
tła 0,43 (przed szybką akceptacją). **Rosnące listy z większym krokiem** (`listgrow`, próba):
`listgrow=2` 640×480 26,88 / 26,89 s, 1024×768 53,47 s; `listgrow=3` 27,18 / 27,25 s. Gorzej
(układ startuje później), wycofane.

**Import tablic w Mesie** (łatka `0004`, liczniki w `t_draw.c`, 640×480, `cpuprof=1`):

| Część `_tnl_draw_prims` | przed [µs/klatkę] | po `0005` [µs/klatkę] |
| --- | ---: | ---: |
| `bind_inputs` razem | 1006 | 587 |
| — konwersja kolorów ubyte → float (z `get_space`) | 694 | 286 |
| — `malloc` w `get_space` (117 wywołań, 3,4 µs każde) | 397 | 7 |
| `free_space` (`free`) | 188 | 14 |
| `bind_indices` (indeksy GLuint bez kopii) | 18 | 13 |
| `vbo_rebase_prims` (5 wywołań, razem z ponownym rysowaniem) | 229 | 225 |

`malloc` w `msvcrt.dll` Win98 dla bloków kilku–kilkudziesięciu KB idzie przez `HeapAlloc` i
kosztuje ok. 3,4 µs. Łatka `0005-tnl-staly-bufor-get-space` daje kontekstowi tnl stały bufor
(wyrównany do 16 B, zerowany w `free_space`; przy braku miejsca `malloc` jak dawniej, a
następne `free_space` powiększa bufor do sumy bloków rysowania + 25 %). Wywołania
zagnieżdżone (`rebase`, `split`) kończą się przed powrotem, więc wspólny bufor jest
bezpieczny. Obraz bez zmian (GLBENCH z 9/9).

| demo001, profil Z | Suma [s] | p95 / p99 [ms] | ≥ 40 ms |
| --- | ---: | ---: | ---: |
| 640×480, przed (`w42-L0`) | 26,68 / 26,62 | 27,6 / 35,8–36,4 | 8 / 8 |
| 640×480, `0005` | 26,45 / 26,38 | 27,5–27,6 / 35,6–36,4 | 9 / 7 |
| 1024×768, przed | 53,39 / 53,34 | 58,7–58,9 / 80,5–80,7 | 485 / 484 |
| 1024×768, `0005` | 53,32 / 53,29 | 58,7–59,0 / 80,6–80,9 | 481 / 481 |

640×480 −0,17 ms na klatkę (ok. +0,4 fps), 1024×768 bez zmian (granica układu). Profil
pokazał 0,6 ms mniej CPU, ale `finish` urósł z 1,20 do 1,53 ms, a `kickwait` z 1,80 do
2,12 ms: **w części GL klatki 640×480 CPU i układ są blisko równowagi**, więc oszczędność
CPU skraca klatkę tylko o ok. 30 %. Przez ok. 5,6 ms na klatkę (gra przed pierwszym
rysowaniem) układ stoi, bo Quake 3 woła glFinish przed każdą zamianą buforów; w profilu Z
sterownik tego nie wypełni.

**Zamknięcie W4.** 26 (pętla Mesy i `hw_tri`) i 11 (`update` 1,36 ms, `eval_tex` 0,68 ms z
`hwtex_validate` 0,31) dałyby przy tym przeliczniku po ok. 0,1 ms na klatkę; 11 wymaga
pamięci podręcznej stanu tekstur (ryzyko błędów obrazu). 12 i 13 tak samo. Odłożone; dalsze
zyski w 640×480 zależą też od pracy układu (jak w 1024×768). Stan W4 w Quake 3 640×480
pełny ekran, profil Z: ok. 49,4 fps przed W4.1 → ok. 50,9 fps.


### W5.0, Quake 2 i zadanie 01 (19.12.2026)

Quake 2 Demo 3.14 (`tools/tecra/q2/q2run.sh`, szczegóły w docs/07, sekcja „Quake 2”). Pierwszy
przebieg: 1,2 fps, bo cząstki (punkty wygładzone z tłumieniem) szły do swrast jako koła 40 px.
Punkty przez układ: 48,9 fps. Zadanie 01 (tekstury zmieniane w trakcie klatki): ładowanie tylko
zmienionego prostokąta i, gdy tekstura może być w użyciu, kopia 2D z bufora pośredniego w liście
zamiast czekania na układ (`texstage=1`). Widać to głównie z `GL_SGIS_multitexture`
(`sgis=1`): 28,1 → 39,1 → 42,4 fps; w dwóch przejściach (domyślnie, bez SGIS) 51,3 fps. Z SGIS
wąskim gardłem zostaje przeliczanie stanu przy każdej zmianie mapy świateł (zadanie 11), dlatego
SGIS domyślnie nie jest zgłaszane. Obraz: GLBENCH 220–226 bez zmian, nowe sceny 227 (punkty)
i 228 (zmiany prostokątów w klatce) zgodne ze swrast z dokładnością do 16 bit.
