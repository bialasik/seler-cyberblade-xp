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

**W2.2. Pasy (4–8 na trójkąt),** tylko gdy W2.1 dało zysk, a W2.0 pokazało proporcjonalną
oszczędność. Próg: kilka tysięcy pomijanych pikseli na dodatkową emisję (14 §3).

**W2.3. Zadanie 09,** dolne granice Z regionów w RAM. Tylko po pozytywnej bramce Z z W2.0.

**W2.4. Zadanie 10** (górne granice Z i pomijanie zasłoniętych grup) dopiero po 09.
Wymaga ścisłej przewagi Z i taniej klasyfikacji.

### W3. Quake 3 1024×768: średnia (15: 07 → 08 → 10 → 16)

**Bramka W3.0.** Na hoście, ze śladu `work/order/tri.bin` i logiki `frontsort`
(`tools/tecra/tests/front.c`): ile pola tła Z=1 zostaje po obecnym sortowaniu.
Skala z 14 §4: 226 tys. px na klatkę daje ok. 0,81 ms. Jeśli po sortowaniu zostaje
niewiele, 07 odpada.

**W3.1. Zadanie 07, wariant prosty:** tło Z=1 bezpośrednio po pełnym Clear do 1, bez testu
i zapisu Z. Wartość Clear sprawdzać na faktycznej powierzchni. Wariant z odroczeniem do
EQUAL tylko przy wyraźnym zysku prostego.

**W3.2. Zadanie 08:** pełna kontrola obrazu `frontsort` (całe klatki zamiast siatki próbek
w scenach z 09), potem decyzja o domyślnym włączeniu. Znany zysk: 36,70 → 35,86 ms.

**W3.3. Zadanie 16** (ważne w profilu docelowym Z). Najpierw zmierzyć, ile układ stoi po
glFinish w 1024×768 (w 640×480 było 5,5 ms). Tam mieści się już `earlyclear`. Zysk dają
tylko prace niezależne od zakończonej klatki, bez łamania semantyki glFinish.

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
(w 640×480 ok. 5,5 ms na klatkę), którą może częściowo wypełnić W3.3. W 640×480 granicą jest CPU (W4).

## 5. Decyzje dla użytkownika

1. Profil celu 35 fps: **Z** (zgodny z glFinish), rozstrzygnięte 19.12.2026.
   Wynika z tego większa waga W3.3 (zadanie 16): w Z układ stoi po glFinish.
2. Commity dokumentów i narzędzi T&L z W0.1 zrobione 19.12.2026. Zmiany ICD w `gl/`
   razem z opisami w `docs/07` i `docs/09` czekają na kontrolę obrazu na Tecrze (W0.3).
