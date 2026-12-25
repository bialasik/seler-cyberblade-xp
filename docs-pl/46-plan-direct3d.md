# Direct3D: gdzie sterownik traci czas i plan poprawek

26.12.2026 · Tecra 8200 · 1023:9910 rew. 63h · Windows 98 SE · HAL `new` + oryginał 6.50.6046 · [wersja angielska](../docs/46-direct3d-plan.md)

**Stan:** analiza skończona, w HAL-u nic jeszcze nie zmieniono.

**Wniosek.** Gry dzielą się na trzy grupy i każdą hamuje co innego. Najwięcej jest do odzyskania tam, gdzie procesor i układ czekają na siebie nawzajem: oryginał
uruchamia układ dopiero po zbudowaniu całej klatki. W Carmageddonie 2 kosztuje to ok. 9 z 32 ms. W grach ograniczanych przez wypełnianie (Need for Speed III,
3DMark 2000) bez zmiany obrazu zostało 3–9%. Reguły są ogólne, żadna nie rozpoznaje gry.

## 1. Co ogranicza poszczególne gry

| Program | Klatka | Co ogranicza | Czas w sterowniku na klatkę |
| --- | --- | --- | --- |
| Need for Speed III, 1024×768×16, DirectX 5 | 34,2 ms start, 32,0 jazda | układ, zajęty w 99,5% | Flip 20,6–23,7 ms, `DrawPrimitives2` 1,8–2,9 |
| 3DMark 2000 Helicopter, trzy poziomy, DirectX 7 | 33 / 46 / 105 ms | układ, 99–100% | Flip 21 / 27 / 62, `DrawPrimitives2` 2,0 / 3,3 / 9,6 |
| 3DMark 2000 Adventure, trzy poziomy | 35 / 39 / 43 ms | układ; w High procesor jest tuż za nim | Flip 25 / 18 / 9, `DrawPrimitives2` 1,4 / 3,1 / 5,6 |
| GTA III, 640×480×16, DirectX 8 | 34 ms (limit 30 fps), w cięższych scenach 39–43 | procesor | `DrawPrimitives2` 6,5–7,1, w cięższych scenach 12,7 |
| Carmageddon 2 Demo, 640×480×16, DirectX 5 | 31,6 ms | **czekanie**: układ pracuje tylko przez 28% czasu | jedno `Blt` 9,6, pięć `Lock` 1,4, `DrawPrimitives2` 1,5 |
| Half-Life: Uplink, 640×480×16, DirectX 6 | mediana 14,0 ms (limit gry 72 fps) | limit gry | zwykle ok. 1; dziewięć małych `Blt` w 6 s trwało po 2–38 ms |

NFS3 z ustawieniami domyślnymi, pozostałe z `z16=1` i `maxq=1`. 3DMark mierzony samymi testami gier (`m2kgames.py`).

## 2. Punkty w sterowniku

| # | Co robi sterownik | Gdzie | Skutek | Pewność |
| --- | --- | --- | --- | --- |
| 1 | Lista rusza dopiero po zamknięciu, a zamyka ją Flip, `Blt`, `Lock` albo zapełnienie 3 MB. `DrawPrimitives2` umie uruchomić gotową listę przy wolnym układzie, ale w trakcie klatki żadna nie jest gotowa | 0xB00BE8D0 (zamknięcie), 0xB00BE9A4 (start), 0xB00F2140 | Układ stoi, gdy procesor buduje klatkę. Pierwsza synchronizacja czeka potem na całą jego pracę | pewne |
| 2 | `Blt` z pamięci systemowej (wgranie tekstury) opróżnia całą kolejkę, nie sprawdzając, czy układ używa celu | 0xB00BBD90 | Szarpnięcia przy dogrywaniu tekstur w grach DirectX 5–7. `texup` obejmuje tylko `TEXBLT` | pewne co do kodu; że małe `Blt` w Half-Life to tekstury, prawdopodobne |
| 3 | `Lock` przy D3D opróżnia całą kolejkę bez względu na powierzchnię | 0xB00B405E | Gry piszące wskaźniki po tylnym buforze czekają na układ w każdej klatce | pewne |
| 4 | Przy mieszaniu układ czyta i zapisuje cel także tam, gdzie alfa wynosi 0 | stan z gry | 3–4% czasu układu w Helicopterze | pewne, pomiar |
| 5 | Mieszanie zostaje włączone dla nieprzezroczystych tekstur | stan z gry | 5–9% czasu układu w NFS3, 0 w 3DMarku | pewne, [44](44-plan-nfs3-d3d.md) p. 4b |
| 6 | `DrawPrimitives2` sprawdza od nowa cały stan przy każdym wywołaniu i woła funkcję przez wskaźnik dla każdego trójkąta | 0xB00F2140, 0xB00E2AA0 | Ok. 6–10 µs na wywołanie i 0,15–0,45 µs na trójkąt, razem z naszymi opcjami | liczby orientacyjne (dopasowanie do zdarzeń) |
| 7 | `maxq` skraca kolejkę tylko po `Flip` | `trim_queue` w `hal/newhal.c` | Gry wyświetlające przez `Blt` (Half-Life) trzymają 3 listy w kolejce, więc obraz spóźnia się o ok. 3 klatki | pewne |
| 8 | W oknie Clear i EndScene czekają na układ | [03](03-analiza-sterownika-win98.md) punkt 8 | Procesor i układ nie pracują równolegle; opcja `e1` to usuwa, ale nie jest dokończona | pewne |

## 3. Plan

| Etap | Zmiana | Komu pomaga | Spodziewany zysk | Obraz |
| --- | --- | --- | --- | --- |
| 1 | Układ rusza w trakcie klatki (`kick`) | gry z `Lock` albo `Blt` co klatkę, gry ograniczane przez procesor | Carmageddon 2: 31,6 → ok. 23 ms (model) | bez zmian |
| 2 | `texup` także dla `Blt` | gry DirectX 5–7 dogrywające tekstury | szarpnięcia 2–38 ms znikają; średni fps prawie bez zmian | bez zmian |
| 3 | Test alfa > 0 przy mieszaniu | gry z dymem, drzewami, cząstkami | Helicopter −0,9 / −2,0 / −5,4 ms (3–4%) | bez zmian ponad szum układu |
| 4 | Bez mieszania dla nieprzezroczystych tekstur (krok 3b z [44](44-plan-nfs3-d3d.md)) | NFS3 i podobne | NFS3 −1,7 do −2,1 ms (5–9%) | praktycznie bez zmian |
| 5 | `maxq` także przy wyświetlaniu przez `Blt` | Half-Life i podobne | mniejsze opóźnienie, fps bez zmian | bez zmian |
| 6 | Tańszy `DrawPrimitives2`: najpierw pomiar, potem decyzja | GTA III, Half-Life | nieznany; górna granica w GTA III to 6–12 ms na klatkę | bez zmian |

Etapy 1 i 2 można wgrać razem, bo oba wymagają restartu Windows. 3DMark zyska głównie na etapie 3, czyli ok. 3–4% w Helicopterze i prawie nic w Adventure.

Punkt 3 nie ma własnego etapu: po etapie 1 `Lock` ma na co czekać dużo krócej, a pominięcie czekania byłoby niebezpieczne. Punkt 8 (okno) też zostaje na później,
bo żadna z mierzonych gier nie rysuje w oknie, a `e1` wymaga jeszcze prób z przełączaniem na DOS ([06](06-tryb-new.md)).

### Etap 1: układ rusza w trakcie klatki

- Po każdym `DrawPrimitives2`: gdy w pierścieniu nie ma zamkniętych list, w bieżącej jest co najmniej N bajtów, a układ jest wolny, zamknąć ją i uruchomić
  funkcjami oryginału. Oryginał sam tak robi, gdy bufor się zapełni, więc stan układu przechodzi między listami (pewne z kodu).
- **Nie uruchamiać, dopóki czeka zmiana obrazu** (0x2120 bit 2 = 0): start oryginału potrafi wtedy czekać do odświeżenia ekranu.
- **Najpierw rozliczyć `texup`,** potem zamykać listę, bo jego dziennik przypisuje tekstury do numeru listy.
- **Koszt:** w grze ograniczanej przez układ kolejka nie jest pusta, więc całość kończy się na porównaniu dwóch słów w RAM-ie. Rejestry czytać dopiero po
  przekroczeniu progu. Jedno uruchomienie to ok. 7 µs w układzie i 10 µs procesora. Próg dobrać pomiarem z 1, 4 i 16 KB.
- **Model** (zapis zdarzeń, praca układu rozłożona według długości poleceń): czekanie spada z ok. 11 do ok. 2 ms na klatkę, a próg prawie nie ma znaczenia.
  Sam etap 2 bez etapu 1 nic w Carmageddonie 2 nie da, bo czekanie przeniesie się z `Blt` na `Lock`.

### Etap 2: `texup` dla `Blt`

- Kopiować samemu tylko zwykłe wgranie: źródło w pamięci systemowej, cel to tekstura w karcie, ten sam format i rozmiar, bez klucza koloru. Reszta idzie przez oryginał.
- Reguły bezpieczeństwa są gotowe w `hal/texup.c`: czy cel jest w użyciu, w której liście i czy uruchomiona lista ma operację 2D za trójkątem.
- Dziś każde `Blt` unieważnia dziennik `texup`, więc etap poprawi też gry mieszające `Blt` i `TEXBLT`.
- `Lock` tekstury zostaje na później: program pisze wtedy do karty, kiedy chce, a to przy pracującym układzie grozi zawieszeniem ([07](07-opengl.md), przyczyna B).

### Etap 3: test alfa > 0

- Warunki: mieszanie `SRCALPHA` z `INVSRCALPHA` albo `ONE`, test alfa wyłączony przez grę, zapis Z i szablon wyłączone. Piksel z alfą 0 nic wtedy nie zmienia,
  niezależnie od tekstury, więc nie trzeba wiedzieć, co w niej jest.
- Wstawki w strumieniu poleceń i samoczynne usypianie są już w `hal/dp2.c` (opcja `opaque`). Trzeba dodać stany i osobny licznik opłacalności.

| Klatka 3DMarka | Dziś | Z testem alfa | Inne piksele wobec wzorca (powtórka bez zmian) |
| --- | --- | --- | --- |
| Helicopter Low | 30,46 ms | 29,57 ms | 80 (111) |
| Helicopter Medium | 49,02 ms | 46,98 ms | 206 (232) |
| Helicopter High | 125,69 ms | 120,13 ms | 498 (400) |
| Adventure Low | 40,95 ms | 40,77 ms | 61 (85) |
| Adventure Medium | 45,27 ms | 45,11 ms | 310 (245) |

W Helicopter High liczba dotyczy porównania z powtórką. NFS3 sama włącza test alfa, więc nic tu nie zyska.

### Etap 6: najpierw pomiar

Część kosztu `DrawPrimitives2` to sam zapis listy do pamięci AGP (588 MB/s), którego własny kod nie usunie. W Helicopter High to ok. 4 z 9,6 ms. Przed pisaniem czegokolwiek
odtworzyć na Tecrze te same wywołania z GTA III przez oryginał i przez próbną pętlę. Jeśli pętla nie będzie szybsza o co najmniej 30%, etap odpada.

## 4. Sprawdzanie

- **Testy na Macu** (`make -C hal test`): symulacja pierścienia list z etapem 1, te same losowe strumienie co dla `opaque` w etapie 3.
- **Na Tecrze po każdym etapie:** Carmageddon 2, GTA III, NFS3, Half-Life i oba testy gier 3DMarka, z opcją i bez niej. Do tego zrzuty, przełączenie na pulpit i z powrotem.
- **Zawieszenia:** etapy 1 i 2 zmieniają współbieżność, więc 60 s intro GTA III pod `D3DHANG.EXE` i pętla `GDISTRES` muszą przejść bez postoju.
- **Kryterium:** żadna gra nie zwalnia ponad rozrzut między przebiegami, a zysk różni się od tabeli najwyżej o jedną trzecią. Dopiero wtedy opcja może być domyślna.

## 5. Sprawdzone i odrzucone

Warianty klatek 3DMarka i NFS3 odtworzone w `FRAMEBENCH`:

| Pomysł | Wynik |
| --- | --- |
| Wycinanie pustych części tekstur (drzewa, dym) z trójkątów | Helicopter Medium 49,0 → 48,8–54,9 ms, NFS3 od −0,5 do +4,0 ms. Nowe krawędzie kosztują więcej niż oszczędzone piksele |
| Rysowanie od najbliższych | najwyżej ok. 2 ms w scenach 3DMarka, a wymagałoby zmiany kolejności z gry |
| Wyłączenie filtra trójliniowego, ditheringu, mgły | 0 ms w 3DMarku |
| Obracanie indeksów, żeby trójkąty dzieliły wierzchołki | 0–0,5 ms |
| Pominięcie Clear koloru | 1,7 ms w Adventure, ale sterownik nie wie, czy gra zamaluje cały ekran |

## 6. Narzędzia

- `python3 -I tools/tecra/nfs3/m2kgames.py NAZWA [-o opcja=wartość]`: same testy gier 3DMarka 2000, ok. 4 min; `-c` nagrywa klatki z teksturami.
- `python3 -I tools/tecra/nfs3/m2kframe.py KATALOG WZÓR -v 0,1,7`: klatka w wariantach dla `FRAMEBENCH.EXE`, z prawdziwymi teksturami (także z `nfsrun.py -t`).
- `python3 -I tools/tecra/nfs3/framerun.py KATALOG NAZWA [obraz=0,3]`: puszcza je na Tecrze pod strażnikiem i porównuje obrazy z pierwszym wariantem.
