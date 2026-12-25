# GTA III: zacięcia po 5 sekund i dogrywanie tekstur

25.12.2026 · Tecra 8200 · 1023:9910 rew. 63h · Windows 98 SE · HAL `new` + oryginał 6.50.6046 · [wersja angielska](../docs/45-gta3-stalls.md)

**Stan:** zacięcia po 5 sekund usunięte i sprawdzone na Tecrze (`[new] guard`, domyślnie włączona): 0 postojów w intro zamiast 6. Krótsze szarpnięcia przy
dogrywaniu tekstur mają inną przyczynę (p. 4) i nie są jeszcze poprawione.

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

## 4. Druga przyczyna: szarpnięcia przy dogrywaniu tekstur (niepoprawiona)

W czasie biegu 23 takie klatki w 21 s, w jednej ze scen intro 16 w 8 s, po 58–82 ms zamiast 34. Gry DirectX 7 i 8 wgrywają tekstury poleceniem `TEXBLT` w
strumieniu `DrawPrimitives2`. Oryginał zamyka wtedy listę, czeka na poprzednią klatkę, uruchamia narysowaną część bieżącej, czeka i na nią, a dopiero potem kopiuje
procesorem. W pomiarze jedno wywołanie trwało do 47 ms; podział na czekanie i kopiowanie nie jest jeszcze zmierzony. NFS3 używa `Blt` i tego nie widać.

Pomysł: HAL kopiuje teksturę sam, bez czekania, gdy pamięci celu nie używa żadna lista w toku. W innym razie zostaje droga oryginału.

- **Kiedy lista jest skończona:** oryginał uruchamia każdą listę dopiero przy bezczynnym układzie (pewne, wszystkie trzy miejsca w kodzie). W toku jest więc
  najwyżej jedna uruchomiona lista i te, które czekają.
- **Kto używa pamięci:** numer ostatniej listy dla każdej strony 4 KB, wpisywany przy ustawianiu tekstury. Obejmuje to też pamięć po zniszczonych teksturach.
- **Ryzyko:** operacja 2D zaraz za trójkątem zatrzymuje układ, gdy procesor pisze do pamięci karty ([07](07-opengl.md), przyczyna B). Czyszczenie ekranu na
  początku listy jest bezpieczne, bo układ jest wtedy bezczynny. Gdy w liście w toku jest czyszczenie albo kopia za trójkątem, zostaje droga oryginału.
- **Tylko zwykłe formaty** (8, 16 i 32 bity) z pamięci systemowej; DXT, mapy sześcienne i kopie w pamięci karty robi oryginał.

## 5. Co ogranicza GTA III (640×480×16, `z16`, `maxq`, `opaque`)

| | Wartość |
|---|---|
| Klatka | 39–43 ms (23–26 fps) |
| `DrawPrimitives2` | 12,7–12,9 ms, 52–117 wywołań |
| Reszta gry na procesorze | 26–30 ms |
| Wierzchołki na klatkę | 32–39 tys. |
| Układ zajęty | 88–96%, ale kolejka pusta |

Grę ogranicza procesor, inaczej niż NFS3. `opaque` nie znalazła tu nic do zmiany, więc krok 3b nic by tej grze nie dał, a jego koszt musi być bliski zera
([44](44-plan-nfs3-d3d.md) p. 4c).

## 6. Narzędzia

- `python3 -I tools/tecra/gta3/gtarun.py NAZWA [-s SEK] [-o opcja=wartość]`: gra od startu przez intro pod `D3DHANG.EXE`; wyniki w `work/results/gta3/`.
- `python3 -I tools/tecra/gta3/hanglist.py`: rozbiór list komend zapisanych w czasie postoju.
