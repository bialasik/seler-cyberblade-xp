# Jak XP4 realizuje T&L i co to mówi o CyberBlade XP (17.12.2026)

**Najsilniejsze podobieństwo to sześć parametrów odwzorowania na ekran.**
XP4 ma dla nich osobny stan B6h–BBh. Ich kolejność odpowiada dokładnie
temu, co HAL 6077 dla 9910 umieszcza w [7FD6](18-xp2-i-viewport-6077.md).
Znak skali Y, sposób kodowania i warunek wysyłki są różne. W XP4 widać
też osobne drogi dla programu wierzchołków, macierzy, świateł i pobierania
danych. Rozdzielenie tych funkcji jest kluczowe przy interpretacji 9910.

**Model pracy XP4.** CPU składa macierze, przygotowuje parametry świateł
i buduje lub wybiera program dla bieżącego stanu Direct3D. Do GPU trafiają
program, stałe i opis danych wejściowych. Wszystko to dzieje się również
dla klasycznego interfejsu T&L, bez programu napisanego przez grę.
Odpowiada to opisowi transformacji i oświetlenia w sekcji Vertex Shader
w [załączniku Trident–XGI, s. 27–29](https://contracts.justia.com/companies/trident-microsystems-inc-38452/contract/887617/).
Analiza statyczna pozwala odtworzyć podział pracy po stronie sterownika.
Nie dekodowaliśmy całego zestawu instrukcji GPU ani nie uruchamialiśmy kart.

**Uzupełnienie po dekompilacji ICD.** [Dokument 21](21-xp4-program-wierzcholkow-i-xp.md)
opisuje pola instrukcji, cztery iloczyny skalarne, odwrotność W
i mnożenie XYZ. Pokazuje również przełączenie między oświetleniem
na CPU i programem GPU oraz porównanie z 80 emiterami w XP 6077.

## 1. Gdzie rozchodzą się XYZ i XYZRHW

Badany jest jeden [pakiet 6294605](https://www.catalog.update.microsoft.com/ScopedViewInline.aspx?updateid=1193b63e-4b4f-4d85-b1a5-92fe905da873)
dla XP4, PCI 1023:2100, wersja 6.4823-120. Adresy są szesnastkowymi
VA w lokalnych obrazach PE. Krótkie adresy dotyczą HAL-a `tridxp4.dll`,
adresy 690… dotyczą ICD `tridicdm.dll`. Pola z plusem są offsetami
w kontekście danej biblioteki, chyba że podano inną bazę.

Tablica DP2 w HAL-u pod offsetem plikowym 9EBA8h zawiera pary adresu
i długości rekordu. Prześledziłem rysowanie od nr 18 (TRIANGLELIST,
71930) oraz zmianę formatu od nr 47 (57D30).

| Etap | Zachowanie w XP4 |
| --- | --- |
| Rozmiar wierzchołka, 16FB0–17031 | Dla XYZ liczy 3 DWORD, dla XYZRHW 4. Bit NORMAL dodaje 3 kolejne. W [6077](18-xp2-i-viewport-6077.md) parser odrzuca ten bit. |
| Wybór drogi, 57F0B–57F7D i 7116C–711E8 | Dla zwykłego FVF warunek `(FVF & 400Eh) == 4` rozpoznaje XYZRHW. Wtedy +E58 = 0. Dla XYZ +E58 = 1. Zmiana klasy pozycji ustawia 8 w masce +2C10. |
| Przygotowanie rysowania, 71988, 71B19, 8FA0E | Po wyborze źródła danych 8F9A0 wywołuje 8F1E0, gdzie wybierane są viewport, program i stałe. |
| Własny program aplikacji | DP2 nr 45–48 mają odrębne wpisy. Przy 57E19–57EB9 o wyborze drogi decyduje też pole +2398 obiektu programu. Samo +E58 = 0 nie oznacza wyłączenia jednostki wierzchołków. |

Dla XYZRHW sterownik też może przygotować program. Przy 8F25C–8F2D8
sprawdza klucz i w razie potrzeby wywołuje A74C0. Dlatego sama obecność
pakietu programu, tak samo jak samo pobranie z bufora, nie dowodzi
transformacji współrzędnych obiektu.

## 2. Najbliższy odpowiednik 7FD6

DP2 nr 28 (595F0) aktualizuje prostokąt, nr 32 (59300) zakres głębokości.
59490 inicjalizuje Z od 0 do 1. W 8F309–8F32B sterownik wybiera 59B20
dla pozycji innych niż XYZRHW lub 5A330 dla pozycji ekranowych.
W pierwszej gałęzi odtworzyłem następujące pola dla zwykłego viewportu.

| Stan XP4 | Pole | Obliczenie w 59B20 | Zapis | Odpowiednik w 6077 |
| --- | --- | --- | --- | --- |
| B6 | +C88 | szerokość / 2 | 59DC3 | +9E8 |
| B7 | +C8C | **−**wysokość / 2 | 59E65 | +9EC, dodatnia |
| B8 | +C90 | Zmax − Zmin | 5A0DB | +9F0 |
| B9 | +C94 | X + (szerokość >> 1) | 59C7B | +9F4 |
| BA | +C98 | Y + (wysokość >> 1) | 59D21 | +9F8 |
| BB | +C9C | Zmin | 5A164 | +9FC |

W XP4 przesunięcia X i Y wykorzystują połówki całkowite. Przy nieparzystych
wymiarach różnią się o pół jednostki od wzoru z 6077. Prostokąt przycinania
jest wyliczany oddzielnie przez 59410. W 59BDB zmiana 0Ch w masce +2C10
uruchamia obliczenia XY, a w 5A049 maska 09h uruchamia Z. Bit 08h przy
przejściu między klasami FVF wymusza więc przeliczenie obu grup.

**Skąd numery B6–BB.** Procedura 4D840 przegląda sześć masek od +998.
Dla zaznaczonego pola pobiera wartość z tablicy od +9B0, łączy ją
z indeksem przesuniętym o 24 bity i przekazuje na listę lub do MMIO
2810h (4D8C0–4D934). Dla +C88 indeks to `(C88h − 9B0h) / 4 = B6h`.
Są to identyfikatory słów stanu w strumieniu, a nie adresy MMIO.

XP4 zmienia wykładnik float32 o −127 i dla tych pól zachowuje górne
24 bity wyniku. Dla dodatniego zera otrzymuje 400000h, dla 1,0 otrzymuje
000000h. Widać to m.in. w 59D5B–59DC3. Dla (0, 0, 1024, 768) oraz Z 0…1
wyliczone słowa wynoszą kolejno `B6048000 B7844000 B8000000 B9048000 BA044000 BB400000`.
To rekonstrukcja dla podanych danych. HAL 6077 rozcina zwykły float32
na dwie połówki z prefiksem 7FD6h.

**Przypadek kontrolny w kodzie XP4.** Dla XYZRHW procedura 5A330
przy 5A468–5A560 ustawia obie skale XY według stosunku szerokości
efektywnej do wejściowej, skalę Z na 1 i przesunięcia na 0.
Przy braku przeskalowania daje to **(1, 1, 1, 0, 0, 0)**. Dalej istnieje
wyjątek dla +28 = 0, który zeruje skalę Z przy 5AB16–5ABC6.
To pokazuje, dlaczego samo znalezienie zerowej skali Z w 6077 nie rozstrzyga
o zachowaniu całego toru. Brakuje powiązania tej wartości z trybem 9910.

## 3. Od SETTRANSFORM do stałych GPU

W DP2 nr 36 (60290) macierze trafiają do kontekstu. Dla zwykłych typów
świata, widoku i projekcji są to odpowiednio +2F38, +2F78 i +2FB8.
Kod 60363–60505 oznacza zmiany bitami 02h, 04h i 08h w +E64.
Macierze tekstur mają bit 10h. W 8F474–8F48E zmiany z maski 7Eh
ustawiają żądanie wysyłki stałych 10h w +1680.

W 51470 → 51150 sterownik przygotowuje blok wskazany przez +E68.
Gdy +167C jest niezerowe, mnoży świat przez widok. W drugiej gałęzi
zaczyna od samego widoku. Następnie przy zmianie macierzy mnoży wynik
przez projekcję. Wskaźnik ADEA0 wybiera 50660 lub 506E0, a ADEA4
wybiera 4FC20 lub 4FC90 (1565B–15686). Pierwsza para realizuje
mnożenie, druga transpozycję.

| Offset w bloku +E68 | Co przygotowuje CPU | Miejsce |
| --- | --- | --- |
| 000h–03Fh | Cztery kolumny macierzy z projekcją, zakodowane jako cztery wektory | 5119E–511BA → 50150 |
| 040h–06Fh | Trzy wektory z macierzy przed projekcją, gdy wymaga tego stan | 5124C–51263 → 50320 |
| 070h–09Fh | Trzy wektory po operacji odwrotności i transpozycji, zgodne z transformacją normalnych | 51268–5129B → 4FD40, ADEA4, 50320 |
| od 150h | W wariancie mieszania macierzy kopiowane są grupy po sześć wektorów | 512A0–513EA |

To obliczenia wykonywane przy przygotowaniu stanu. Wysłanie czterech
kolumn pozwala wykonać cztery iloczyny skalarne dla każdej pozycji
w GPU. Dokładne opkody tych działań pozostają do identyfikacji.

## 4. Co CPU robi ze światłami

DP2 nr 35 (5FA80) obsługuje tworzenie, nr 34 (5FBB0) dane i aktywację.
Tablica +2E94 przechowuje identyfikatory, +2EB4 osiem wskaźników
aktywnych świateł. SETLIGHT ustawia 40h w +E64. SETMATERIAL (5FE80)
zapisuje materiał w +2EF4 i ustawia 20h.

Przy 8F353 sterownik oblicza przez 5FE10 skrót 26 DWORD dla każdego
zajętego miejsca. Dla pustego wpisuje zero. Porównanie z ośmioma
poprzednimi wynikami może skasować 40h przy 8F411. Gdy stan wymaga
aktualizacji, 514A4–514BE prowadzi przez 510F0 do 4F660.

**Korekta interpretacji z dokumentu 12.** Pierwszy rekord światła zaczyna
się w **wektorze 67**, chociaż wzór na długość wysyłki zaczyna się od 68.
W 4F683–4F6B7 adres wynosi `baza + 430h + 60h × numer_miejsca`.
Sterownik wypełnia 24 DWORD zakodowanym zerem i wpisuje sześć wektorów.

| Wektor w rekordzie | Dane |
| --- | --- |
| 0 | Zanegowany kierunek i 1 |
| 1 | Pozycja i 1. Dla światła kierunkowego znormalizowany wektor wyliczony z kierunku i widoku oraz 0 |
| 2 | Diffuse RGBA |
| 3 | Specular RGB i 0 |
| 4 | Ambient RGB i 0 |
| 5 | Współczynniki tłumienia i dla reflektora parametr falloff |

Poza rekordami występują tablice od 3D0h, 3F0h i 410h w bloku.
CPU wylicza m.in. kwadrat zasięgu, cosinus połowy kąta i odwrotność
różnicy cosinusów (4F960–4FB18). Nie ma tu pętli po wierzchołkach modelu.

W 866AF–8673D, gdy ustawiono 40h, dolna granica długości to
`68 + 6 × (najwyższy zajęty indeks + 1)` wektorów. Dla samych pustych
miejsc jest to 68. Jedno światło w miejscu 0 daje 74, jedno w miejscu 7
daje 116. Różnica wynosi **672 B** przy tej samej liczbie świateł,
jeśli inne warunki nie zwiększą długości. Sterownik bierze także pod uwagę
+26A0 i progi 12, 16 lub 62 wektorów. Przy zmianie drogi może wymusić
128 wektorów (57F63). Sama liczba aktywnych świateł nie określa transferu.

## 5. Skąd wiadomo, że HAL buduje program

1. Dla +E58 ≠ 0 wywołanie 8F419 → 50AC0 prowadzi do 59090.
   Procedura 58D10 składa opis obejmujący format, typy świateł
   i aktywne składniki kolorów. Pętla 590BA–590DD wylicza z 128 bajtów
   klucz 32-bitowy z tablicą C0AF8. Jest to osobna operacja od sprawdzenia
   zmian liczb w świetle.
2. 50ADB–50B26 sprawdza aktualny klucz +E48 i obiekt +E4C, po czym
   w razie potrzeby przeszukuje pamięć podręczną przez 58400. Na drodze
   budowy nowego wariantu 5101A wywołuje 7E370. Ta funkcja składa pary
   słów, kończy strumień i zapisuje licznik pod +2038 w obiekcie programu
   (7E53C–7E559). Wywołanie 510B7 → 58AD0 zachowuje wynik.
3. 8F820–8F862 ma dwie drogi emisji programu, zależne od +23E0 wpisu
   pamięci podręcznej. Wariant bezpośrednio widoczny w 85F20 przekazuje
   dwa DWORD na jednostkę licznika. Drugi korzysta z 575D0.
4. 8F93E–8F950 niezależnie rozstrzyga o wysłaniu stałych. Dane pochodzą
   z +E68 dla opisanej drogi T&L, a z +1E8C dla drugiej gałęzi 86670.
   W tym drugim bloku DP2 nr 48 zapisuje stałe aplikacji od przesunięcia
   o osiem wektorów. Szczegóły wysyłki w 86765–868E5.

| Baza nagłówka | Obserwacja w HAL-u | Procedura |
| --- | --- | --- |
| 09000400h | Opisy pobierania danych, po dwa DWORD na wpis | 85D30 → 85E90 |
| 09004800h | Strumień programu, długość w DWORD | 85F20 |
| 09000800h | Dodatkowy blok z obiektu programu od +203Ch, licznik +20BCh | 86110 |
| 09004400h | Stałe, po cztery DWORD na wektor | 86670 |

**Przykład zmiany początku danych.** W gałęzi buforowej DP2 nr 18
71979–71988 przekazuje przesunięcie w bajtach do 71080. Ta procedura
ustawia 04h w +1680, dodaje przesunięcie do adresu i zapisuje +CEC.
8F210–8F235 obsługuje właśnie bit 04h. Wariant 85360 przekazuje adres
podzielony przez cztery. Dopiero potem 71B19–71BAD emituje polecenie
0A040000h z liczbą trójkątów i kolejne indeksy od zera. W XP4 widać więc,
gdzie zostaje zachowana zmiana startu, która w [6077](18-xp2-i-viewport-6077.md)
mogła zniknąć przy pominięciu opisu.

## 6. Niezależne potwierdzenie w OpenGL z tego samego pakietu

W ICD 69020753–6902079D wybiera jeden z dwóch gotowych bloków po
28 DWORD i ustawia długość stałych na 16 DWORD. Bloki pod 690938B8
i 69093928 różnią się tylko jednym bitem w słowie nr 16, licząc od zera.
Ich pierwsze cztery pary mają po kolei ustawiony jeden z czterech bitów
w tym samym polu. To pasuje do zapisu czterech składowych pozycji.
Znaczenie tego pola pozostaje hipotezą. Istnieje też droga dynamiczna
przez 690207D6 i 69089243.

* 6901059A–690105B9 sprawdza niezależnie bity 04h i 02h pod +5262.
  Dla pierwszego wywołuje 69010157, dla drugiego 69010104.
* W krótkim wariancie 69010188–690101D7 po 09004410h wychodzi macierz
  4×4. Wewnętrzna pętla czyta co 16 B, zewnętrzna przesuwa początek
  o 4 B. Konwersję wykładnika wykonuje 6900FBB2. Z kolei 69010120–69010152
  wysyła 09004800h z długością oraz słowa programu. Zatem ICD może
  odświeżyć samą macierz, zachowując program.
* 6901203C–6901219C przygotowuje trzy przesunięcia i trzy skale. W kodzie
  69010778–690107EC ich kolejność na liście to B9–BB, potem B6–B8.
  W 69009811–69009875 widać komplet stałych dla skali (1, 1, 1)
  i przesunięcia (0, 0, 0). Potwierdza to zarówno numery pól wyprowadzone
  z HAL-a, jak i kodowanie zera i jedynki.

## 7. Co przenieść do projektu 9910

| Wniosek | Siła przesłanki |
| --- | --- |
| Sześć liczb 7FD6 może opisywać końcowe odwzorowanie na ekran. | Mocna analogia funkcjonalna. Otwarte pozostają znak Y, tryb aktywacji i to, czy rewizja 63h korzysta z liczb. |
| 9910 wykonuje macierze i światła według protokołu XP4. | Brakuje drogi od normalnych, macierzy i świateł do programu oraz osobnego bloku stałych. [Dotychczasowe próby](12-tnl.md) nie potwierdziły zgodności pakietów. |
| Własny sterownik może osobno śledzić źródło danych, format, parametry i wariant obliczeń. | Bezpośrednio przydatne także na CPU. Zmiana macierzy nie wymaga wyboru nowej procedury, a zmiana startu nie może zależeć od zmiany formatu. |

**Weryfikacja w 6077.** [Dokument 20](20-7fd5-i-bufor-6077.md)
pokazuje, że 0200h w 7FD5 jest stałe we wszystkich 14 emiterach.
Dla LVERTEX i TLVERTEX możliwe są identyczne opisy 7FD0–7FD6.
Główna pętla DP2 przekazuje polecenia macierzy i świateł do
D3dParseUnknownCommand w runtime Direct3D.

### Materiał i ograniczenia

* HAL SHA-256 `a72ced108408621039c3112b7b2c44fc715d8f0a4cb2f387de11c9dd140cd87a`.
  Ghidra 12.1.1, projekt lokalny `xp4_6294605`, skrypty
  [ExportDecomp](../tools/ghidra/ExportDecomp.java) i
  [ExportListing](../tools/ghidra/ExportListing.java). Eksport objął
  1052 rozpoznane funkcje. Dekompilacja jednej, 4B4F8, nie powiodła się.
  Nie wszystkie procedury wywoływane pośrednio zostały rozpoznane.
  Wpisy DP2 i adresy zweryfikowano również w PE i dezasemblacji x86.
* ICD SHA-256 `f3fc4558fdb46116ef0ede9a6a9657b732132a834fd387d9adb5a740399bba13`.
  Początkowa analiza przez `i686-w64-mingw32-objdump` i odczyt danych PE.
  Dalsza dekompilacja w Ghidrze opisana w dokumencie 21.
* W HAL-u XP4 literały 09004400h i 09004800h występują odpowiednio
  1 i 2 razy, w ICD 2 i 1. W odpowiadających plikach 6077 oba mają
  zero wystąpień. W HAL-u XP4 brak literałów 7FD50200h i 7FD60000h.
  Te liczby dotyczą tylko dokładnych stałych. Wnioski funkcjonalne wyżej
  wynikają z przepływu danych, a nie ze zliczania sygnatur.
