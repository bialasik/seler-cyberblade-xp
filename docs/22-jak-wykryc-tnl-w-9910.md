# Jak wykryć T&L pominięte przez sterownik 9910 (17.12.2026)

**Cel to wykrycie operacji wykonywanej przez sam układ 1023:9910 rev. 63h.**
Sterownik producenta może nigdy jej nie używać. Wystarczy, że pozwolił
nam poznać sposób dostarczania danych, obserwacji wyniku i synchronizacji.
Poniżej analiza istniejących zapisów oraz projekt przyszłych doświadczeń.
Nie wykonywano nowych prób na sprzęcie.

[Plan sesji i kryteria oceny](23-plan-black-box-tnl.md) zawierają
konkretne listy, przypadki kontrolne, przewidywane odczyty oraz warunki
przerwania badań na Tecrze.

Trzeba osobno odpowiedzieć na trzy pytania.

1. **Czy obwód znajduje się na tym krzemie?** Odpowiedź może wynikać
   z dokumentacji fizycznej danej rewizji, nawet jeżeli obwód odłączono.
2. **Czy da się zlecić mu pracę?** Potrzebna jest powtarzalna zależność
   wyniku od wejścia i stanu, z wykluczeniem obliczeń przez CPU.
3. **Czy skorzysta na tym sterownik?** Dopiero tu liczą się poprawność
   po zmianie kontekstu, zgodność i koszt przesyłania stanu.

Gdy dwa warianty krzemu zachowują się identycznie dla każdego dostępnego
wejścia, samo oprogramowanie ich nie odróżni. Dotyczy to np. bloku
trwale odłączonego od magistrali. Ujemny wynik zawsze opisujemy wraz
z trybem i rewizją.

## 1. Pierwszy trop z danych, które już mamy

W [GEOPROBE](../tools/tecra/bench/geoprobe.c) przed każdą próbą ustawiano
format FFC3E020h, czyli pięć słów na wierzchołek. W krótkim opisie od
7FD0 do 7FD4 jest **dokładnie pięć słów**. Jeżeli parser bierze je
za zwykłe dane wierzchołka, kolejne X wypada na 7FD5. Układ następnych
dwóch słów daje niezależne przewidywanie.

| Zapis z `work/tl/geo-d.txt` | X z 2A00 | Y z 2A04 | Z z 2A08 |
| --- | --- | --- | --- |
| twice | 7FD50000 | FFC3E020 | FFE88081 |
| 32 bytes | 7FD50000 | FFC3E020 | FFE88081 |
| command first | 7FD50000 | FFE88081 | FFC3E020 |
| 20 bytes | 7FD50000 | FFE88081 | FFC3E020 |

Zmiana kolejności komendy i formatu zamieniła też odczyty Y i Z.
Zmiana kroku bufora 20 ↔ 32 B tego nie zrobiła. To pasuje do modelu,
w którym strumień jest pobierany jako dane wierzchołków. Pozostaje
też możliwość, że sprzęt pochłonął pierwsze pięć słów inaczej.
Nie da się tego rozstrzygnąć z samego X.

**Ważna różnica długości.** Po wspólnych 24 DWORD stanu wariant
z jednym trójkątem ma 12 DWORD. Dwa trójkąty dają 15, po wyrównaniu
16. Wariant z NOP-em przed opisem ma 13, po wyrównaniu też 16.
W logach `geo-a.txt` i `geo-g.txt` krótka próba pozostawia poprzednie X.
W dłuższych próbach z `geo-d.txt` i `geo-n.txt` pojawia się 7FD5.
Próg 15 odpowiada trzem rekordom po pięć słów. To hipoteza o chwili
ujawnienia wyniku. Alternatywy to wyrównanie listy i opóźnienie zatrzasków.
Nie zakładamy, że NOP jest neutralny wewnątrz niedokończonego rekordu.

## 2. Najpierw ustalić, co naprawdę czyta układ

**Priorytet 1. Przesunąć granicę rekordu.** To najbardziej informacyjna
próba, zanim zaczniemy szukać macierzy. Najpierw na znanych danych
podawanych bezpośrednio trzeba ustalić, który wierzchołek i z jakim
opóźnieniem pokazują 2A00 i 2A40. Każdy dostaje odrębne X, Y i kolor.
Historia [TLPROBE](12-tnl.md) pokazuje, że pojedynczy odczyt może być stary.

Następnie porównać ten sam początek opisu przy uprzednio ustawionym
formacie pięcio- i siedmiosłowowym. Za każdym razem zachować poprawną
granicę startu, tę samą długość DMA i kolejność dalszych słów.
Najpierw odtworzyć znany przypadek z krótkim opisem. Dla długiego
opisu [6077](20-7fd5-i-bufor-6077.md) przy założeniu, że wszystkie słowa
od 7FD0 są danymi, przewidywane początki kolejnych rekordów są następujące.

| Rozmiar | Indeksy DWORD od 7FD0 | Co powinno wejść na pozycję X |
| --- | --- | --- |
| 5 | 0, 5, 10, 15 | 7FD0, 7FD5, połówki nr 4 i 9 z 7FD6 |
| 7 | 0, 7, 14 | 7FD0, połówki nr 1 i 8 z 7FD6 |

Numeracja od zera. Współczynniki trzeba dobrać tak, by przewidywane
fragmenty różniły się bitowo. Porównać całe trójki XYZ z uwzględnieniem
konwersji liczbowej rozpoznanej w kontroli. Jeżeli granice przesuną się
zgodnie z tabelą, w tym trybie nie ma podstaw szukać efektu macierzy
w obrazie. Jeśli granice są niezależne od starego formatu, trzeba
sprawdzić również hipotezę pomijania nieznanego polecenia. Samo zniknięcie
znacznika ze slotu nie dowodzi wykonania polecenia.

**Priorytet 2. Dowieść pobrania bez polegania na obrazie.** Własny
bufor powinien zawierać dwa zestawy niepowtarzalnych, skończonych
współrzędnych i kolorów, których wzorców bitowych nie ma w liście.
Zachować identyczną listę i ten sam adres. Po zakończeniu poprzedniej
pracy zamienić tylko zawartość bufora A → B → A i zapewnić widoczność
zapisów jak w [agplist.h](../tools/tecra/bench/agplist.h).
Druga kontrola zmienia wyłącznie indeksy przy jednej zawartości.

* Podążanie wartości w 2Axx lub obrazu za danymi oraz indeksami
  potwierdzi pobieranie. Nadal może to być wyłącznie pobieranie XYZRHW.
* Jeżeli brak obrazu i śladu w 2Axx, dodatkową obserwacją byłby pasywny
  zapis transakcji AGP na stanowisku z dostępną magistralą. Bufor,
  lista i tekstury muszą mieć rozłączne zakresy. Zmiana indeksów powinna
  przenosić odczyty między odległymi fragmentami bufora, po uwzględnieniu
  odczytu z wyprzedzeniem. Sam ruch do bufora dowodzi co najwyżej DMA.
  Na płycie Tecry fizyczny dostęp do magistrali może być niepraktyczny.

Nie wymaga to działającego T&L w oryginalnym sterowniku. Trzeba jednak
odróżnić adres widziany przez GPU od adresu liniowego, sprawdzić pokrycie
całego zakresu indeksów i rozmiar kroku zgodnie z dokumentem 20.

## 3. Zmierzyć funkcję układu, zanim przypiszemy nazwy bitom

**Priorytet 3. Rozdzielić viewport, W i przycinanie.** Po potwierdzeniu
drogi danych pozostawić stały prostokąt przycinania, wyłączyć tekstury,
mgłę, mieszanie, odrzucanie ścian i test Z. Obserwować cały cel.
Oddzielnie zachować kontrolę ekranową i kontrolę CPU dla każdego modelu.
Użyć asymetrycznego trójkąta wewnątrz okna, następnie zmieniać tylko
jeden z sześciu współczynników 7FD6. W pierwszej serii zmienić
przesunięcie X o 8. W drugiej zmienić skalę X przy stałym środku.
Przesunięcie wszystkich trzech krawędzi i zmiana ich nachylenia dają
więcej informacji niż sama liczba pikseli albo zmiana obcięcia.

Przykład obliczeniowy dla celu 128×128, skali X = 64, przesunięcia X = 64,
wejściowego X = 1/4 oraz czwartej składowej q. Pozostałe wierzchołki
powinny być rozróżnialne, np. o XY (−1/4, −1/4), (1/4, −1/8), (0, 1/4).
Zmiana q jednego wierzchołka daje trzy rozłączne przewidywania.

| Co robi układ | q = 1 | q = 2 | q = 1/2 |
| --- | ---: | ---: | ---: |
| Tylko odwzorowanie X na ekran | 80 | 80 | 80 |
| Traktuje q jako W i dzieli X przez q | 80 | 72 | 96 |
| Traktuje q jako RHW i mnoży X przez q | 80 | 96 | 72 |

Wartości to współrzędne geometryczne przed regułą pokrycia pikseli.
Jeśli wejście jest już ekranowe, te małe współrzędne mogą dać pusty
obraz. Dlatego nie wolno uznać pustego obrazu za wynik żadnego wiersza.
Potwierdzenie dzielenia wymaga jeszcze zachowania pozycji po pomnożeniu
wszystkich XYZW jednego wierzchołka przez wspólną dodatnią liczbę.
Osobno sprawdzić znak Y, skalę Z i przesunięcie Z z kontrolowanym
buforem głębokości. Oświetlenie i macierze nie są do tych prób potrzebne.

**Priorytet 4. Szukać macierzy przez zmianę osi.** Gdy pojawi się
kandydat na bank stałych z rozpoznanym sposobem ładowania, pierwszą
zmianą po macierzy jednostkowej powinno być ścinanie `X′ = X + Y/2`.
Dwa wierzchołki z tym samym X i różnymi Y przesuną się inaczej.
Viewport z sześciu niezależnych skal i przesunięć nie odtworzy tej
zależności. Zmiana znaku i powrót do jednostkowej muszą odwrócić efekt.
Następnie sprawdzić `X′ = X + Z/2`, a potem wpływ składowej na W.
Wierzchołki, indeksy, mapę pól i viewport utrzymać bitowo identyczne.
Potwierdzone ścinanie daje dowód mieszania osi. Dopiero seria niezależnych
zmian współczynników pozwoli przypisać pełną transformację 4×4.

**Priorytet 5. Oddzielić światło od interpolacji kolorów.** Po ustaleniu
wejścia normalnych i parametrów światła wybrać jedno światło kierunkowe,
materiał diffuse, zerowe ambient, emisję i specular. Wierzchołki mają
jednakowy kolor, ale normalne +X, −X i +Y. Przy zmianie kierunku światła
z +X na −X, a potem +Y, maksimum jasności powinno wędrować między
wierzchołkami. Porównać obie konwencje znaku. Przy wyłączonym świetle
efekt powinien zniknąć.

Dodatkowo na krawędzi między +X a −X wynik interpolacji dwóch oświetlonych
wierzchołków w połowie wynosi około 1/2. Obcięcie ujemnego iloczynu
skalarnego dopiero po interpolacji daje tam 0 przy liniowej interpolacji
bez normalizacji. Porównać pas pikseli po obu stronach środka, przy
stałym W. To pomaga rozdzielić oświetlenie wierzchołków od efektu
tekstury lub obliczeń na fragmentach.

## 4. Gdzie szukać wejścia, którego nie używa sterownik

| Metoda | Co może ujawnić | Granica wniosku |
| --- | --- | --- |
| Materiały walidacji układu | Szukać wzorców fabrycznych 3D, par strumień–oczekiwany CRC, opisu testów produkcyjnych, listy błędów rewizji, TRM i SPG. Najcenniejsza byłaby nazwa bloku razem z warunkiem uruchomienia i danymi wejściowymi | Sam wynik autotestu lub nazwa modelu nie identyfikuje operacji |
| Kolejka 256 KiB w VRAM jako możliwy ślad zapisów | [ENGTEST q](05-testy-na-tecrze.md) wskazuje działającą kolejkę zapisów 2D. Na wydzielonym obszarze można w przyszłości sprawdzić, czy po zwykłej pracy MMIO pozostają rozpoznawalne pary adres–dane. Najpierw porównać dwa znane stany 2D, potem znany zapis 3D | Nie wiemy, czy kolejka zachowuje treść i na którym etapie działa. Może zawierać wyłącznie polecenia wejściowe. Nie zakładać, że zapisuje wynik dekodowania AGP. Nie łączyć obu trybów w ciemno |
| Zdjęcie struktury dokładnie tej rewizji | Porównać zdjęcia już odsłoniętych układów, oznaczenie maski, powtarzalne bloki obliczeniowe, połączenia z pobieraniem danych i setupem. Szukać też opisanych planów krzemu i dokumentacji projektowej | Sama fotografia ani podobny kształt bloku nie dowodzą T&L. Mocny dowód wymaga powiązania logiki mnożenia i akumulacji z pozycjami, stałymi oraz ścieżką wyjściową. Bez ingerencji w Tecrę |

Nie ograniczałbym poszukiwań do programu jak w XP4. Dla stałofunkcyjnej
jednostki wystarczą dane wejściowe, stan operacji i droga do setupu.
[Załącznik Trident–XGI, s. 26–29](https://contracts.justia.com/companies/trident-microsystems-inc-38452/contract/887617/)
odrębnie opisuje setup, efekty oświetlenia w rasteryzatorze i programowalną
geometrię XP4. Nie podaje interfejsu nieujawnionego bloku 9910.

## 5. Reguła zakończenia

Na obecnym etapie największą wartość ma rozróżnienie **odczytu listy
jako wierzchołków, pominięcia pakietu i rzeczywistego pobrania z bufora**.
Równolegle warto szukać danych fizycznych i fabrycznych. Brak użytecznego
7FDx zamyka tę drogę obserwacji w danym trybie. Nie rozstrzyga o osobnym
porcie ani o istnieniu obwodu.

W [poprzednich próbach](12-tnl.md) nastąpił zastój. Nie przemiatać
losowych rejestrów MMIO, nie zgadywać adresów DMA, nie zmieniać zegarów
ani strapów. Dla przyszłych prób potrzebne są wydzielone bufory,
kontrola przed i po, zapis pełnego stanu wejściowego, limit oczekiwania
i przerwanie serii po utracie synchronizacji. Oryginalny 6046 i 6077
mają różne układy struktur. Nie przenosić między nimi offsetów narzędzi.
