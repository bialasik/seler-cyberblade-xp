# 3DMark 2000 Helicopter High: na co idzie czas i co warto zrobić

27.12.2026 · Tecra 8200 · 1023:9910 rew. 63h · Windows 98 SE · HAL `new` v0.2.6 + oryginał 6.50.6046 · [wersja angielska](../docs/48-helicopter-plan.md)

**Stan:** etap 1 (`dropempty`, p. 3a) zrobiony, sprawdzony w grach na Tecrze i domyślnie włączony. Helicopter High: 99,1 → 95,6 ms na klatkę (10,1 → 10,5 fps), wynik 3DMarka 1689 → 1709 punktów. Etapy 2 i 3 odrzucone: obraz ma zostać bez zmian (decyzja użytkownika z 27.12.2026). Zyski w p. 1–5 pochodzą z klatek odtworzonych w `FRAMEBENCH`, a wyniki w grach są w p. 3b.

**Wniosek.** Helicopter High to najwolniejszy test gier 3DMarka: 99,2 ms na klatkę, 10,1 fps. Hamuje go układ, a około połowy jego czasu zajmują piksele drzew.

- **Warto:** pomijać trójkąty, które nie zakrywają żadnego piksela. W samym teście klatka jest krótsza o 3,6%, a obraz się nie zmienia. W grach, w których hamuje procesor, nie daje nic.
- **Odrzucone, bo zmienia obraz:** rysowanie drzew testem alfa zamiast mieszania. Dałoby 20–24%, ale krawędzie liści stają się postrzępione.
- **Bez zmiany obrazu nic większego nie znaleziono.** Pozostałe sprawdzone pomysły dają najwyżej ok. 1,5%, spowalniają albo psują obraz (p. 5).

## 1. Co ogranicza ten test

Zwykły przebieg `m2kgames.py` (`ef-c`), 1024×768×16, z opcjami używanymi na Tecrze:

| Część klatki | Czas |
| --- | --- |
| `Flip` czeka na układ | 53,4 ms |
| Gra (przekształcanie wierzchołków, scena) | 34,0 ms |
| `DrawPrimitives2` | 11,8 ms |
| **Razem** | **99,2 ms** |

- **Układ hamuje w każdej sekundzie testu (pewne):** `Flip` zawsze czeka, od 28 do 78 ms.
- **Procesor jest następną granicą (pewne):** jego praca to średnio 45 ms, ale w sekundach 3–6 aż 66–75 ms. Tam klatka nie zejdzie poniżej tej wartości, choćby układ był dowolnie szybki.

## 2. Na co idzie czas układu

Sześć nagrań po 3–5 kolejnych pełnych klatek. Klatka ma 24–47 tys. trójkątów, 430–830 tys. słów listy i 5–6 ekranów pikseli. Trzy klatki odtworzono w wariantach; po jednej z nagrań `hh-4`, `hh-5` i `hh-7`.

| Część (klatka `hh-5`, 98,2 ms) | Czas | Skąd wiadomo |
| --- | --- | --- |
| Piksele drzew | 53 ms (54%) | drzewa z nożyczkami 1×1: 45,2 ms |
| Pobieranie listy i przygotowanie wszystkich trójkątów | 13,5 ms (14%) | cała klatka z nożyczkami 1×1 |
| Teren, śmigłowiec, dym, napisy, Clear | ok. 32 ms | reszta |

W `hh-4` piksele drzew zajmują 66 ze 106 ms, w `hh-7` 44 z 92 ms.

Drzewa to płaskie tekstury 4444, zwykle 128×256, rysowane z mieszaniem, testem Z i mgłą, ale bez zapisu Z. Po teście Z zostaje z nich 2,6–4 ekranów pikseli, z czego ok. 40% jest całkiem przezroczystych. Piksel drzewa kosztuje ok. 17 ns, a układ w najlepszym przypadku rysuje piksel w 3,8 ns. Wyłączanie po jednej rzeczy w `hh-5` pokazuje dlaczego:

| Drzewa | Klatka | Różnica |
| --- | --- | --- |
| bez mieszania | 80,9 ms | −17,3 |
| bez testu Z | 85,4 ms | −12,8 |
| bez zapisu koloru | 87,1 ms | −11,1 |
| bez tekstury | 93,9 ms | −4,3 |
| bez mgły | 98,3 ms | 0 |

Różnic nie można dodawać, bo części pracują równolegle. Prawdopodobna przyczyna reszty to krótkie odcinki: ok. 250 tys. na klatkę, średnio po 12 pikseli.

**Sprostowanie do [33](33-plan-d3d.md), D0.5.** Zapis tam to pierwsze 100 KB list z każdych 10 s, a wniosek brzmiał, że trójkąty zajmują 2–3% czasu układu. W Helicopter High to ok. 14%. Dlatego puste trójkąty mają znaczenie.

## 3. Plan

| Etap | Zmiana | Zysk układu | Obraz | Domyślnie |
| --- | --- | --- | --- | --- |
| 1 | Pomijanie pustych trójkątów (`dropempty`) | −1,7 do −3,4 ms (1,7–3,7%) | bez zmian ponad szum układu | tak, z samoczynnym usypianiem |
| 2, odrzucony | Drzewa testem alfa zamiast mieszania | −19 do −24 ms (20–24%) | postrzępione krawędzie | – |
| 3, odrzucony | Mniejsze mipmapy (LOD +0,5 albo +1) | −5,6 ms przy +0,5, −4 do −10 ms przy +1 | mniej ostry | – |

| Klatka | Pełna | Etap 1 | Etap 2 | Etapy 1 i 2 | LOD +1 |
| --- | --- | --- | --- | --- | --- |
| `hh-5` | 98,2 | 95,6 | 78,1 | nie mierzono | 90,6 |
| `hh-7` | 92,0 | 88,6 | 73,1 | 69,6 | 87,7 |
| `hh-4` | 106,0 (102,5 z `alphazero`) | 104,2 | 78,4 | 76,6 | 96,4 |

W `hh-4` opcja `alphazero` akurat spała, dlatego zysk etapu 2 liczony jest tam od 102,5 ms.

## 3a. Wyniki etapu 1 (27.12.2026)

Opcja `[new] dropempty` (`hal/empty.c`). Usuwa z list indeksowanych trójkąty, których wszystkie trzy wierzchołki leżą po tej samej stronie poza powierzchnią rysowania albo między dwoma sąsiednimi środkami pikseli. W Helicopterze prawie wszystkie są poza ekranem (24–40% trójkątów, a między pikselami 1–3%). W GTA III i Need for Speed III przeważają te drugie.

**Czy to bezpieczne**

| Sprawdzenie | Wynik |
| --- | --- |
| `EMPTYTST` u: 690 tys. losowych trójkątów, które filtr uznał za puste, wysłane do układu; 6 stanów, 16 i 32 bpp | **0 pikseli koloru, 0 zmian w buforze Z** |
| Próba kontrolna: trójkąty tuż za progiem filtra | rysują, czyli test wykrywa błąd |
| Osiem odtworzeń tej samej klatki Helicoptera, na przemian z pustymi i bez (`hh-4`, `hh-5`, dwa razy `hh-7`) | podział według opcji nie odstaje od 34 innych podziałów tych samych obrazów |
| Losowe strumienie na Macu (`make -C hal test`) | 200 tys. strumieni, znikają tylko puste trójkąty, reszta poleceń bez zmian |

- **Układ nigdy nie rysuje dwóch identycznych klatek (pewne):** dwa przebiegi tej samej listy różnią się o 150–380 pikseli z 786 tysięcy, także bez mieszania. Dlatego porównanie jest statystyczne.
- **Margines:** wierzchołek bliżej środka piksela niż 1/128 liczy się, jakby na nim leżał. Kosztuje to najwyżej 0,7% trójkątów.
- **Filtr nic nie robi** przy siatce, punktach, wygładzaniu krawędzi, antyaliasingu sceny, po zmianie celu albo bloku stanów w środku strumienia i w wywołaniach, które przycina `guard`.

**Zysk i koszt**

| Klatka | Trójkąty, z tego puste | Układ | Procesor (`TRIBENCH`) |
| --- | --- | --- | --- |
| GTA III, miasto | 19 513, 27% | 34,1 → **31,2 ms** (−8,5%) | +0,9 ms |
| GTA III, `klatka1` | 10 102, 26% | 45,5 → 44,4 ms (−2,5%) | nie mierzono |
| Helicopter High `hh-5` | 29 404, 26% | 98,2 → 95,6 ms (−2,6%) | +1,2 ms |
| Helicopter High `hh-4` | 26 144, 36% | 106,0 → 104,2 ms (−1,7%) | +0,7 ms |
| Adventure `cap0-6` | 9 459, 17% | 17,6 → 16,9 ms (−4,0%) | +0,4 ms |
| Need for Speed III | 5 181, 18% | 60,6 → 60,1 ms (−0,8%) | +0,3 ms |

GTA III, Adventure i Need for Speed III odtworzone są z białymi teksturami, więc procenty są przybliżone. Koszt procesora w Helicopterze zmierzono na innej klatce z tego samego nagrania.

- **Koszt przekroczył próg 0,3 ms** z planu. Sprawdzenie trójkąta zajmuje 70–90 ns, a krótsza lista oddaje tylko około połowy. Większość to odczyt wierzchołków z pamięci; tańsze sito przyspieszyło filtr o najwyżej 20%.
- **Dlatego opcja sama usypia**, osobno od `opaque` i `alphazero`: działa tylko wtedy, gdy w większości klatek hamuje układ i pustych jest ponad ok. 6%. Gdy śpi, sprawdza się znowu po 128 klatkach (p. 3b).

## 3b. Wyniki w grach (28.12.2026)

3DMark 2000, 1024×768×16, `m2kgames.py`, ustawienia domyślne i `z16=1`:

| Test | Bez opcji | Z opcją | Różnica |
| --- | --- | --- | --- |
| Helicopter Low | 31,97 ms | 31,71 ms | −0,8% |
| Helicopter Medium | 44,09 ms | 43,29 ms | −1,8% |
| **Helicopter High** | 99,13 ms (10,09 fps) | **95,57 ms (10,46 fps)** | **−3,6%** |
| Adventure Low | 35,38 ms | 35,30 ms | −0,2% |
| Adventure Medium | 38,68 ms | 38,14 ms | −1,4% |
| Adventure High | 43,01 ms | 42,08 ms | −2,2% |

Przy `maxq=1` i `texopaque=1` (ustawienia na Tecrze) Helicopter High skraca się z 99,2 do 95,2–95,3 ms; powtórzone przebiegi różnią się tam o najwyżej 0,2 ms. Pełny 3DMark 2000 z ustawieniami domyślnymi i `z16=1` daje **1709 punktów** (v0.2.6: 1689).

Pozostałe gry, na ustawieniach z Tecry:

| Gra | Bez opcji | Z opcją | Uwagi |
| --- | --- | --- | --- |
| Need for Speed III, postój | 25,4 / 25,4 ms | 25,0 / 25,0 ms | śpi przez 22–28% klatek |
| Need for Speed III, jazda | 24,7 / 24,8 ms | 24,8 ms | pustych 3%, więc śpi |
| GTA III, intro | 36,4 / 36,6 ms | 36,3 ms | zwykle limit gry 30 fps |
| GTA III, miasto | 52,7 / 56,7 ms | 47,1 / 54,5 / 54,1 ms | hamuje procesor, opcja śpi przez 94% klatek (przy `maxq=2` 93%); różnice robi losowy ruch uliczny |
| Half-Life: Uplink, Direct3D | 13,9 ms | 13,9 ms | 6 takich trójkątów na klatkę, limit gry 72 fps |
| Carmageddon 2 | 22,4 / 22,7 ms | 19,6 / 25,1 ms | nie używa list indeksowanych, filtr nie ma nic do roboty; różnice robi losowe ustawienie aut |

Half-Life i Carmageddon 2 zmierzono z pierwszą bramką.

- **Zysk 8,5% z odtworzonej klatki miasta GTA III nie przekłada się na grę (pewne):** `Flip` czeka tam na układ tylko 0,03 ms, więc krótsza praca układu nic nie daje.
- **Bramkę trzeba było poprawić dwa razy.** Ma poznać, czy hamuje układ:
  1. „Czy układ na końcu klatki jeszcze pracuje”: źle. Z opcją `kick` układ rusza w trakcie klatki i prawie zawsze jeszcze pracuje, więc w mieście GTA III filtr działał przez 20 i 46% klatek i tylko zabierał czas procesora.
  2. „Czy pokazanie klatki trwało ponad 0,3 ms”: za mało. Przy `maxq=2` procesor czeka na wolny bufor w `DrawPrimitives2`, a nie przy `Flip`, więc filtr przespał 43% klatek Helicopter High (97,3 ms).
  3. Teraz: czy układ rysuje jeszcze poprzednią klatkę, gdy procesor kończy następną (`kick_behind` w `hal/kick.c`), albo jak w punkcie 2. Jeśli tak jest mimo czynnego filtra, klatka trwa tyle, ile praca układu, i koszt filtra jej nie wydłuża. Test na Macu porównuje to z modelem kolejki w 2,1 mln klatek.
- **Obraz:** `EMPTYTST k`, 62 losowe klatki w 16 i 32 bpp, 38% trójkątów usuniętych: obraz i bufor Z identyczne w pierwszym przebiegu z opcją, a w powtórkach różniło się razem 8 pikseli i 1 punkt Z, czyli mniej niż zwykły szum układu. Kolejne 230 tys. pustych trójkątów wysłanych do układu nie narysowało nic.
- **Gry w oknie z Clipperem:** DirectDraw czeka tam na układ poza sterownikiem, więc filtr pewnie śpi także wtedy, gdy by pomógł (prawdopodobne, niemierzone).
- **Do obserwacji:** raz, po ok. 50 minutach testów pierwszej wersji, Windows zatrzymał się przy „Trwa zamykanie systemu” i potrzebny był twardy reset. Związku z opcją nie ustalono; filtr działa tylko w trakcie rysowania. Dwa następne zamknięcia, po 12 i 22 minutach pracy z poprawioną wersją, przeszły normalnie.

## 4. Dlaczego etapy 2 i 3 odpadły

- **Etap 2:** w `hh-5` zmienia 26% pikseli, a 1,8% wszystkich o więcej niż 32 stopnie z 255. Brzegi liści są ząbkowane, a cienkie gałęzie na tle nieba rzadsze.
- **Etap 3:** rozmywa wszystkie tekstury.

## 5. Czego nie warto

Klatka `hh-5`, o ile nie napisano inaczej. Różnice względem 98,2 ms.

| Pomysł | Wynik | Dlaczego nie |
| --- | --- | --- |
| Przycinanie trójkątów do ekranu | −0,4 ms; razem z etapem 1 gorzej niż sam etap 1 (96,7 zamiast 95,6) | nowe trójkąty kosztują tyle, ile oszczędzają |
| Najpierw samo Z nieprzezroczystych części drzew | +29,6 ms | drugie rysowanie drzew |
| Drzewa testem alfa (etap 2) z zapisem Z | 80,7 zamiast 78,1 ms | zapis Z kosztuje więcej, niż zasłania |
| Wyłączanie testu Z tam, gdzie nic nie zasłania | najwyżej ok. 1–1,5 ms (obliczone) | kwalifikuje się 3–15% mieszanych pikseli, a szukanie ich zajmuje procesor |
| Wyższy próg alfa (3/15) przy zachowanym mieszaniu | −1,1 ms | mały zysk za zmianę obrazu |
| Filtr najbliższego teksela, brak mgły dla drzew | −0,9 i 0 ms | mały zysk za zmianę obrazu |
| Wspólne krawędzie trójkątów | 0 ms | lista krótsza, ale układ nie zyskuje |
| Rezygnacja z drugiej tekstury | −0,9 ms | psuje obraz |
| Pominięcie Clear koloru | 0 ms | brak zysku |
| Bufor Z w innym miejscu pamięci | −1,4 ms przy adresach jak w grze | miejsce zajmują tekstury, a trzeba by zmienić przydział pamięci |
| Szybsza własna pętla trójkątów | odrzucona już w [46](46-plan-direct3d.md) p. 3i | tu hamuje układ, nie procesor |

Dwie hipotezy z tej analizy okazały się błędne:

- **„80–92% trójkątów drzew ma alfę 0 w wierzchołkach, więc można je pominąć”.** Klatka spadła do 56 ms, ale zniknęły widoczne drzewa. Alfa pochodzi tu z samej tekstury, a układ alfę wierzchołków pomija.
- **„`alphazero` śpi przez pierwszą połowę testu”.** To skutek przerw przy nagrywaniu. W zwykłym przebiegu nie śpi w Helicopterze wcale.

## 6. Czego nie zmierzono

- Gier w oknie.
- Położenia buforów w `FRAMEBENCH`: adres początku wzięty z [34](34-zplace.md).

## 7. Dane

`work/results/3dm/heli-1227/` (poza gitem): nagrania `hh-2.cap`…`hh-7.cap`, pamięć karty `hh.fb`, wyniki `hh-*.txt`, obrazy `hh-5f-00.png` (oryginał), `-04.png` (etap 2) i `-03.png` (LOD +1), a w `skrypty/` nagrywanie (`helicap.py`) i warianty. Warianty mierzy `tools/tecra/nfs3/framerun.py` pod strażnikiem `GPUWD.EXE`. Trzy pomiary na wariant różnią się o najwyżej 0,3 ms, a obraz dwóch takich samych przebiegów o ok. 200 pikseli. Osiem odtworzeń do porównania obrazu jest w `noise/`, a klatki innych gier w `work/results/3dm/empty/`.
