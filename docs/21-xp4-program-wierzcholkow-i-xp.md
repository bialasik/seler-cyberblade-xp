# XP4 i CyberBlade XP. Gdzie sterownik przekazuje T&L do GPU (17.12.2026)

**Znalazłem wspólny fragment architektury obu sterowników OpenGL.**
Funkcje przygotowujące wierzchołek w XP 6077 i w jednej z dróg XP4
realizują niemal ten sam algorytm. Nawet przy innych offsetach można
rozpoznać te same żądania obliczeń i wywołania przez tablice funkcji.
XP4 ma jeszcze drugi zestaw procedur. Przy jego wyborze z pracy CPU
znika transformacja normalnej i obliczanie koloru od świateł. Równocześnie
ICD buduje program GPU i przekazuje mu odpowiednie stałe.

**Najważniejsza wskazówka dla 9910** to rozdzielenie projekcji i viewportu.
W XP4 samo dzielenie XYZ przez W daje się rozpoznać w programie GPU,
jeszcze przed użyciem skali i przesunięcia ekranu. Podobieństwo 7FD6
do sześciu pól XP4 dotyczy ostatniego etapu. Nie wystarcza do przypisania
9910 dzielenia przez W, mnożenia przez macierz ani obliczania światła.

## 1. Jak rozpoznać ten sam etap przy innych adresach

Poniżej VA z ICD OpenGL. Obie biblioteki mają tę samą bazę obrazu.
Offsety dotyczą kontekstu, chyba że wskazano rekord wierzchołka lub macierz.

| Funkcja lub pole | XP 6077 | XP4, wariant z obliczeniami CPU | XP4, wariant z generowaniem programu |
| --- | --- | --- | --- |
| Wybór procedur dla 2, 3 i 4 składowych | 6905A510 | 690207FB | 690207FB |
| Trzy wskaźniki | +20BC, +20C0, +20C4 | +2848, +284C, +2850 | te same trzy pola |
| Adresy procedur | 6905A700, 6905A7F0, 6905A8E0 | 69036300, 6903642C, 6903655B | 69024987, 69024B0A, 69024C88 |
| Maska gotowych danych w rekordzie | +30 | +B8 | +B8 |
| Stan oświetlenia | +494 bit 40h | +4EC bit 40h | +4EC bit 40h |
| Obiekt macierzy | +3390 | +417C | +417C |
| Wyliczenie koloru dla strony wielokąta | wywołanie przez +20F0 | wywołanie przez +2894 | wybór koloru lub materiału wejściowego |

Najwięcej mówi porównanie **6905A8E0 z 6903655B i 69024C88**.
Wszystkie trzy wyliczają brakujące dane jako żądane bity po odjęciu
już ważnych. Na końcu zaznaczają je w rekordzie.

* Dla 10h wszystkie mogą wywołać funkcję z +50 obiektu macierzy.
  Obecność takiego wywołania po stronie CPU jest zgodna z użyciem T&L.
* Dla 08h pierwsze dwie wyliczają pomocniczą składową normalnej
  `−dot(N, XYZ) / W` w odpowiednim przypadku i wywołują funkcję z +A0
  na danych od +54 obiektu macierzy. Bit 10000h w stanie włącza dodatkową
  normalizację. W 69024C88 tej gałęzi brak.
* Dla 01h i 02h pierwsze dwie wywołują procedurę koloru. W 69024C88
  przy aktywnym oświetleniu wybierany jest składnik materiału według
  +348. Dla 1201h źródłem jest diffuse z +378. Wynik trafia do +20
  lub +30 rekordu. Funkcja nie iteruje po światłach.

### Co powoduje przełączenie w XP4

69008062 instaluje 6901239D pod +27C0. W jej gałęzi aktualizacji stanu
bit 0 w +5234 zależy m.in. od zgodności masek +4B1C i +4B10 oraz
trybu 1C00h pod +9B4. Bit 1 zależy od stanu tekstur. Po dopisaniu
3Ch testy dla +5238, +523C i +5240 sprowadzają się w tym przebiegu
do wymagania obu dolnych bitów. Wyniki to 2 lub 0. Wyjątkiem jest
zerowy bajt +521C, który wymusza trzy dwójki.

W 690203BE przynajmniej jedna dwójka prowadzi do 690207D6.
Ten sam warunek w 690207FB wybiera prawą kolumnę tabeli, a w 69010157
wybiera wysłanie dynamicznego bloku stałych. **Wspólna decyzja dla
trzech różnych operacji** wiąże zmianę pracy CPU z konkretnym programem.
Wariant z trzema zerami też przesyła program i macierz pozycji.
Podział pracy można więc zmieniać oddzielnie dla pozycji i oświetlenia.

### Najbliższy odpowiednik w XP

W 69011E00 widać instalację 69013BC0 pod +2038. Ta funkcja porównuje
maski +3828 i +381C, sprawdza 1C00h pod +6A4 i parametr +50 obiektu
tekstury. W XP występują dwa stopnie tekstur, w XP4 cztery.
Podobieństwo sięga więc aż do warunków wyboru drogi rysowania.

W XP wynik wpływa na +2CD70 oraz +2CD74, +2CD78 i +2CD7C. Przy
69014200 wartości zerowe pozwalają m.in. zainstalować 6907F300 dla
odpowiednich grup prymitywów. Ta droga nadal pobiera wskaźniki z +20BC…+20C4.
W bezpośrednich zapisach do tych trzech pól znalazłem tylko dwa zestawy
w 6905A510. Gdy +2DD4 jest zerem, wszystkie wskazują pustą 6906A450.
W przeciwnym razie wskazują trzy funkcje z lewej kolumny. Pusta procedura
nie dowodzi delegowania pracy GPU. Nie towarzyszy jej zidentyfikowany
generator ani wysyłka stałych. Zapisy pośrednie i inne drogi pozostają możliwe.

## 2. Czego dowodzi program pozycji XP4

W [dokumencie 19](19-xp4-tnl.md) pierwsze cztery pary DWORD z ICD
były hipotezą. Teraz można je odczytać dzięki dwóm niezależnym
implementacjom kodowania w HAL-u i ICD z tego samego pakietu.

| Operacja sterownika | HAL XP4 | ICD XP4 |
| --- | --- | --- |
| Budowa operacji z dwoma źródłami | 7C850 | 69089DF6 |
| Iloczyn czteroskładnikowy / wariant trójskładnikowy | 7D020 / 7D000 | 6908992B / 69089911 |
| Kodowanie jednej operacji | 7D710 | 6908A1B4 |
| Składanie grup i oznaczenie końca | 7E370 | 6908A059 |
| Kodowanie wyboru składowych źródła | 765C0 | 6908F6E5 |

Każda operacja zajmuje dwa DWORD, oznaczone poniżej A i B. Oba generatory
układają po dwie takie operacje w grupie. Niewykorzystane miejsce może
zawierać operację 0. Na końcu ustawiają bit 0 słowa B **w obu operacjach
ostatniej grupy**. Nie wynika z tego liczba cykli ani stopień równoległości.

| Bity | Znaczenie odtworzone z funkcji kodujących |
| --- | --- |
| A 0–4 | Numer operacji. 76390 i 6908F5CE |
| A i B 5–10 | Dwa pola celu. 76450, 76470 i 6908F62B, 6908F639 |
| A i B 11–14 | Odrębne maski zapisu XYZW. 76490, 764B0 i 6908F649, 6908F657 |
| A i B 15–22 | Numery dwóch źródeł. 7CD50 z 764E0 i 76500 rozdziela zakresy stałych 00h–7Fh i wejść 80h–8Fh |
| A i B 23–30 | Po dwa bity wyboru składowej. E4h oznacza XYZW, FFh oznacza WWWW |
| B 2–3 | Flagi z +8 i +C operacji pośredniej. Przy kodzie 9 wariant trójskładnikowy zeruje drugą flagę |

To częściowy opis. Operacja z trzecim źródłem może wykorzystać część
następnej pary (7D710). Nazwy arytmetyczne poniżej wynikają z przepływu
danych, masek i zgodności z numeracją w lokalnym `d3d8types.h`.
Nie zakładam zgodności całego zestawu instrukcji z Direct3D.

### Program krótki w 690938B8 i 69093928

* Operacje 0–3, licząc od zera, mają kod 9, wejście 80h, stałe 0–3,
  wybór XYZW i maski 1, 2, 4, 8. Zapisują po jednej składowej do celów
  0Fh i 11h. Stałe dostarcza 69010157, czytając cztery kolumny macierzy
  od +A8 obiektu +417C. To bardzo mocne potwierdzenie czterech DP4.
* Operacja 10 ma kod 6, źródło 9Fh z wyborem WWWW oraz maskę W dla
  celów 0Fh i 10h. Operacja 12 ma kod 5, źródła 9Fh i A0h, z drugiego
  wybiera WWWW i zapisuje XYZ do 10h. Odpowiada to **RCP(W), potem
  mnożeniu XYZ przez odwrotność W**. Ten sam ciąg zależności budują
  HAL 989B0 i ICD 6908FE95. W obu widać też jawne powiązanie tych
  dwóch operacji przez pola +38 i +3C.
* Jedyna różnica obu programów, bit 20 słowa nr 16, zmienia pierwsze
  źródło operacji 8 z A8h na 88h. Wybiera je stan teksturowania +3CF4.
  Arytmetyka pozycji pozostaje identyczna.

Rekonstrukcja wskazuje na równoczesne zachowanie pozycji jednorodnej
i wyniku po podziale. Miejsca późniejszego przycinania oraz znaczenia
każdego portu wyjściowego nie rozstrzyga sam generator.

## 3. Pełny wariant OpenGL w XP4

690207D6 prowadzi przez 6908842C (wybór lub budowa programu),
690887CA (stałe) i 69089243 (wskaźnik i długość). Położenie grup
potwierdza się z dwóch stron. 690899CB przypisuje numery operandów,
a 69088D64, 69089124 i 690891C6 wpisują dane w odpowiadające im
wektory po 16 B od +563C.

| Wektory liczone od zera | Rola w dynamicznym wariancie ICD | Dowód |
| --- | --- | --- |
| 0–3 | Macierz modelu i widoku | Źródło +417C. 6908FDFD generuje cztery DP4 do pośredniej pozycji |
| 4–6 | Transformacja normalnej | Dane od +54 obiektu modelu i widoku, opcjonalnie przeskalowane. 6908FFE6 używa trzech operacji z wyłączoną czwartą składową |
| 7 | Globalny ambient | 69088961 pobiera trzy liczby z +350 |
| 8–11 | Materiał przedniej strony | 69088878. Diffuse, specular, ambient, emisja i połysk |
| 12–15 | Projekcja | Źródło +4184. 6908FE95 używa pośredniej pozycji, generuje cztery DP4 i podział przez W |
| 17–20 | Materiał drugiej strony | 69088878 przy aktywnym +361 |
| 27–74 | Osiem miejsc na światła po sześć wektorów | 69088A65. Początek w DWORD to 108 + 24 × indeks światła |
| 75–76 | Dwa pomocnicze wektory z XYZ równymi (0,0,1) i (0,0,0) | 6908881F przy przynajmniej jednym przygotowanym świetle |
| 93–108 | Cztery macierze tekstur | 69088E69 w gałęzi kopiowania macierzy |

**Ten sam numer stałej nie zawsze oznacza tę samą macierz.** W programie
krótkim 0–3 obejmują już projekcję. W pełnym wariancie po pierwszej
transformacji dostępna jest pozycja w przestrzeni oka. Druga macierz
pozwala użyć jej do obliczeń światła przed uzyskaniem pozycji jednorodnej.

### Jak rozpoznać wykonywanie oświetlenia

1. 6908842C przenosi bit 40h z +4EC do +860 obiektu generatora.
   6908C396 uzależnia od tego pola budowę transformacji normalnej.
   Liczba ustawionych bitów w dolnym bajcie +500 wyznacza liczbę świateł.
2. Dla włączonego oświetlenia bez aktywnych świateł wywoływana jest
   6908EA6B. Dla 1–4 świateł generator 6908EF8D otrzymuje grupę 0.
   Powyżej czterech dochodzi grupa 1. Analogiczny podział w HAL-u
   to 50AC0 → 82980. Kod buduje operacje w grupach do czterech,
   co nie przesądza o liczbie fizycznych jednostek.
3. 6908EF8D rozróżnia m.in. zerową i niezerową składową W pozycji
   światła (+3C jego rekordu). W 6908D3C8 widać budowę różnicy
   wektorów i trójskładnikowego iloczynu wektora przez siebie.
   6908E0C2 i 6908E22F różnią się użyciem mnożenia przed sumowaniem.
   Wynikiem tych funkcji jest opis operacji przekazywany przez
   6908A059 do programu. Samych obliczeń parametrów na CPU nie można
   utożsamiać z liczeniem koloru każdego wierzchołka.
4. Gdy zmieniły się światła (2000h w +2744), 69088961 przechodzi
   przez osiem bitów +500, pobierając rekordy po 74h bajty z tablicy
   wskazanej przez +408. 69088A65 rozwija je do wektorów stałych.
   W HAL-u i ICD powtarza się rozmiar 24 DWORD na światło mimo
   różnych początków, odpowiednio wektora 67 i 27.

### Koszt aktualizacji stanu

W dynamicznej gałęzi 69010157 przesyła od początku bloku
`4 × (1 + wartość +5E6C)` DWORD i zeruje +5E6C. Przy odświeżaniu
choć jednego światła 6908881F podnosi ten indeks do co najmniej 76.
To **co najmniej 1232 B** stałych, niezależnie od numeru światła.
Gałąź macierzy tekstur ustawia minimum 109, czyli 1760 B. Dla porównania
krótki wariant wysyła 64 B macierzy. Rachunek pomija nagłówki i dotyczy
wysyłki przy zmianie stanu. Nie jest kosztem każdego trójkąta.

## 4. Gdzie w XP 6077 pojawia się gotowy wynik

Prześledziłem też drugą stronę wspólnego interfejsu w XP, aby sprawdzić,
co dostaje sprzęt w rozpoznanych drogach.

* **Pozycja.** 6907F300 wybiera pod +E84 funkcję macierzy z +F0,
  +F4 lub +F8, pod +E88 procedurę kontroli pozycji, a pod +E8C
  przygotowanie pozostałych atrybutów. 6907AD30 przetwarza rekordy
  po 160 B, korzystając z macierzy od +A8. Wariant 6909DEC0 z 6905A510
  sprawdza granice względem W, wylicza jego odwrotność i przy braku
  odrzucenia zapisuje przeliczone XYZ w +40…+48 oraz RHW w +4C rekordu.
  Używa przy tym sześciu pól +450…+464 kontekstu.
* **Kolor.** 69061F50 wybiera m.in. 69060B40 pod +20F0. Ta funkcja
  pobiera normalną z +10…+18 rekordu wierzchołka, przechodzi po liście
  +2EA4 i zapisuje cztery składowe pod +80 lub +90. W 6901AFF0
  widać ustawienie wskaźnika koloru pod +34 na dane od +80 oraz
  wywołanie emitera przez +2D054.
* **Lista.** 69014520 wybiera +2D054 z tablicy 690D2398. Dla indeksu
  17 pod 690D23DC leży 6902A560. Ten wariant bierze ekranowe X i Y,
  uwzględnia pół piksela oraz początek okna, mnoży RHW przez teksturowe
  Q, pakuje kolor z +34 i dzieli współrzędne tekstury przez Q.
  Do bufora wskazanego przez +2CD84 trafiają już wyniki tych działań.
  To przykład zgodności układu danych między procedurami. Nie ustala
  częstości wyboru danego wpisu przez aplikacje.

### Czy któryś wariant przekazuje pozycję przed podziałem przez W

Sprawdziłem w PE po 40 kolejnych niezerowych adresów od 690D2398
i 690D2460. Obie tablice wybiera 69014520 przy +2CD80 równym 1.
Każdy z 80 celów ma dekompilację w Ghidrze i odnosi się do bufora
+2CD84. W obu tablicach układ odczytów pierwszego wierzchołka jest
identyczny. Numery wpisów poniżej są dziesiętne, od zera.

| Indeksy w każdej tablicy | Źródło X, Y | Dodatkowe dane tekstury | Odczyt RHW z +4C |
| --- | --- | --- | --- |
| 0–7 | +40, +44 | brak obu poniższych sposobów wyboru UV | nie |
| 8–15 | +40, +44 | zestaw wskazany przez +2D04C | nie |
| 16–23 | +40, +44 | zestaw wskazany przez +2D04C | tak |
| 24–31 | +40, +44 | dwa zestawy, Q z +6C i +7C | nie |
| 32–39 | +40, +44 | dwa zestawy, Q z +6C i +7C | tak |

W każdej ósemce bit 0 indeksu odpowiada odczytowi wskaźnika koloru
z +34, a bit 1 odczytowi Z z +48. Przy wyborze procedury 69014520
zwiększa indeks o 16 dla niezerowej grupy 0300h w +2CED4 i o 8 dla
bitu 4000h. Rozróżnienie widać bezpośrednio w parze 69021220 i 69029D20.
Obie pobierają już ekranowe X i Y oraz dzielą UV przez Q. Druga
dodatkowo wysyła iloczyn RHW i Q.

**Wszystkie 80 procedur czyta ekranowe X i Y.** W żadnej nie znalazłem
bezpośredniego odczytu pól +20, +24, +28, +2C pozycji jednorodnej
z parametrów wierzchołków. Także pominięcie RHW w części formatów
nie oznacza przejęcia dzielenia pozycji przez kartę. Jest to wynik dla
dwóch konkretnych tablic i bezpośrednich odwołań widocznych w C.
Nie zakładam, że każdy wpis jest osiągalny w każdym trybie.

## 5. Granice porównania i dalszy kierunek

W obu HAL-ach i obu ICD przeszukałem również dane bez założenia adresu,
numeru operacji, numeru wejścia czy nagłówka pakietu. Warunek to cztery
operacje co 8 lub 16 B o jednakowym kodzie, wspólnym pierwszym celu
i źródle, czterech różnych drugich źródłach i maskach zapisu 1, 2, 4, 8
w dowolnej kolejności. Przy układzie pól XP4 pasują tylko dwa krótkie
programy ICD XP4. **Sam HAL XP4 też daje zero**, choć zawiera generator.
To ogranicza wartość ujemnego wyniku w XP. Skan nie obejmuje innego
kodowania pól ani programów tworzonych w czasie działania.

Najbardziej przydatne dalsze porównanie dotyczy pobierania danych
z bufora przez 7FDx w HAL-u 6077. Ta droga omija opisane emitery
OpenGL. Rozstrzygającą poszlaką byłby wybór przez sterownik dwóch
różnych źródeł pozycji przed i po podziale przez W wraz ze zmianą
parametrów viewportu. W prześledzonych drogach XP nie znalazłem
takiego wyboru. Fizyczne możliwości 9910 rev. 63h pozostają otwarte.

### Materiał

Ghidra 12.1.1, projekt lokalny `xp4_6294605`. Do dekompilacji
`tridicdm.dll` użyłem skryptów FixupFunctions, RepairCode, ExportDecomp
i ExportListing z [tools/ghidra](../tools/ghidra/). Eksport objął
3194 funkcje. Typy wskaźników i indeksów w dekompilacji bywają błędne.
Przykładowo w 69088A65 zweryfikowałem obliczenie indeksu światła
w listingu Ghidry. Adresy tablic i zawartość gotowych programów
sprawdziłem bezpośrednio w plikach PE.

SHA-256 obu bibliotek XP4 w [dokumencie 19](19-xp4-tnl.md),
HAL-u 6077 w [dokumencie 18](18-xp2-i-viewport-6077.md).
ICD 6077 `TRIDICDF.DLL` ma SHA-256
`5d15af1ff9bb78843f240aa22262f69b6dd254f5145cb3e940f30cb14be21f4f`.
Wyłącznie analiza statyczna. Bez uruchamiania sterownika i testów na sprzęcie.
