# GTA III: zacięcia po 5 sekund i dogrywanie tekstur

25.12.2026 · Tecra 8200 · 1023:9910 rew. 63h · Windows 98 SE · HAL `new` + oryginał 6.50.6046 · [wersja angielska](../docs/45-gta3-stalls.md)

**Stan:** zacięcia po 5 sekund usunięte i sprawdzone na Tecrze (`[new] guard`, domyślnie włączona): 0 postojów w intro zamiast 6. Krótsze szarpnięcia przy
dogrywaniu tekstur usuwa `[new] texup=2` (p. 4, domyślnie włączona po v0.2.3): 0 zamiast 19 w 8 s. Dłuższa jazda po mieście nie była sprawdzona.

## 1. Objaw

Gra staje co kilka sekund na kilka sekund, najmocniej w filmie otwierającym. `D3DHANG.EXE` (obserwator, tylko odczyt) naliczył w intro 6 postojów układu, razem
47,6 s z 63 s.

## 2. Przyczyna zacięć (pewne)

- HAL zgłasza zakres współrzędnych (guard band) −2048…+2047. DirectX przycina do niego tylko wierzchołki, które sam przekształca. Wierzchołków gotowych
  (XYZRHW), które gra podaje od razu we współrzędnych ekranu, nie rusza.
- GTA III rysuje tak chmury. Ich trójkąty sięgają x = 2057, 2420, a nawet 3812.
- **Układ staje na trójkącie, którego wierzchołek ma x od ok. 2056.** Przy 2049 jeszcze rysuje. Kierunki w lewo, w górę i w dół nie były próbowane.
- Oryginał czeka ok. 5 s i resetuje silnik. Po resecie uruchamia listę o błędnej długości (0x234C = 0xFFFFE000) z resztkami bufora, co często daje drugi
  postój, 5–15 s.
- Rejestry w czasie postoju: 0x2120 = 4, 0x2370 = 0x100, 0x281C = 0x88081.

Próby `FRAMEBENCH` na liście zapisanej w czasie postoju, pod strażnikiem `GPUWD.EXE`:

| Lista | Wynik |
|---|---|
| jak w grze | postój |
| jak w grze, bez zmian palety | postój |
| x przycięte do 2047, z paletami i bez | 2,28 ms, obraz poprawny |
| prawy brzeg 2046, 2047, 2048, 2049 | rysuje |
| prawy brzeg 2056 | postój |

Paleta tekstur i kolejność poleceń 2D i 3D, podejrzewane po doświadczeniach z OpenGL ([07](07-opengl.md)), są tu niewinne.

## 3. Poprawka: opcja `guard`

`dp2_guard` w `hal/dp2.c` przegląda wierzchołki każdego `DrawPrimitives2`. Trójkąty i odcinki wychodzące poza −2048…+2047 przycina, a oryginał dostaje poprawioną
kopię poleceń. Reguła jest ogólna, bez rozpoznawania gry.

- **Obraz:** przycinana jest tylko część daleko poza ekranem (cel rysowania ma najwyżej 2048 pikseli). Z i kolory są liczone liniowo, tekstury z perspektywą.
  Trójkąty w zakresie zostają bez zmian i w tej samej kolejności.
- **Koszt:** 12 ns na wierzchołek (zmierzone), czyli ok. 0,36 ms na klatkę w GTA III (30 tys. wierzchołków, 1% klatki). Całą tablicę przegląda tylko wtedy, gdy
  polecenia używają co najmniej tylu wierzchołków, ile ich w niej jest.
- **Domyślnie włączona**, bo usuwa zawieszenie układu; `guard=0` w `[new]` przywraca zachowanie oryginału.
- **Nie obejmuje:** wierzchołków w pamięci karty i AGP (odczyt procesorem za wolny; HAL ich nie używa przy `VertexBufEnable`=0), poleceń nieznanych i takich, które
  po przycięciu nie mieszczą się w 64 KB. Te ostatnie liczy zdarzenie `GUARD` („niepoprawione”).
- Wywołanie z przyciętym trójkątem nie przechodzi przez `opaque`.

`make -C hal test` sprawdza 150 tysięcy losowych strumieni: nic nie wychodzi poza zakres, pole, położenie, Z, kolory i tekstury przyciętych trójkątów zgadzają się z
niezależnym rachunkiem, a uszkodzone strumienie niczego nie psują. Test wykrywa 14 z 14 celowo wprowadzonych błędów. W trakcie pracy wykrył też dwa
prawdziwe: nieskończoną pętlę przy nieznanym poleceniu za przyciętym trójkątem i złe wyrównanie po pustym poleceniu z wierzchołkami.

**Wyniki na Tecrze** (25.12.2026, HAL `d89eefa8d25948f1`, `z16`, `maxq` i `opaque` włączone):

| Próba | Bez `guard` | Z `guard` |
|---|---|---|
| GTA III, intro 60 s: postoje układu | 6, razem 47,6 s | 0 |
| GTA III, scena z zacięciem, 10 s | gra stoi | 28,1 fps, najdłuższa klatka 67 ms; 206 przyciętych trójkątów, 0 niepoprawionych wywołań |
| NFS3 1024×768×16, start wyścigu | 28,1 ms | 28,3 ms |
| NFS3 1024×768×16, jazda | 26,9 ms | 27,0 ms |
| 3DMark 2000 | 1664 punkty (sterownik sprzed zmiany) | 1662 punkty |

`tecractl.py stats` pokazuje grupę `guard` z poprzedniego uruchomienia gry: lista grup jest publikowana przy `DriverInit`, a opcja czytana przy pierwszym
kontekście D3D.

## 4. Druga przyczyna: szarpnięcia przy dogrywaniu tekstur (opcja `texup`)

W jednej ze scen intro 16–19 klatek w 8 s trwało po 58–83 ms zamiast 34. Gry DirectX 7 i 8 wgrywają tekstury poleceniem `TEXBLT` w strumieniu
`DrawPrimitives2`. Oryginał zamyka wtedy listę, czeka na poprzednią klatkę, uruchamia narysowaną część bieżącej, czeka i na nią, a dopiero potem kopiuje
procesorem. Jedno wywołanie trwało do 47 ms. NFS3 używa `Blt` i tego nie widać.

**Poprawka:** `hal/texup.c` kopiuje teksturę sam i wyjmuje polecenie ze strumienia (źródło 0, które oryginał pomija), gdy pamięci celu nie używa bieżąca ani
czekająca lista. W innym razie, a także dla DXT, map sześciennych, kopii w pamięci karty i nietypowych formatów, zostaje droga oryginału.

- `texup=1`: kopia dopiero, gdy układ skończy uruchomioną listę (bez zamykania bieżącej).
- `texup=2`: także w trakcie rysowania, gdy uruchomiona lista celu nie używa.

**Dlaczego to jest bezpieczne:**

- **Kiedy lista jest skończona:** oryginał uruchamia każdą listę dopiero przy bezczynnym układzie (pewne, wszystkie trzy miejsca w kodzie). W toku jest więc
  najwyżej jedna uruchomiona lista i te, które czekają.
- **Kto używa pamięci:** każde ustawienie tekstury dopisuje jej uchwyt do dziennika. Przed kopią i przed każdym `CreateSurfaceEx` (jedyne miejsce, w którym
  oryginał zmienia tablicę tekstur) dziennik rozlicza się na zakresy adresów z numerem ostatniej listy. Obejmuje to pamięć po zniszczonych teksturach.
- **Zapis w trakcie rysowania:** operacja 2D zaraz za trójkątem potrafi zatrzymać układ, gdy procesor pisze do pamięci karty ([07](07-opengl.md), przyczyna B).
  Gdy uruchomiona lista ma czyszczenie albo kopię za trójkątem, `texup=2` czeka jak `texup=1`.
- **Pamięć podręczna tekstur:** sami nie piszemy do tekstury ustawionej w bieżącej liście, więc układ czyta ją od nowa tak samo jak po kopii oryginału.
- **Gdy coś jest niewiadome** (drugi kontekst, rysowanie do tekstury, `Blt`, blok stanów, nieznane polecenie): wszystko do bieżącej listy uznajemy za używane.

**Koszt** (różnica czasu `DrawPrimitives2` w tej samej scenie, `dp2cost.py`):

| Gra | Na wywołanie | Na klatkę |
|---|---|---|
| NFS3 (nic nie dogrywa) | 0,3 µs | 0,06 ms |
| GTA III | 15,8 µs (małe 1,3 µs, duże 24 µs) | 0,33 ms z 34 |

Pierwsza wersja kosztowała 2–54 µs na wywołanie. Pomogły: dziennik zamiast wpisów w tablicach w trakcie rysowania (pamięć Tecry oddaje niewczytaną linię po
ok. 0,3 µs), jeden przegląd strumienia wspólny z `guard` i tablica długości poleceń zamiast `switch`. Dopóki gra nie wyśle pierwszego `TEXBLT`, tekstury nie są
śledzone. Uwaga na przyszłość: HAL nie ma CRT, więc `memcpy` czterech bajtów to wywołanie funkcji, a w pętli przeglądu podwajało to jej czas.

`make -C hal test` symuluje 9 tysięcy gier: pierścień list, układ rysujący z opóźnieniem, niszczenie i tworzenie tekstur w tej samej pamięci. Każdy trójkąt sprawdza,
czy widzi teksturę w kolejności gry. Test wykrywa 43 z 44 celowo wprowadzonych błędów, a ostatni tylko zmniejsza liczbę własnych kopii.

**Wyniki na Tecrze** (25.12.2026, HAL `09577a48d68268d2`; GTA III 640×480×16, 8 s tej samej sceny intro; kolumna `texup=1` z pierwszej wersji, `9ad9286cbc0e4e62`):

| | `texup=0` | `texup=1` | `texup=2` |
|---|---|---|---|
| Szarpnięcia (ponad 1,7 zwykłej klatki) | 19 | 1 | 0 |
| Klatka średnio | 37,3 ms | 35,3 ms | 34,0 ms (gra ma limit 30 fps) |
| Najdłuższa klatka | 83,6 ms | 71,2 ms | 46,0 ms |
| `DrawPrimitives2` na klatkę | 10,7 ms | 8,5 ms | 6,5 ms |
| Kopie własne / oryginału | – | 142 / 4 | 143 / 0 |
| Czekanie na układ | – | 496 ms | 0 |
| Postoje układu, 60 s intro | nie mierzone | 0 | 0 |

W dalszej części intra (konwój na moście) zacięcia wracały do 26.12.2026: jedna kopia oddana oryginałowi pociągała następne ([46](46-plan-direct3d.md) p. 3g). Po poprawce oryginał robi 1 z 328 kopii.

NFS3 1024×768×16 z `texup=2`: start wyścigu 27,8 ms, jazda 25,6 ms (bez zmian w granicach szumu). 3DMark 2000: 1662 punkty (bez opcji też 1662).

**Wartość domyślna** (decyzja użytkownika z 25.12.2026): `texup=2`. Porównanie dziesięciu przebiegów 3DMarka 2000:

| | Bez `texup` | `texup=2` |
|---|---|---|
| Wynik, `maxq=1` | 1662 (te same pozostałe opcje) | 1662, 1662 |
| Wynik, `maxq=0` | 1668 (wszystkie opcje wyłączone) | 1668, 1668 |
| Wynik, `maxq=2` | nie mierzone | 1668 |
| 32MB Texture, `maxq=1` | 65,0–65,2 fps (4 przebiegi) | 64,6 i 64,8 fps |

Pozostałe testy różnią się o najwyżej 0,1 fps. Nie wiadomo, czy 3DMark w ogóle wysyła `TEXBLT`; jeśli nie, mierzy tylko koszt w grach, które z opcji nie korzystają.

## 5. Co ogranicza GTA III (640×480×16, `z16`, `maxq`, `opaque`)

| | Wartość |
|---|---|
| Klatka | 39–43 ms (23–26 fps) |
| `DrawPrimitives2` | 12,7–12,9 ms, 52–117 wywołań |
| Reszta gry na procesorze | 26–30 ms |
| Wierzchołki na klatkę | 32–39 tys. |
| Układ zajęty | 88–96%, ale kolejka pusta |

Grę ogranicza procesor, inaczej niż NFS3 (tak jest w pierwszych 42 s intra; pomiary w samej grze: [46](46-plan-direct3d.md) p. 3h). `opaque` nie znalazła tu nic do zmiany, więc krok 3b nic by tej grze nie dał, a jego koszt musi być bliski zera
([44](44-plan-nfs3-d3d.md) p. 4c).

## 6. Narzędzia

- `python3 -I tools/tecra/gta3/gtarun.py NAZWA [-s SEK] [-o opcja=wartość]`: gra od startu przez intro pod `D3DHANG.EXE`; wyniki w `work/results/gta3/`.
- `python3 -I tools/tecra/gta3/gtarun.py NAZWA -s 8 -p 3 -o texup=2`: zamiast pilnowania postojów klatki w tej samej scenie intro; wyniki w
  `work/results/nfs3/gta-NAZWA.udp`.
- `python3 -I tools/tecra/nfs3/dp2cost.py BEZ Z`: koszt opcji na wywołanie `DrawPrimitives2` z dwóch takich zapisów.
- `python3 -I tools/tecra/gta3/hanglist.py`: rozbiór list komend zapisanych w czasie postoju.
