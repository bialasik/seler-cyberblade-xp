# Co pokazuje 2A00h i jak 9910 przyjął opis 7FDx

19.12.2026 · Tecra 8200 · 1023:9910 rev. 63h · Windows 98 SE · HAL 6046

**W badanych trójkątach karta pokazuje w 2A00–08h i 2A40–48h XYZ
górnego wierzchołka. Przy płaskiej górze wybiera lewy.**
Reguła wyjaśnia, dlaczego w [próbach D1–G](24-tnl-pomiary-9910.md)
widać było słowa z różnych miejsc opisu. Można przewidzieć ich położenie
ze stanu sprzed próby i samej listy, bez odczytu bufora wierzchołków.
To mocny argument za interpretacją opisu jako danych bezpośrednich.
Fizyczna obecność T&L na 9910 pozostaje otwarta.

**Dalsze pomiary.** [Dokument 30](30-tnl-pamiec-komendy-i-odrzucanie.md)
rozróżnia kontynuację 8000h i 4600h na zwykłych wierzchołkach. Wyjaśnia
też, dlaczego po odrzuceniu trójkąta można odczytać nowe XYZ i stare RHW.

## Kontrola na sprzęcie

[VBTRACE](../tools/tecra/bench/vbtrace.c) w trybach KY i KM rysuje
zwykłe zielone trójkąty F5 do powierzchni 64×64 RGB565 poza ekranem.
W każdej serii K0 na początku i na końcu. Nie wysyłaliśmy ponownie
7FDx. Bez VertexBufEnable, zmian zegarów i instalacji sterownika.

| Seria | Punkty w pikselach przed permutacją | Widoczne XY | Zielone piksele |
| --- | --- | --- | ---: |
| Y3 | (8,8), (48,28), (8,48) | (8,8) | 800 |
| YM | (48,8), (8,28), (48,48) | (48,8) | 800 |
| Y2 | (8,8), (48,8), (8,48) | (8,8) | 820 |
| YU | (8,8 + 2⁻²⁰), (48,8), (8,48) | (48,8) | 780 |
| YQ | Y2, potem wymiana 4600h z nowym (48,48) | (48,8) | 1600 |

W pierwszych czterech wierszach każda z sześciu permutacji dała
identyczny obraz w swojej grupie. YM rozdziela minimum X od minimum Y.
W YQ zamieniliśmy miejscami drugi i trzeci punkt pierwszego trójkąta.
W drugim trójkącie (48,8) trafił raz do S0, raz pozostał w S2.
W obu przypadkach odczyt wskazał właśnie ten punkt. Porównanie pięciu
pól z listą i obu kopii XYZ oraz pełnych masek obrazu przeszło dla
26 prób. Cztery dodatkowe K0 dały poprawne obrazy.

**Znaczenie dla ICD.** Y2 → YU zmienia tylko jedno słowo wierzchołka
z 41000000h na 41000001h. Znika dokładnie 40 pikseli w wierszu 8,
od X=8 do X=47. Wystarczył jeden krok float32. Przy przyspieszaniu
[viewportu](../gl/hwtri.c) warto sprawdzać dokładnie poziome krawędzie
oraz sąsiednie wartości float po przesunięciu o pół piksela. Porównanie
współrzędnych z tolerancją 0,001 piksela przepuściłoby tę zmianę.
Pomiar dotyczy wejścia do układu. Nie zaobserwowaliśmy tu błędu Mesy.

## Prognoza dla wcześniej zebranych śladów

Model dobrany na śladach D1–G i sprawdzony na normalnych współrzędnych
w KY/KM działa następująco.

1. Z 2818h **przed** listą wylicz szerokość rekordu jako dwa słowa XY
   plus liczba jedynek w bitach 8–15. Od pierwszego 7FD0 podziel dane
   na trzy rekordy tej szerokości, uwzględniając dopełnienie.
2. Wybierz leksykograficzne minimum (Y,X) na surowych słowach int32.
   Odczytaj XYZ z początku wybranego rekordu.
3. Porównaj bit po bicie z obydwoma odczytami XYZ po liście.

| Próba | Szerokość | Trzy słowa z pozycji Y | Rekord od 0 | Offset XYZ w DWORD | Zgodne próby |
| --- | ---: | --- | ---: | ---: | ---: |
| D1 | 5 | 7FD10000 FFE88081 00000000 | 1 | 5 | 4/4 |
| D7 | 7 | 7FD10000 00000000 00000001 | 1 | 7 | 5/5 |
| D8 | 8 | 7FD10000 00000001 00000000 | 2 | 16 | 4/4 |
| E8 | 8 | 7FD10000 7FD63F80 7FD60000 | 0 | 0 | 4/4 |
| G | 8 | 7FD10000 7FD63F80 7FD60000 | 0 | 0 | 4/4 |

W D7 i D8 identyczna lista daje różne wyniki zgodnie z poprzednim
formatem. W D1 kluczowy jest bit znaku FFE88081h. Wiele tych wzorców
to NaN jako float32. Reguła int32 opisuje obserwacje. Nie znamy
implementacji komparatora ani reguły dla dwóch ujemnych Y. 21 powtórzeń
obejmuje pięć układów danych, nie są to niezależne testy wszystkich bitów.

**Granica modelu.** W całej serii 21 odczytów 2A1Ch i 2A20h wynoszą
3F800000h i 0007FFFFh. Para nigdy nie zgadza się z przewidywanymi
słowami 3 i 4 rekordu. Prognoza obejmuje tutaj XYZ. Sam odczyt
2A00h nie dowodzi ukończenia trójkąta. W tych próbach obraz pozostał pusty.

## Oryginalny HAL 6046

[Analiza TCAP i logów](../tools/tecra/vbhal.py) obejmuje A–D oraz G–J
z [dokumentu 25](25-tnl-vertexbufenable-6046.md). Dla zwykłych list
odtwarzamy ostatni trójkąt z poleceń 8000h i 4600h zgodnie z
[mapą gniazd](08-rejestry-3d.md). W **48/48** migawkach po takich
klatkach zgadzają się 2818h, 281Ch oraz XYZ, RHW i kolor wybranego
punktu. D3DBENCH czytał tylko pierwszą kopię XYZ.

W ośmiu uruchomieniach 2818h, 281Ch i odczytywane pola 2Axx pozostały
takie same przed CreateDevice, po nim i przed rysowaniem. W przejściach
A→B, B→C, C→D, G→H, H→I, I→J stan wejściowy F5, komenda i widoczny
punkt pasują do końca ostatniej listy poprzedniego procesu. Między D i G
była przerwana próba E, dlatego pomijamy to przejście.

G34 i I34 kończą się komendą 00084681h. Po wymianie gniazd trójkąt
ma S0=(302,124), S1=(302,134), S2=(292,134). H i J zaczynają z tym
samym widocznym (302,124) i tą samą komendą. W obu po 45 nadal jest
00084681h. Przy podziale każdego pakietu na grupy po pięć słów
model przewiduje środkowy rekord. Pasuje komplet pięciu pól
`7FD50000 FFE88081 FFC3E020 00000000 00000001`.

Dwie interpretacje dają ten sam wynik. Dla trzech nowych rekordów A,B,C
najniższe Y w sensie liczbowym ma B. Gdyby powtarzała się wymiana
4600h, po A,B,C gniazda zawierałyby B,C,stare S2 i znów wygrałby B.
Nie wiemy, czy układ rzeczywiście powtarza polecenie ani czy zachował
S2 między procesami. H i J nie rozróżniają tych możliwości. Nie można
przypisać 83,6% różnic obrazu przyczynie wyłącznie na podstawie 281Ch.

## Gdzie kończy się lista z geometrią

| Znacznik 45 | Odcinki niepuste w bajtach | 234Ch po klatce | 2350h po klatce |
| --- | --- | --- | --- |
| G | 864 | 000D6000 | F2300000 |
| H | 512 + 64 | 0000E000 | F2400000 |
| I | 800 + 64 | 0000E000 | F2600000 |
| J | 512 + 64 | 0000E000 | F2400000 |

We wszystkich 50 migawkach 234Ch i 2350h pasują do długości i adresu
**ostatniego niepustego odcinka**. W H i J pierwszy kończy się dokładnie
na terminatorze czwartego pakietu. Drugi zawiera osiem NOP, zapis 216Ch,
klucz w 2FFCh i zapis 2F10h, czyli [Flip](06-tryb-new.md). Klucz występuje
po geometrii. H rozdziela odcinki nawet bez odczytu obrazu. W I także
występuje podział, a obraz jest poprawny. Ze stanu końcowego J nie da
się odczytać parametrów startu odcinka z geometrią.

## Czy istnieje przełącznik dekodera

Ponowny przegląd dekompilacji Ghidry w `work/out` i `work/out6077`.
Adresy dotyczą oryginalnych modułów. Dla 6077 dysponujemy analizą statyczną.

- **6046, TRID9910.DLL.** Bit 3 P+543h wpływa na podział AGP
  (B00B26F8), pulę VB (B00BE62F) i wybór danych w DP2 (B00F2140).
  DP2 zeruje B010D134. Ustawia je dla powierzchni z opisem pod +24h
  przy włączonej opcji i zgaszonym bicie 0 flag DP2. Na końcu przy
  bicie 2 flag DP2, listach i aktywnym VB kod od B00F7286 przechodzi
  do następnego opisu i warunkowo zamyka listę oraz podmienia pola
  powierzchni. To możliwe źródło granicy odcinków. Brak zapisu flag
  poszczególnych wywołań uniemożliwia przypisanie mu konkretnego podziału.
- **Start standardowej listy.** W B00BE75E zapis 2368h wybiera
  A0000h lub A0001h według bitu 1 P+543h. 236Ch dostaje 10000000h,
  a 234Ch wartość `((bajty >> 3) - 1) << 13`. W 6077 B00BF57E
  A0001h wymaga bitu 1 P+583h oraz bitu 6 G+5Ch. W tych procedurach
  nie znaleźliśmy wyboru startu przez bit 3 opcji VB.
- **Rzeczywista różnica modeli.** W 6077 przesunięcie długości wynosi
  13 dla G+06h poniżej 6, a 10 od 6 wzwyż. Potwierdzają to osobno
  TRID9910.DRV (m.in. okolice wiersza 4442 eksportu C) i TRIDICDF.DLL
  (wiersze 12695–12704, identyfikator przez Escape 6Dh). Również w 6046
  osobna procedura B00BD97E ma wyjątek dla modelu 6. W DRV 6077
  1008:11D8 łączy SR09 z identyfikacją PCI. Dla SR09=63h i 9910h
  wybiera **4**, dla 9930h w tej gałęzi **5**, a dla SR09=80h–87h
  **6**. Porównywanie liczby 6 wprost z rewizją PCI 63h prowadziłoby
  do złego rozmiaru listy. Zmiana tego przesunięcia nie jest próbą T&L.

## Co dalej

Najbardziej rozstrzygający byłby poprawny ślad pobrania z innym
wejściem do dekodera albo dokumentacja walidacji układu z
[dokumentu 22](22-jak-wykryc-tnl-w-9910.md). W takim śladzie trzeba
zachować granice odcinków i stan przed wysłaniem geometrii. Do próby
źródła danych wybrać trzy różne Y oraz zamienić tylko dwa Y w buforze.
Zmiana widocznego X razem z kolejnością Y i zgodny obraz odróżnią
pobranie od echa listy. Dopiero potem można badać wpływ macierzy.
Nie ma uzasadnienia dla kolejnego wysyłania tych samych opisów na 9910.

## Odtworzenie analizy lokalnie

```sh
python3 -I tools/tecra/vbtrace.py work/results/tnl/1219/{KY,KM}19.TXT
python3 -I tools/tecra/vbtrace.py work/results/tnl/1218/{K02,K03,K8A,D1A,D1B,D7A,D7B,D7Z,D8A,D8B,E8A,E8B,GA,GB}.txt
python3 -I tools/tecra/vbhal.py work/results/tnl/1219
```

Obie próby wykonał agent po starcie fa38d873. Każda trwała ok. 0,6 s
i zakończyła się kodem 0. SHA-256 EXE dla KY to
`1912b010b7f0e0db2d11d7238d385046015b9caa2307bfe7b07617c5cdae4d33`.
Po dodaniu KM to `9b3c59a7f47f8bd0ddcee30d0670cfd79203dc39b94614787195eb43a6dfbd7b`.
