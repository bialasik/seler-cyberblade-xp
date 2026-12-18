# XP2 i ślad transformacji viewportu w HAL-u 6077 (16.12.2026)

**Najważniejszy wynik porównania dotyczy 9910.** W sterowniku Win98
6.50.6077 znalazłem ścieżkę, która umieszcza w liście poleceń sześć liczb
zmiennoprzecinkowych wyprowadzonych z okna widoku i zakresu głębokości.
Ten wariant pakietu nie występuje w porównywanych emiterach Toshiby 6046
ani w dwóch HAL-ach XP2. Wcześniejszy GEOPROBE z [dokumentu 12](12-tnl.md)
nie obejmował takiego pakietu.

To ślad **przesyłania parametrów** jednej z końcowych operacji geometrycznych.
Nie wiadomo, czy 9910 rev. 63 je wykorzystuje, czy jednostka przyjmuje
współrzędne jednorodne, ani czy wykonuje dzielenie przez W. Nie znaleziono
tu macierzy świata, widoku lub projekcji ani danych źródła światła.
Wnioski pochodzą z analizy statycznej. Nie uruchamiano sterowników ani BIOS-ów.

**Uzupełnienie z 17.12.2026, wyłącznie 6077.** W badanej ścieżce HAL
potrafi zmienić prostokąt przycinania bez ponowienia współczynników.
Aktywny format nadal przewiduje RHW, nawet gdy rekord XYZ ma w jego
miejscu kolor. Najmocniejszy trop prowadzi do sposobu pobierania
wierzchołków i ważności opisu bufora. Szczegóły w sekcjach 1 i 2.

[Analiza XP4 w dokumencie 19](19-xp4-tnl.md) wskazuje bezpośrednią
analogię do sześciu pól B6h–BBh. W XP4 przejście między XYZ i XYZRHW
odświeża te pola osobno od programu i jego stałych. W 6077 nadal
nie ustalono odpowiednika tego przełączenia.

## 1. Sześć współczynników w 6077

Plik `work/tecra/bak6077/TRID9910.DLL`, SHA-256
`be7d5c0c4001ecbed172bcf620ee9fe32f2b75b79f0f7579c0d763a86bfac2f2`.
Adresy instrukcji poniżej to VA w tym wydaniu. Offsety z plusem dotyczą
kontekstu D3D, o ile nie wskazano innej struktury.

* DP2 nr 28, [VIEWPORTINFO](https://learn.microsoft.com/en-us/windows-hardware/drivers/ddi/d3dhal/ns-d3dhal-_d3dhal_dp2viewportinfo),
  trafia przez B010784E do B00C7C50. Procedura zachowuje X, Y, szerokość
  i wysokość w +9D0…+9DC. Na x87 oblicza połowy wymiarów i środek.
* [ZRANGE](https://learn.microsoft.com/en-us/windows-hardware/drivers/ddi/d3dhal/ns-d3dhal-_d3dhal_dp2zrange)
  można zidentyfikować po numerze 32 (20h) i dwóch liczbach z bloku stanu
  przy B00C72CE–B00C72E5. Przy odtwarzaniu stanu B00C75F5 i B00C7718
  wołają B00C7D00. Ta funkcja odkłada minimum i maksimum w +9E0 i +9E4
  oraz oblicza różnicę. W głównej tablicy DP2 pod offsetem plikowym 57158h
  kod 32 ma indeks domyślny 26h. Nie ma podstaw, aby zakładać aktualizację
  Z w każdym przebiegu, zwłaszcza gdy nie odtwarza się bloku stanu.

| Kolejność | Pole | Wartość | Pobranie w emiterze trójkątów |
| ---: | --- | --- | --- |
| 1 | +9E8 | szerokość / 2 | B010D683 |
| 2 | +9EC | wysokość / 2 | B010D6CC |
| 3 | +9F0 | Zmax − Zmin | B010D6F5 |
| 4 | +9F4 | X + szerokość / 2 | B010D71F |
| 5 | +9F8 | Y + wysokość / 2 | B010D746 |
| 6 | +9FC | Zmin | B010D76B |

Dla viewportu (0, 0, 1024, 768) i ustawionego zakresu 0…1 z tych wzorów
wynika **512, 384, 1, 512, 384, 0**. To przykład rachunkowy. Obydwie
połowy wymiarów są dodatnie. Kod nie ujawnia, gdzie ewentualnie zmienia
się znak Y. Te same liczby mogłyby też służyć do odtworzenia granic
przycinania. Sam interfejs VIEWPORTINFO przewiduje użycie przy clippingu.

### Co faktycznie dostaje emiter po utworzeniu kontekstu

B00BFBEC–B00BFC31 przydziela i zeruje A00h bajtów, łącznie z końcówką
+9D0…+9FC. B00C029D–B00C02C5 przenosi wymiary celu do pól prostokąta
+764 i +768. Wśród bezpośrednich zapisów do +9F0 i +9FC znalazłem
tylko B00C7D1D i B00C7D23. Oba leżą w procedurze odtwarzania zakresu Z.

W dyspozytorze B0102C09–B0102C1F numer polecenia pomniejszony o jeden
wybiera bajt z B0107D58, a ten wybiera adres z B0107CBC. Polecenia
32–37, w tym zakres Z, materiał, światła i transformacja, trafiają
do wspólnego wywołania pośredniego B0107C22–B0107C2E. Z kolei nr 39
prowadzi przez B010767E i B01076C8 do odtwarzania bloku stanu.
[Dokument 20, sekcja 5](20-7fd5-i-bufor-6077.md) identyfikuje wywołanie
pośrednie jako D3dParseUnknownCommand w runtime Direct3D. Otwarte
pozostaje, kto i kiedy wypełnia blok z zakresem Z.

| Stan przy emisji pełnego opisu | Sześć liczb dla (0, 0, 1024, 768) | Para DWORD dla skali Z |
| --- | --- | --- |
| Tylko VIEWPORTINFO po wyzerowaniu kontekstu | 512, 384, **0**, 512, 384, 0 | 7FD60000h, 7FD60000h |
| Dodatkowo odtworzono Z od 0 do 1 | 512, 384, **1**, 512, 384, 0 | 7FD60000h, 7FD63F80h |

To dwa wyliczenia warunkowe. W pierwszym przypadku bezwarunkowe
`Z' = Z × skala + przesunięcie` sprowadziłoby wszystkie skończone Z do zera.
Żeby hipoteza odwzorowania głębokości była spójna, trzeba wykazać dodatkową
inicjalizację, inny tryb pracy lub szczególne znaczenie zera. Sam zapis
sześciu liczb nie wystarcza do ustalenia funkcji sprzętu.

### Prostokąt przycinania i informacja o W

* **DP2 28.** B010784E wylicza współczynniki z oryginalnych wymiarów.
  Dopiero B010787A–B01078ED ogranicza prawą i dolną krawędź do rozmiaru
  celu lub limitów z +7D0 i +7D4. Pakuje pion do +764, poziom do +768.
  B01078F3–B0107910 ustawia 800h w +3C i +40 oraz 1 w +448.
  Przy rysowaniu B00ECE72–B00ECEAF wysyła 7F9C8321h z tymi dwoma polami.
  Wariant bezpośredni B00EB990–B00EB9BE zapisuje je do
  [2C80h i 2C84h](08-rejestry-3d.md). Rasteryzator ma osobny opis granic.
* **DP2 29 (WINFO).** B010791B–B010796B porównuje dwie liczby.
  Dla równych, skończonych wartości ustawia 10h w +708, dla różnych
  kasuje ten bit. B00ECB8E–B00ECBB7 wysyła +708 przez 7F88302Fh,
  a B00EB49B–B00EB4A1 zapisuje je do 2C08h, czyli stanu mgły.
  Samo polecenie 29 nie wymusza emisji tego rejestru. W tej gałęzi
  nie widać przekazania obu wartości W do 7FD6 ani dzielenia pozycji przez W.

## 2. Jak te pola trafiają do listy

Prześledzona ścieżka dotyczy listy pełnych trójkątów. W kodzie warunek
jest spełniony tylko przy określonej konfiguracji.

1. Wskaźnik pod B0124E64 prowadzi do nazwy `VertexBufEnable`. B00B4DF1–B00B4E38
   czyści bit 3 w polu +583 struktury globalnej i ustawia go po odczytaniu
   znaku „1”. Bit ten jest ustawieniem sterownika. Nie ustalono odpowiadającego
   mu bitu sprzętowego.
2. W gałęzi B0102AFB–B0102B58 dla +810 ≤ 3 wymagany jest bufor poza
   pamięcią użytkownika DP2, wspomniany bit i niezerowy wskaźnik opisu
   bufora. Wtedy B01251AC dostaje 1, a +634 wskazuje opis. Druga droga
   ustawienia tego stanu jest przy B0109E4D–B0109E76.
3. B01046F0–B010471C dla +65C = 3 sprawdza jeszcze B012516C i B01251AC.
   Gdy oba są niezerowe, woła B010D3D0. Alternatywą jest B010A320.
   To rzeczywiste odwołanie z kodu rysowania. Nie wiadomo, czy spełniono
   te warunki na Tecrze.
4. B010D3EC i B010D603 sprawdzają maskę 01000000h w +3C. Gdy bit jest
   ustawiony, B010D60B–B010D7A4 emituje opis bufora i współczynniki,
   po czym kasuje bit. Gdy bit jest zgaszony, emiter pomija cały opis.
   Na końcu zapisuje komendę trójkąta, format, trzy indeksy DWORD na
   trójkąt i 7FD04210h (B010D7AE–B010D831).

### Kiedy mapa pól jest kompletna

Na wejściu do DP2 dla +810 ≤ 3 parser B0102B15 wylicza krok i offsety.
B00C7AF1 sprawdza **poprzednią** wartość B01251AC. Tylko gdy jest
niezerowa, B00C7B06–B00C7B98 buduje mapę pozycji, kolorów i UV w +62C…+630.
Dopiero B0102B40–B0102B52 wybiera pobieranie z bieżącego bufora.

To nie blokuje wysłania nagłówka. B0102B58–B0102B7A ustawia bity 1Bh
w +44 oraz 1 w +448. Przed pierwszą listą trójkątów B0104653–B0104670
może więc wejść do B00EC970. Przy niezerowym +44 funkcja woła B00C1C20
i zeruje +44. B00C1C20–B00C1C93 sprawdza już **bieżące** B01251AC.
Gdy pobieranie jest aktywne, odświeża w mapie tylko UV (+62F i +630)
i ustawia 01000000h w +3C. Opis z 7FD6 może zatem wyjść nawet wtedy,
gdy po przejściu z 0 na 1 pozycja i kolory zachowały stare indeksy.
Jeżeli +62C…+62E nadal są wyzerowane, każdy z tych składników wskazuje
pierwsze słowo wierzchołka.

**W tym samym HAL-u istnieje też odwrotna kolejność.** DP2 nr 49
(B0107994) ustawia źródło strumienia przez B0109D80. Dla strumienia 0
z właściwym opisem B0109E4D–B0109E76 może włączyć pobieranie. DP2 nr 47
(B0107974) dla niezerowej, parzystej wartości formatu wywołuje parser
przez B0109D52–B0109D71. Przy odtwarzaniu obu stanów B00C764A poprzedza
B00C7676, a w drugim wariancie B00C7756 poprzedza B00C7777. Wtedy parser
może zbudować pełną mapę już dla bieżącego bufora. DP2 nr 52 dla listy
trójkątów prowadzi przez B0107AEA, B0109F50, B0109FC0 i B010A125 do
B0110980. Tam B0110A4B wywołuje ten sam emiter B010D3D0.

### Co się zmienia między dwoma rysowaniami

Rozważmy dwie osobne komendy TRIANGLELIST (DP2 nr 18) w jednym wywołaniu
DP2, po jednym trójkącie każda. Przyjmujemy pojedynczy przebieg bez tekstur,
aktywny bufor, brak przełączenia listy i brak dodatkowej zmiany stanu.
W tej gałęzi B00C20B0–B00C211D ustawia krok przebiegu +6F4 na 3.
Po rysowaniu B0104721–B0104743 i B00C2130 kończą przebiegi. Powrót przez
B01065B6 i B0107C40–B0107C4C prowadzi do B0102BA1, za inicjalizacją +44.

| Zdarzenie | Skutek widoczny w kodzie |
| --- | --- |
| Pierwszy trójkąt, ustawione 01000000h w +3C | Wychodzą adres, mapa i 7FD6. B010D79E–B010D7A4 kasuje bit. |
| Pomiędzy trójkątami tylko VIEWPORTINFO | Zmieniają się liczby w kontekście i stan 800h. Przy +44 = 0 aktualizacja prostokąta omija B00C1C20. |
| Drugi trójkąt, bit nadal zgaszony | Skok B010D605 → B010D7A9 pomija cały opis. Zostają komenda, format, indeksy 0, 1, 2 i 7FD04210h. |

**Istotny jest też adres.** B01046C9–B01046EC wylicza początek danych
z `wVStart × krok`. B010D60B–B010D670 uwzględnia go tylko w pełnym
opisie, w 7FD1 i 7FD2. B010D808–B010D82D zaczyna indeksy od zera przy
każdym wywołaniu. Dla startów 0 i 3 przy kroku 20 B drugie wywołanie
oblicza przesunięcie 60 B, ale przy zgaszonym bicie nie koduje go
ani w adresie, ani w indeksach. Dotyczy to również pary bez VIEWPORTINFO.

Mocniejszy przykład dają dwie sekwencje startów **(0, 3) i (0, 9)**.
W tych samych warunkach drugi pakiet jest identyczny, choć żądane
przesunięcia to 60 i 180 B. Nawet automatyczne przesunięcie bazy przez
układ nie pozwoli odróżnić takich sekwencji na podstawie tych pakietów.
Pozostaje otwarte, czy runtime dostarcza obie sekwencje w jednej partii
i czy w praktyce bit pozostaje zgaszony. Osobne wywołanie DP2 ponownie
ustawia +44.

### Czy pozostałe emitery kompensują zmianę adresu

We wszystkich 14 procedurach z 7FD50200h odczyt argumentu adresowego
znajduje się wewnątrz gałęzi 01000000h. Po jej pominięciu żadna z nich
nie dodaje tego argumentu do indeksów. Różnią się źródłem indeksów.

| Źródło indeksów po pominięciu opisu | Początki procedur w 6077 |
| --- | --- |
| Licznik lub sekwencja zaczynająca się od zera | B010B670, B010BA70, B010C2C0, B010D3D0, B010E170, B010EB50 |
| Tablica indeksów wejściowych | B010BE90, B010C6E0, B010D850, B010DCE0, B010E650, B010F040 |
| Trzy indeksy przekazane osobno | B010CB30, B010CF70 |

Ważną różnicę widać już u wywołującego. DP2 nr 3 przekazuje stałą bazę
do B010D850 (B0104BBF–B0104BC7). Wystarczy zmienić same indeksy.
DP2 nr 26 przy B010509D–B01050E6 dodaje do bazy iloczyn startu i kroku,
a B010DCE0 używa wyniku tylko po przejściu przez B010DF15.
B010E118–B010E14F poszerza trzy indeksy 16-bitowe do DWORD bez dodawania
startu. Tu zmiana bazy przy identycznych indeksach znów może zniknąć.

**Wniosek dla projektu.** Jeżeli uda się potwierdzić pobieranie z bufora,
warto utrzymywać stałą bazę i przy zapisie indeksów dodawać do nich start
partii, o ile wynik mieści się w obsługiwanym zakresie i w buforze.
Przy przekroczeniu zakresu trzeba przesunąć bazę i odnowić opis.
Pełny opis ma 18 DWORD, czyli 72 B. Tyle danych listy można oszczędzić
na zmianie samego startu względem ponawiania opisu. Liczba indeksów
pozostaje taka sama. To rachunek rozmiaru listy, bez pomiaru czasu.

Osobny warunek dotyczy kroku. W DP2 nr 52 B0109F5D–B0109F63 mnoży
start przez rozmiar wynikający z FVF (+860). B0109FC6–B0109FE4 dopuszcza
większy zadeklarowany krok strumienia (+820), używany też przy wyliczaniu
liczby rekordów. Przy rozmiarze 20 B, kroku 24 B i starcie 3 daje to
60 B zamiast 72 B już przed wejściem do emitera. Własny kod powinien
liczyć adres z rzeczywistego kroku, a z FVF brać rozmieszczenie pól.

### Czy XYZ zmienia sposób interpretacji pozycji

Parser B00C799B–B00C79CE odrzuca format z normalną (10h). Dla XYZ
zaczyna od 12 B, dla XYZRHW od 16 B. B00C79F2–B00C7A02 zapamiętuje
offset koloru diffuse w +830. Przy budowie mapy pierwsze cztery indeksy
pochodzą ze stałej 3210h, a indeks koloru z offsetu dzielonego przez 4.

Od inicjalizacji B00C0253 maska +6F8 zawiera 34000h (X, Y, RHW).
W bezpośrednich zapisach do tego pola nie znalazłem wyzerowania bitu
4000h. Gałąź bez tekstur B00C20C9–B00C20DB jawnie go ustawia.
B010D409–B010D4DE odczytuje kolejne indeksy według tej maski.
Poniższe wartości wyliczono dla kompletnej mapy, aktywnych Z i diffuse,
bez specular i UV. To rekonstrukcja kodowania, bez założenia, że runtime
rzeczywiście przekazuje oba formaty.

| FVF | Krok | Indeksy X, Y, Z, RHW, diffuse | 7FD0 | 7FD3 | 7FD4 |
| --- | ---: | --- | --- | --- | --- |
| 044h, XYZRHW + diffuse | 20 B | 0, 1, 2, 3, 4 | 7FD02C0Bh | 7FD33210h | 7FD40004h |
| 042h, XYZ + diffuse | 16 B | 0, 1, 2, **3, 3** | 7FD0240Bh | 7FD33210h | 7FD40003h |

W obu przypadkach pełny opis kończy się tak samo, przez 7FD50200h
i sześć współczynników. **W drugim rekordzie kolor zajmuje miejsce RHW.**
Wybór XYZ nie przełącza emitera na osobną ścieżkę transformacji.

### Jak tę samą geometrię traktuje CPU

Alternatywa B010471C → B010A320 przy aktywnej liście wysyła format
z +6F8 z maską FF800020h. Dla trybów odrzucania ścian 2 i 3
B010A439–B010A49A ocenia orientację trójkąta z wejściowych X i Y.
B010A32E wybiera procedurę z tablicy B0126508 według +38. Stan
TEXTUREPERSPECTIVE przełącza bit 10h tego indeksu przy zachowaniu RHW
w masce wyjścia (B00C53CE–B00C5420).

| Indeks i procedura | Pozycja pierwszego wierzchołka | RHW | Diffuse |
| --- | --- | --- | --- |
| 05h, B00C89B0 | X i Y pomniejszone o ok. 0,0005, kopia Z | 1,0 | według +830 |
| 15h, B00D28E0 | tak samo | słowo pod +0Ch w rekordzie | według +830 |

Widać to przy B00C89DE–B00C8A37 i B00D290E–B00D2966. Stała B01251B4
ma początkowo wartość 3A03126Fh. Oba warianty pasują do współrzędnych
ekranowych. W drugim także na CPU dla XYZ + diffuse odczyt pod +0Ch
pokrywa się z kolorem. Żaden z tych dwóch wariantów nie przelicza X i Y
przez połowy wymiarów viewportu.

### Co odróżnia pakiet 6077

Po 7FD0–7FD4 sterownik składa końcówkę mapy z bazą `0x7FD50200`.
Następnie zapisuje **12 DWORD-ów z prefiksem 7FD6h**, po dwa na każdą
liczbę float32 z tabeli. Najpierw idzie dolne 16 bitów, potem górne.
Na przykład 512,0 ma reprezentację 44000000h, więc wynik to 7FD60000h
i 7FD64400h. Rozstrzyga kolejność zapisów do bufora przy B010D6C4–B010D6C9,
bo instrukcje przygotowują część danych wcześniej. Nie znamy znaczenia
samej maski 0200h w 7FD5. Dodatkowe dane zajmują 48 B przy odświeżeniu opisu.

| HAL | Miejsca z bazą 7FD50000 | Z bazą 7FD50200 | Literały 7FD60000 |
| --- | ---: | ---: | ---: |
| 9910 Win98 6046 | 14 | 0 | 0 |
| 9910 Win98 6077 | 0 | 14 | 168 |
| 9910 NT 1047034 i 1879556 | 13 każdy | 0 | 0 |
| 8820 NT 4286389 i 4286756 | 13 każdy | 0 | 0 |
| 9960 NT 6186057 i 6186108 | 13 każdy | 0 | 0 |

Liczby dotyczą literałów w DLL HAL-a, nie liczby wywołań. Pojedynczy
ciąg bajtów w bibliotece panelu sterowania nie świadczy o emisji. W 6077
liczba 168 odpowiada 14 powtórzeniom po 12 słów. To wyjaśnia, dlaczego
wcześniejsze porównanie zapisów 7F88 i 7FB nie wykazało różnicy.

W 6046 przy B00FABE1–B00FABFF i w XP2 6186057 przy 54D96–54DDE po
krótkim 7FD5 następują komenda trójkąta i format. W XP2 6186108
odpowiednie stałe są przy 5849E i 58595–585AB. Wcześniejszy GEOPROBE
sprawdzał obie kolejności komendy i formatu z krótkim nagłówkiem.
Nie można uznać braku 7FD6 za przyczynę tamtego niepowodzenia, bo sam
6046 również go pomija. **Nie zalecam włączania VertexBufEnable.**
W [poprzednich badaniach](05-testy-na-tecrze.md) wystąpił zastój.

## 3. Co jeszcze wyjaśnia XP2

W obu pakietach 9960 jest wariant Toshiby. W 6186057 plik
`t996022is.inf` wskazuje `DEV_9960&SUBSYS_00011179`. Adresy poniżej
dotyczą `tridxp.dll` 6.5103. Odnośniki do pakietów zawiera [tabela w dokumencie 12](12-tnl.md).

* 17672–176D9 grupuje 9910, 8820 i 9960 dla części flag, ale odmiennie
  wypełnia +26C dla 9910 i 9960. Pod 18BB7–18BF6 wszystkie trzy dostają
  tę samą wartość w C0878. To wieloukładowy sterownik. Obecność kodu
  w pakiecie 9960 nie dowodzi jego aktywności tylko na XP2.
* 70428–70433 emituje 2F50h z wartością F00B6C1Bh znaną z resetu XP.
  6E3A7–6E3AC robi taki zapis bezpośrednio. 820DE–820E9 zeruje 2368h,
  a 616C3 i 616D5 ustawiają A0001h lub A0000h. To znany obszar
  [sterowania listą](03-analiza-sterownika-win98.md).
* 71229–71235 wysyła 1 do 2DC4h. W wersji bezpośredniej 6F5E1 wpisuje
  1 zaraz po pętli adresów, przed wyliczeniem pozycji w 2DB0, 2D98 i 2D80.
  Ten sam układ występuje w 6186108 przy 72A2D i 7495E. To trop dotyczący
  aktualizacji tekstur. Nie ustalono dokładnej funkcji rejestru.
* Dodatkowe adresy 2100, 212C, 2144, 2148, 214C, 2180 i 2184 leżą
  w obszarze 2D. Żaden z tych przykładów nie identyfikuje portu macierzy.

## 4. BIOS platformy z XP2. Niespodziewany identyfikator 8820

[Specyfikacja Satellite A25-S207](https://www.manualslib.com/manual/329085/Toshiba-Satellite-A25-S207.html)
podaje M1672 i CyberBlade XP2 ze współdzieloną pamięcią. Odpowiada to
[opisowi CyberALADDiN-P4](http://www.yjfy.com/A/ALI/mainboardchipset/cyberaladdin-p4.htm).
Rozpakowałem dwa pakiety dla Satellite A20/A25 z archiwum Toshiby.

| BIOS systemowy | Plik COM | Rozmiar po rozpakowaniu | VBIOS od |
| --- | --- | ---: | ---: |
| [1.20](https://web.archive.org/web/20150702154613id_/http://cdgenp01.csd.toshiba.com/content/support/downloads/1a20v12.exe) | biofcf8t.com | 5A000h | 40000h |
| [1.40](https://web.archive.org/web/20150701011118id_/http://cdgenp01.csd.toshiba.com/content/support/downloads/1a20v14.exe) | biofcf8t.com | 5B000h | 41000h |

Obie kopie VBIOS są identyczne. Mają 49152 B, poprawną sumę modulo 256,
datę 04/29/2003 i napis TOSHIBA Video BIOS V1.10. SHA-256
`d30eba423dd77f93f6a55326e08800b9685997808f7adb77fc5987780595c467`.

**Identyfikacja ma trzy niezależne podstawy w obrazie.**

1. Struktura PCIR pod +34h zawiera 1023:8820. Napis pod +80h mówi o CYBER 8820.
2. Procedura +26F6–2702 wykonuje wyszukanie urządzenia PCI przez INT 1Ah
   z DX = 1023h, CX = 8820h. To potwierdza użycie numeru w kodzie.
3. W systemowym 1.40 tabela urządzeń wymienia 10B9:1672 pod 397D1h
   i 1023:8820 pod 39873h. W 1.20 są to odpowiednio 38799h i 3883Bh.

Wejście POST +0003 → +004C → +6EE8. Wywołanie +6F4E prowadzi do +2617.
Pętle +2663 i +2690 odczytują 10 par z +2765 oraz 26 par z +2731.
Podobnie jak w [Tecrze](17-tnl-sterownik-i-vbios.md) są to rejestry
sekwencera i CRTC. Pozorny literał 2F50h pod +273A przecina granicę
par CR2C = 50h i CR2F = 00h. W ROM-ie brak literałów 7FD0h–7FD6h,
7F88h i 09004400h. Nie znaleziono konfiguracji jednostki T&L.

Te dwie wersje dokumentują **zintegrowaną platformę M1672**. Nie uzyskano
osobnego ROM-u z PCIR 1023:9960. Kandydat do dalszych poszukiwań to
[DynaBook Satellite 1860](https://dynabook.com/pc/catalog/satellit/03020718/spec.htm)
z Intel 845MP i osobnym CyberBLADE XP2. Identyfikator trzeba potwierdzić
na samym obrazie. Na podstawie nazwy handlowej nie rozstrzygamy rewizji GPU.

Do powtórzenia ekstrakcji służy [lokalny ekstraktor](../tools/tecra_vbios.py).
Wykorzystuje SHA-256 plików COM i ROM. Każdy pakiet wymaga osobnego
katalogu z powodu wspólnej nazwy pliku COM. Przykład dla nowego katalogu
z pobranym wcześniej archiwum w `work/tl/bios/`.

```sh
unzip -n work/tl/bios/1a20v14.exe biofcf8t.com readme.txt -d work/tl/bios/1a20v14
python3 -I tools/tecra_vbios.py work/tl/bios/1a20v14/biofcf8t.com work/tl/bios/1a20v14/satellite.rom
```

## 5. Dokumentacja producenta i następny krok

Nie odnaleziono dostępnego TRM ani SPG dla XP, XP2 lub Blade XP/T64.
Wyszukiwanie objęło angielskie i chińskie nazwy, indeksy kart katalogowych,
odnośniki do starych sterowników i materiałów CD/FTP oraz
[załączniki do umowy Trident–XGI](https://contracts.justia.com/companies/trident-microsystems-inc-38452/contract/887617/).
Nie znaleziono nazwy pliku podręcznika ani pełnego indeksu materiałów OEM.

W samym **6077** otwarte pozostają dwa pytania. Kto inicjalizuje skalę Z
przed pierwszym rysowaniem i co rozstrzyga o użyciu współczynników przez
układ? Dla własnego sterownika warto osobno śledzić ważność adresu, mapy
pól i parametrów viewportu, nawet gdy sprzęt wymaga wysłania ich razem.
Oszczędność pracy CPU przez bezpośrednie pobieranie wierzchołków pozostaje
hipotezą. Brak podstaw do zgłaszania sprzętowego T&L.
