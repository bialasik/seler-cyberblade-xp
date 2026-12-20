# CyberBlade XP 9910. Co naprawdę wysyła HAL 6046 z VertexBufEnable

19.12.2026 · Tecra 8200 · Win98 SE · Direct3D 7 · 640×480 RGB565

**Oryginalny HAL 6046 wysłał cztery pakiety 7FDx w pierwszej klatce
małych DrawPrimitive. Obraz był uszkodzony.** Druga klatka, już z
wierzchołkami w liście, wyglądała poprawnie. Nie potwierdziliśmy
działającego pobierania przez 7FDx ani sprzętowego T&L.

[Analiza stanu wejściowego i kontroli KY/KM](26-tnl-wybor-wierzcholka.md)
wyjaśnia wybór widocznego punktu. W H i J po klatce 234Ch i 2350h
opisują ostatnie 64 B z Flip. Geometria była w poprzednim odcinku.

## Metoda

Po [próbach bezpośrednich](24-tnl-pomiary-9910.md) sprawdzamy, czy
oryginalny HAL wysyła do karty opis 7FD0–7FD5. Do zbadania tej kwestii
wystarcza przechwycenie słów poleceń, bez wpisywania nowych wartości MMIO.

[D3DBENCH](../tools/tecra/bench/d3dbench.c) z [vbbench.h](../tools/tecra/bench/vbbench.h)
zapisuje zawartość list od Clear do zakończenia klatki. W każdej
konfiguracji używa tego samego FVF 1C4h, czyli gotowych współrzędnych
ekranowych XYZRHW, dwóch kolorów i pary UV. Jeden rekord zajmuje 32 B.
Aplikacja mierzy dwie klatki każdej odmiany. W drugiej czyta tylny
bufor i porównuje jego sumę FNV z odpowiednim wariantem z RAM.
Nie są to pomiary wydajności.

| Znaczniki pierwszej / drugiej klatki | Dane |
| --- | --- |
| 45 / 35 | DrawPrimitive z RAM |
| 46 / 36 | DrawIndexedPrimitive z RAM |
| 40 / 30 | VB z zapisem co klatkę |
| 41 / 31 | VB wypełniony wcześniej |
| 42 / 32 | zmiana VB między klatkami |
| 43 / 33 | indeksy, VB wypełniony wcześniej |
| 44 / 34 | indeksy, VB z zapisem co klatkę |

Sonda odczytuje stan przed i po CreateDevice, po inicjalizacji oraz po
pierwszej klatce każdej odmiany. W migawkach pola mają różne znaczenie.

- `active` to bit 3 w P+543h. Biblioteka 6046 odczytuje opcję przy inicjalizacji.
- `lists` to wartość B010D0F4. Przy zerze HAL korzysta z MMIO.
- `fetch` to migawka B010D134. Według dekompilacji DrawPrimitives2
  (B00F2140) zeruje to pole i może ustawić je ponownie dla powierzchni
  z niezerowym opisem pod +24h. Migawka po synchronizacji obejmuje
  również późniejsze wywołania. Nie jest dowodem użycia 7FDx.
- `DD0` i `DD1` od wersji użytej w pomiarze C pokazują słowo możliwości
  i wskaźnik tabeli buforów z P+FCh oraz P+1E0h, z krokiem 1CCh.
  W DRV 6046 publikacja wymaga bitu 3 w P+543h i zgaszonego bitu 18
  w G+56h. W DLL B00B337E wybór wydzielonego obszaru zależy również
  od flag powierzchni 00800000h i 00010000h oraz dostępnego miejsca.

## Duże partie

Warianty vb0 i vb1 wykonują 20 wywołań po 100 trójkątów na klatkę.
Wartość rejestru była nieobecna przed każdą próbą. Dla vb1 program
ustawiał ją na czas inicjalizacji, usuwał i sprawdzał brak przed rysowaniem.
Podział AGP mógł pozostać zmieniony po zamknięciu programu.

| Zapis | Tryb | active | Licznik × rozmiar listy | Pierwszy adres GPU puli VB |
| --- | --- | ---: | --- | --- |
| V19A | new | 0 | 4 × 3072 KiB | 0 |
| V19B | new | 1 | 3 × 960 KiB | F23C0000h |
| V19C | measure | 0 | 4 × 3072 KiB | 0 |
| V19D | measure | 1 | 3 × 2048 KiB | F2800000h |

**Każdy z czterech zapisów ma identyczną treść wszystkich 14 strumieni
poleceń** po pominięciu metadanych zawierających adresy buforów. Bez
indeksów w każdej klatce jest 2000 poleceń z trzema wierzchołkami.
Z indeksami 1000 z trzema i 1000 z jednym. Nie ma 7FD0. Sumy drugich
klatek to 99C98D78h i 17037D87h odpowiednio bez indeksów i z nimi.

W V19C → V19D P+543h zmienia się z 07h na 0Fh, DD0 z
006272D8h/0 na 00E272D8h/035F6408h. Publikacja tabeli nastąpiła.
Pierwszy Lock VB w V19D zwraca 834A67E4h, podczas gdy początek
wydzielonej puli ma adres liniowy CFBCB000h. Sam adres nie wyklucza
innego mapowania. W V19D po klatkach z RAM `fetch` wynosi 1, po
klatkach VB wynosi 0. Żaden z tych odczytów nie zastępuje analizy listy.

## Przełom w małych partiach

`sb0` i `sb1` wykonują po cztery wywołania na klatkę, po dwa trójkąty.
Zmieniają się też rozmiar całej sceny i sposób jej grupowania, dlatego
nie wyznaczamy progu liczby wierzchołków. V19G i V19H mają odczyt
obrazu drugiej klatki, V19I i V19J obu klatek. Wcześniejszy V19E
przerwano w kontroli, ponieważ limit obejmował także odczyt obrazu przez
CPU. W V19I samo czytanie zajęło ok. 230 ms. Test sprawdza teraz czas
po powrocie z funkcji, odejmując tę pętlę. Nie przerwie zablokowanego HAL.

**Włączenie opcji zmieniło tylko jeden z 14 strumieni V19G → V19H.**
To znacznik 45, pierwsza klatka DrawPrimitive z RAM. Pierwsze 68 i ostatnie
16 słów są wspólne. Środek zmalał ze 132 do 60 DWORD. V19I i V19J
powtórzyły te same strumienie dla znaczników 45 i 35 mimo dodatkowego
odczytu. Wartości poniżej pochodzą z zapisu poleceń, numeracja od zera.

| Początek w 45 | Adres GPU z 7FD1 i 7FD2 | Przesunięcie w puli |
| ---: | --- | ---: |
| 68 | F2800000h | 0 |
| 83 | F28000C0h | 192 B |
| 98 | F2800180h | 384 B |
| 113 | F2800240h | 576 B |

Pierwszy pakiet zajmuje 15 DWORD.

```text
7FD0440B 7FD10000 7FD2F280 7FD33210 7FD40004 7FD50000
FFE88081 FFC3E020 00000000 00000001 00000002 00000003
00000004 00000005 7FD04210
```

Dalsze pakiety zmieniają wyłącznie adres. Krok 32 B, pięć wybranych
pól z mapą 43210h, sześć indeksów od 0 do 5. Rozstaw adresów zgadza się
z 6 × 32 B. Obserwacja pasuje do kopiowania danych małego DrawPrimitive
do wewnętrznego bufora. Nie ustaliliśmy, który komponent wykonał kopię.
Sama nazwa funkcji API nie określa drogi danych w DP2.

## Obraz rozstrzyga

| Zapis, znacznik | Droga | Suma FNV obrazu | Piksel (0,0) | XYZ po pierwszej klatce |
| --- | --- | --- | --- | --- |
| I, 45 | bezpośrednia | 8AADB8A4 | 2188 | 43BA0000 435A0000 3D8F5C29 |
| I, 35 | bezpośrednia | 8AADB8A4 | 2188 | bez migawki |
| J, 45 | cztery pakiety 7FDx | 82BE9068 | 07FF | 7FD50000 FFE88081 FFC3E020 |
| J, 35 | bezpośrednia | 8AADB8A4 | 2188 | bez migawki |

W I obie klatki są identyczne, 440 pikseli różni się od tła.
W J sonda odczytała każdą klatkę przed Flip i po porównaniu w RAM wykazała
**256 705 różnic na 307 200 pikseli (83,6%)**. Porównanie jest
wewnątrz J, zgodność J35 z I35 wynika z sumy i identycznej listy.
W historycznym J pole `bg` oznacza kolor rogu, a `pixels=194301`
liczbę pikseli innych niż róg. Róg sam jest uszkodzony. W źródle
pola nazywają się już `corner` i `unlike_corner`. Po wykryciu różnicy
program zakończył się kodem 1, HRESULT 0. Nie przeszedł do innych odmian.

W J po 45 odczyt 281Ch nadal daje 00084681h jak przed rysowaniem.
W 2A00–2A08 są słowa 5–7 pakietu, a w 2A1C i 2A20 indeksy 0 i 1.
Jest to dokładnie pięć kolejnych słów od pozycji 5, zgodnie z F5.
Ten sam układ wystąpił w H. W kontroli I komenda zmienia się na
00088081h, a XYZ odpowiada ostatniemu trójkątowi (372,218,0,07).
W J kolejne 15-słowowe pakiety pasują do długości trzech bezpośrednich
rekordów po pięć pól. Wynik wzmacnia model z dokumentu 24. Wniosek
nie zależy już wyłącznie od sposobu zbudowania list przez własną sondę.

## Granice wniosku

- Potwierdzono emisję 7FDx przez 6046 i niepoprawne rysowanie w tym
  konkretnym przypadku na 9910 rev. 63h. Nie potwierdzono działającego
  pobierania. Nie badano ruchu na magistrali.
- Wcześniejsze porównanie czasów z włączoną opcją nie mówi, które klatki
  zawierały 7FDx. Test sprawdzający wyłącznie drugą lub ostatnią klatkę
  mógł przeoczyć uszkodzenie pierwszej. Nie przypisujemy automatycznie
  starych zastojów do tego samego mechanizmu.
- Nie stosować 7FDx w ICD. Brak podstaw, by w tym stanie próbować
  przez nie viewportu, macierzy lub oświetlenia. Badane dane były
  już przekształcone. Fizyczna obecność T&L pozostaje nierozstrzygnięta.
- Następne pytanie dotyczy wejścia parsera. Wystarczy porównać
  stan przed pierwszą klatką w poprawnym śladzie 7FDx, jeśli taki
  się znajdzie. Szczególnie istotne są 2818h, 281Ch i pozycja
  pierwszej komendy względem opisu. Nie zmieniać w ciemno bitów MMIO.

## Powtarzalność

Logi i surowe TCAP w `work/results/tnl/1219`. Wersja EXE z I i J ma SHA-256
`a17f0b66207112fd6a9237d655b57eb9ea930383877e4ff8792e3c692b471f8d`.
[Dekoder](../tools/tecra/capdec.py) rozpoznaje zaobserwowany krótki
wariant 6046 jako `vbtri`. To nazwa zapisu emitera. Nie zakłada,
że karta go poprawnie zdekodowała.

```sh
python3 -I tools/tecra/capdec.py work/results/tnl/1219/V19J.BIN --dump 45
python3 -I tools/tecra/capdec.py work/results/tnl/1219/V19J.BIN --dump 35
```

## Stan stanowiska po pomiarach

Po teście J niezależny odczyt `vbcheck` przed i po restarcie zwrócił
ERROR_FILE_NOT_FOUND dla VertexBufEnable. Przywrócony HAL.INI jest
identyczny bajt po bajcie z kopią. Agent po restarcie fa38d873 pokazał
tryb new, a VBTRACE K8 poprawne K0 → K8 → K0. GLBENCH k użył
CyberBlade XP (tridgl), zakończył się kodem 0. TRIDGL.LOG z tego procesu
potwierdza cztery bufory po 3072 KiB, maskę wolnych 0Ch, odcinki ICD
F2600000h i F2900000h oraz 121 uruchomień bez przekroczenia limitu.
Nie zmieniono zainstalowanych DLL ani zegarów.
