# Co 9910 robi z opisem bufora wierzchołków

**Nie potwierdziliśmy sprzętowego T&L.** Przy obu opisach z rodziny
7FDx karta pokazała w polach współrzędnych słowa samej listy.
Zmiana pozycji w buforze wierzchołków nie wpłynęła na wynik.
Dotyczy to badanego trybu, bez wniosku o budowie krzemu.

18.12.2026 · Tecra 8200 · Win98 SE · DirectDraw 7 potwierdził 1023:9910 rev. 63h.
HAL 6046, tryb new, G+56h z ustawionym bitem 18. Powierzchnia poza ekranem
64×64 RGB565, pitch 128 B. Bez zmian w sterowniku, rejestrze Windows i zegarach.

## Dlaczego zmieniliśmy kontrolę K2

[Plan 23](23-plan-black-box-tnl.md) zakładał, że po trójkącie można
wysłać pojedynczy wierzchołek dwa razy. To okazało się błędem.
W pierwszej sesji (`fa61078f`, K01) każda pierwsza lista F5 dawała puste tło.
Po jej powtórzeniu pojawiało się 359, 520 i 616 pikseli, odpowiednio
07FFh, F81Fh i FFE0h. W 281Ch nadal było 00088081h. W 2A00–2A08
pojawiło się trzy razy FFC3E020h, a w 2A1C i 2A20 dokładnie wejściowe X i Y.

Da się to przewidzieć co do słowa. Po odjęciu pierwszego nagłówka dwie
listy po 8 DWORD pozostawiają 15 słów. Przy podziale na trzy rekordy po
pięć środkowy ma postać `F5 F5 F5 X Y`. Jego pierwsze dwa słowa to
dopełnienie pierwszej listy, trzecie to początek kolejnej. Zakończenie DMA
i prawidłowy format w 2818h nie gwarantują końca prymitywu.

Dla F7 po dwóch listach pozostało 15 słów na 21 potrzebnych według tego
modelu. Przy kolejnej synchronizacji przekroczono limit 200 ms, 2370h = 0,
2800h = 842A8ACEh. Przerwano sesję bez 7FDx. Program wrócił po 8,5 s.
Sam odczyt stanu nie rozstrzyga przyczyny zastoju. **Nie powtarzać K2
z pojedynczym rekordem po komendzie trójkąta.**

## Kontrola po restarcie

W drugiej sesji (`fa517ffd`) [VBTRACE v2](../tools/tecra/bench/vbtrace.c)
używa wyłącznie pełnych trójkątów kontrolnych. Przed każdą próbą
32 słowa wybranego formatu, sprawdzenie 2818h, wyczyszczenie celu do
1234h i odczyt całego tła. Potem pobranie stanu, lista i ponowny odczyt.
Sonda sprawdza słowa listy i VB po wykonaniu. Zapis pliku po zwolnieniu
blokady. Na początku pliku, jeszcze przed blokadą, jest identyfikator próby.

| Kontrola | Wynik |
| --- | --- |
| K0 → K1 → K0 | 820 → 1368 → 820 pikseli, dokładnie 1132 różnice po podwojeniu X |
| K2, F5 i F7 | po dwa powtórzenia każdej z trzech pozycji, 12/12 zgodnych obrazów i XYZ |
| K8, FFC3FC20h | 820 pikseli, obraz identyczny z K0 |

K2 używa XY i Z z planu jako pierwszego wierzchołka. Dwa pozostałe
przesuwa o (8,0) i (0,8). Każdy trójkąt ma 36 pikseli. Odczyty
2A00 i 2A40 odpowiadają tu pierwszemu wierzchołkowi. Nie zakładamy
stałego numeru wierzchołka dla innych geometrii.

## Zmiana długości próby

Zamiast pozostawiać częściowy prymityw w modelu bezpośrednim, dobieramy
liczbę indeksów do poprzedniego formatu. Słowa od 7FD0 liczymy od zera.
Dla wszystkich prób po opisie idą FFE88081h, format danych VB,
powtórzenia 0,1,2 i 7FD04210h. Dopełnienie po terminatorze to FFC3E020h.
Adres VB F2610000h wynikał z aktualnego bufora AGP F2600000h + 10000h.
Sposób adresowania i mapy opisuje [dokument 20](20-7fd5-i-bufor-6077.md).

| Próba | Opis, krok | Format przed listą | Trójki indeksów | DWORD po stanie, z dopełnieniem | XYZ w 2A00 i 2A40 |
| --- | --- | --- | ---: | ---: | --- |
| D1 | krótki 20 B | F5 | 2 | 15 + 1 | 7FD50000 FFE88081 FFC3E020 |
| D7 | krótki 20 B | F7 | 4 | 21 + 3 | FFC3E020 00000000 00000001 |
| D8 | krótki 20 B | F8 | 4 | 21 + 3 | 00000002 00000000 00000001 |
| E8 | rozszerzony 20 B | F8 | 1 | 24 + 0 | 7FD02C0B 7FD10000 7FD2F261 |
| G | rozszerzony 32 B | F8 | 1 | 24 + 0 | 7FD04411 7FD10000 7FD2F261 |

**D7 → D8 → D7.** Lista badana i VB są identyczne bajt po bajcie.
Przy F7 odczyt pasuje do słów 7–9 i UV 12–13. W 2818h zostaje
0003E020h. Przy F8 odczyt pasuje do słów 16–18 i UV 22–23.
W obu polach UV są teraz słowa dopełnienia FFC3E020h, a w 2818h
pozostaje 0003FC20h. Powrót do F7 odtwarza XYZ, UV i format.
Nie izoluje to samego bitu formatu. D8 dodatkowo wykonuje kontrolę K8
przed K2, a w stanie początkowym widać też różnice m.in. starych UV.
Model wyjaśnia położenia słów. [Późniejsze kontrole KY i KM](26-tnl-wybor-wierzcholka.md)
wskazują górny wierzchołek, a przy remisie lewy. Dla 21 prób D1–G
wybór minimum (Y,X) na surowych słowach ze znakiem przewiduje obie kopie XYZ.

**E8 i G.** W obu wariantach 7FD50200h oraz 12 słów 7FD6 kodują
hipotetyczny viewport (1,1,1,0,0,0). Zmiana kroku, mapy, danych
i formatu z 20 na 32 B zmienia wyłącznie X w 2A00 i 2A40 spośród
48 odczytów po próbie. W obu przypadkach X odpowiada całemu 7FD0,
Y i Z zawierają 7FD1 i 7FD2 z połówkami adresu. W 2A0C widać 7FD60000h.
Nie traktujemy wszystkich pozostałych pól jako kopii wejścia.

## Ślad dwóch naprzemiennych zestawów pól

Po powrocie z D8 do D7 różniło się 11 z 48 słów stanu końcowego
względem pierwszego D7. Wartości w polach pomijanych przez format
mogą przeżyć kilka rysowań, a nawet zakończenie procesu.

W K03 po Gb porównaliśmy w tej kolejności 2A24h, 2A0Ch, 2A10h.
Przez pierwszych dziewięć trójkątów F5 wyniki zmieniały się co trójkąt.

| Pozycja, od 1 | 2A24 | 2A0C | 2A10 | Zgodność z wejściem F8 |
| --- | --- | --- | --- | --- |
| 1, 3, 5, 7, 9 | 7FD50200 | 7FD60000 | 7FD63F80 | słowa 5–7 rozszerzonego opisu |
| 2, 4, 6, 8 | 00000000 | 3F000000 | 3F000000 | specular i UV ostatniej kontroli K8 |

Po przejściu na F7 pola UV od razu przyjęły (1/4,3/4) i pozostały
stałe. Odczyt 2A24 nadal przełączał się między zerem i 7FD50200h.
W seriach D8b, E8b, Gb po próbach A i B, po dwóch kolejnych
rysowaniach F5, ta sama trójka pól odpowiadała dokładnie słowom
5–7 bieżącego opisu. W D8b były to 7FD50000, FFE88081, FFC3E020.
Ten wynik jest dodatkową przesłanką, że opis trafia do pól wierzchołka.
Przemienność pasuje do dwóch zestawów zatrzasków. Ich fizyczna
organizacja jest nieznana. Przy kolejnych badaniach trzeba wypełniać
również pomijane pola przez dwa kolejne pełne prymitywy i porównywać
wyniki przy tej samej parzystości liczby rysowań.

## Próba A–B–A i werdykt

W każdym z pięciu wariantów wykonano osobną serię w jednej rezerwacji.
Tylko w środkowej próbie przesunięto trzy pierwsze wierzchołki o (+8,+4).
Porównanie zapisu potwierdza zmianę dokładnie sześciu DWORD w VB, powrót
do oryginalnego VB i identyczność listy. **W każdej serii wszystkie
48 słów stanu przed, wszystkie 48 po oraz 4096 pikseli były identyczne
między A, B i ponownym A.** Przed próbą XYZ miało wartość (40,28,1/2),
po niej zmieniało się zgodnie z tabelą. To wyklucza zwykłe pozostanie
w tych polach poprzedniego wierzchołka K2.

W drugiej sesji 14 uruchomień, 115 poprawnych obrazów kontrolnych
i 21 list z 7FDx. Każda z tych 21 list zostawiła 4096 pikseli tła.
Końcowe K03 powtórzyło K02 poprawnie.

| Pytanie | Stan po sesji |
| --- | --- |
| Parser | Mocne przesłanki interpretacji 7FDx jako danych bezpośrednich w tym stanie silnika |
| Pobranie VB | Brak widocznej zależności od XY. Nie mierzyliśmy ruchu na magistrali. B2–B4 pominięto po ujemnym B1 |
| Viewport i W | Brak działającego wejścia przez 7FDx, więc V i W nie uruchamiano |
| Macierz | Brak potwierdzonego wejścia stałych na 9910 |
| Światło | Brak potwierdzonego wejścia normalnych i świateł |
| Fizyczna obecność T&L | Nierozstrzygnięta |

**Aktualizacja 19.12.2026.** [Dokument 25](25-tnl-vertexbufenable-6046.md)
zawiera przechwyconą emisję 7FDx przez 6046. Pierwsza klatka była
uszkodzona. Druga klatka ominęła tę drogę i dała poprawny obraz.

**Kolejny rozstrzygający pomiar** wymaga śladu poprawnego rysowania
przez oryginalny HAL z aktywnym `VertexBufEnable`. Sprawdzić bit 3
w P+543h dla 6046, faktyczną obecność 7FD0–2 w liście oraz adresy
AGP, stan przy inicjalizacji i pierwszej komendzie. W archiwalnym
`work/tl/VB0C.txt` jest `active=0`. Trzy lokalne zrzuty TCAP
`cap-d3d.bin`, `cap-d2.bin`, `cap-g1.bin` nie zawierają ciągu
7FD0–2. Sam czas klatki z włączoną opcją nie dowodzi pobrania.
W tej sesji nie przełączano tej opcji. Zmienia ona podział AGP
i wymaga odrębnej procedury z [dokumentu 10](10-przekazanie.md).
Do czasu uzyskania nowego śladu kończymy ten wariant prób.

## Weryfikacja bez sprzętu

Logi są lokalnie w `work/results/tnl/1218/`. Jeden plik tekstowy zawiera
zapis wszystkich list, pola synchronizacji, stany i bezstratne obrazy RLE.
Słowa synchronizacji w eksporcie są odtworzone z wartości i liczby kopii.
Plik K01 pochodzi z pierwszej wersji, wykluczamy go z analizy v2.
SHA-256 badanego EXE v2 to
`8c9f7b2c192ac0bd984e4663219597c5afffdc7afad43e4fd7b5eb21dc3b7564`.

```sh
make -C tools/tecra/bench build/vbtrace.exe
python3 -I tools/tecra/vbtrace.py --export work/results/tnl/1218/{K02,K03,K8A,D1A,D1B,D7A,D7B,D7Z,D8A,D8B,E8A,E8B,GA,GB}.txt
```

[Analizator](../tools/tecra/vbtrace.py) tworzy katalog na każdy plik
i podkatalog na każdą listę. W próbach A i B wzorcem jest oczekiwany
obraz po skutecznym pobraniu. Kod wyjścia sondy 0 mówi o zakończeniu
i kontrolach. Kod 10 oznacza zastój, 11 niezgodność obrazu, 12 format,
13 tło, 14 pamięć listy lub VB, 15 identyfikację urządzenia, 16 XYZ,
17 wymiary pakietu. Po błędzie przerwać próby.
