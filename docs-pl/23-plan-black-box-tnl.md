# Plan badań black-box T&L na CyberBlade XP 9910 rev. 63h

17.12.2026 · Toshiba Tecra 8200 · Win98 SE · HAL 6046 w trybie new · RGB565

**Pierwsza sesja ma rozstrzygnąć, czy układ traktuje 7FDx jako opis
bufora, czy jako współrzędne wierzchołków.** Pierwszym dowodem użytecznej
funkcji będzie wynik zależny wyłącznie od zawartości wskazanego bufora.
Próby transformacji zaczynają się po potwierdzeniu drogi danych.

**Aktualizacja 18.12.2026.** [Wyniki i korekta K2](24-tnl-pomiary-9910.md).
Poniżej pierwotny plan. Nie wykonywać K2 z pojedynczym wierzchołkiem
po trójkącie ani list pozostawiających niepełny prymityw. Kalibracja
w tej postaci doprowadziła do zastoju. Użyć pełnych trójkątów VBTRACE.
Oznaczenia poniżej są identyfikatorami prób, a nie opcjami istniejących
programów. [Dokument 22](22-jak-wykryc-tnl-w-9910.md) opisuje hipotezy,
[dokument 12](12-tnl.md) zawiera historyczne wyniki i ograniczenia.

## 1. Kolejność i decyzje

| Etap | Pytanie | Warunek przejścia | Gdy warunek nie zachodzi |
| --- | --- | --- | --- |
| K | Czy obraz, format i odczyty są wiarygodne? | K0–K2 zgodne z wzorcami | Poprawić narzędzie. Nie wysyłać 7FDx |
| P | Czy granice danych zależą od poprzedniego formatu? | Zakończona i powtarzalna próba P, bez utraty synchronizacji | Po zastoju koniec sesji. Po stabilnym wyniku jak dla danych bezpośrednich rozważyć drugi wariant opisu |
| B | Czy GPU pobiera wskazane rekordy? | Zawartość bufora i indeksy niezależnie sterują wynikiem | Zakończyć tę drogę. Zbadać źródło adresu i stan początkowy |
| V | Czy GPU przelicza współrzędne na ekran? | Przesunięcie i skala działają zgodnie z osobnymi wzorcami | Sprawdzić model ekranowy oraz W bez viewportu |
| W | Czy układ dzieli przez W lub mnoży przez RHW? | Trzy przewidywane obrazy i kontrola równoważności | Raportować tylko potwierdzone operacje |
| M, L | Czy GPU miesza osie lub wylicza oświetlenie? | Znany sposób ustawienia odpowiedniego stanu i zgodność z wzorcami | Oznaczyć brak znanego wejścia. Te próby są dziś zablokowane |

M i L są niezależne. Jeżeli odkryjemy oddzielny port geometrii, zaczynamy
dla niego od własnej kontroli wejścia. Nie wymagamy wtedy działającego 7FDx.

## 2. Co przygotować przed pierwszą sesją

**Gotowe.** [TLPROBE](../tools/tecra/bench/tlprobe.c) ma kalibrację
formatów i próbę granic rekordu. [GEOPROBE](../tools/tecra/bench/geoprobe.c)
ma kontrolę obrazu 64×64, zbiera wybrane sloty i potrafi wysłać krótki
opis. Tryb `c` każdego z nich nadaje się do oddzielnego sprawdzenia
stanowiska. TLPROBE używa też palety, więc nie wplatać go w pomiar P.

**Do zaimplementowania.** Osobny program pomiarowy na bazie
[agplist.h](../tools/tecra/bench/agplist.h), bez zmian w HAL-u i ICD.
Obecne `draw()` synchronizuje zawsze formatem FFC3E020h, a tryb `d`
zmienia więcej niż jeden parametr. Kod 11 łączy różne przyczyny.
Nowy program powinien spełnić pięć warunków.

1. Jeden badany wariant na uruchomienie, z kontrolą przed i po.
   Sekwencja porównawcza A–B–A składa się z trzech oznaczonych uruchomień
   z jednakowym stanem początkowym. Jeżeli zmieni się adres bufora lub
   celu, parę odrzucić albo wykonać jako trzy oddzielne listy w jednej
   rezerwacji z kontrolą pomiędzy nimi. Zapisywać faktyczne różnice.
2. Przed wysłaniem zbudować listę w RAM. Zapisać plan i identyfikator
   przypadku na dysku przed wejściem pod blokadę. Słowa faktycznej listy,
   bufor i obraz zebrać do RAM, pliki zapisać po zwolnieniu blokady.
   Brak wyniku przy istniejącym planie oznacza przerwaną próbę.
3. Rozdzielić format synchronizacji od formatu wewnątrz listy.
   Rejestrować liczbę DWORD przed i po wyrównaniu. Dopełnienie jawne.
   Nie dokładać znaczników w środku nieznanego rekordu.
4. Po bezczynności zebrać 2370h, 2800h, 2818h, 281Ch oraz wszystkie
   DWORD od 2A00h do 2AACh. Obraz celu zachować w RGB565 bez paddingu
   wierszy. Policzyć różnice piksel po pikselu, obwiednię i liczbę pikseli
   każdego koloru. Wystarczają odczyty znane z [MMIOSCAN](08-rejestry-3d.md).
5. Osobno raportować ukończenie DMA, stan po próbie, poprawność kontroli
   i dopasowanie hipotezy. Nie traktować kodu wyjścia 0 jako dowodu T&L.

### Obowiązkowe warunki stanowiska

* Przed sesją zapisać pracę, zamknąć aplikacje 3D i zapowiedzieć użytkownikowi
  rodzaj próby, przewidywany czas i ryzyko zawieszenia. Rysujemy do
  powierzchni poza ekranem. Żadnej automatycznej serii po błędzie.
* Potwierdzić ID, rewizję, aktywny HAL i wersję oryginału, tryb new,
  16 bpp bez ditheringu, brak innego właściciela GPU i pusty pierścień.
  Sprawdzić warunki `borrow()`, bit 18 G+56h i aktywny adres AGP.
  Offsety narzędzia dotyczą 6046. Z 6077 bierzemy wyłącznie opis poleceń.
* Zachować blokadę powierzchni, kontrolę jej adresu, pitchu i zakresu
  VRAM. W pierwszym MiB pożyczonego bufora lista zajmuje najwyżej 4 KiB,
  VB zaczyna się od +10000h. Sprawdzić granice i brak przepełnienia
  dla każdego indeksu, także po zmianie kroku. Adres GPU wyliczyć z bieżącej
  rezerwacji. Nie kopiować adresów z dawnych logów.
* Zachować opróżnienie buforów zapisów WC, pięć kolejnych odczytów
  bezczynności i limit 200 ms z `wait_done()`. To limit aktywnego
  oczekiwania, bez gwarancji powrotu z zablokowanego odczytu MMIO.
* Po przekroczeniu limitu, utracie synchronizacji albo naruszeniu bufora
  **koniec sesji**. Nie wysyłać nawet listy kontrolnej i nie nadpisywać
  pamięci, którą wciąż może czytać GPU. Zachować ostatni zapis. Po odzyskaniu
  sprawności zacząć od K0. Przy normalnym końcu przywrócić pożyczony
  obszar i format po bezczynności. Ponowić inicjalizację stanu 3D przed
  dalszym użyciem. Nie zakładać odtworzenia rejestrów tylko do zapisu.

## 3. Sesja pierwsza. Kontrole K i parser P

### K0–K2

| ID | Bodziec | Oczekiwany wynik |
| --- | --- | --- |
| K0 | Kontrola GEOPROBE, tło 1234h, zielony 07E0h, XY (8,8), (48,8), (8,48), Z=1/4, RHW=1 | 820 pikseli, 0 różnic z historyczną maską, środek (20,20) zielony |
| K1 | Ten sam tor bezpośredni, X pomnożone przez 2 na CPU | 1368 pikseli, 1132 różnice względem K0, 0 względem wzorca K1. Po powrocie K0 znów 820 |
| K2 | Dla obu formatów poniżej podać kolejno trzy różne rekordy z X=8, 24, 40 i Y=12, 20, 28. Odczytać sloty po każdej zakończonej liście i po identycznym powtórzeniu | Ustalone przypisanie slotów i opóźnienie. Odczyt musi rozróżniać co najmniej dwie kolejne znane trójki XYZ. Brak stabilności wyłącza wnioskowanie ze slotów |

W K2 dla rekordu nr 0, 1, 2 przyjąć odpowiednio Z=1/8, 1/4, 1/2,
RHW=1, kolory czerwony, zielony, niebieski. Dla dłuższego formatu
UV=(1/4,3/4). Każda lista ma dokładnie 8 DWORD. Dla F5 to format,
pięć danych i dwie kopie F5. Dla F7 to format i siedem danych.
Odczyt po zakończeniu listy, przed kolejną synchronizacją.
2A80h ma inny układ od 2A00h i 2A40h. Nie łączyć ich przy ocenie.

### Stałe przypadków P

* F5 = FFC3E020h, F7 = FFC3EC20h. Osobna lista synchronizująca
  zawiera 32 kopie wybranego formatu. Sprawdzić dolne 18 bitów 2818h.
* Stan z `setup()` GEOPROBE dla celu 64×64, 24 DWORD. Po nim opis,
  komenda FFE88081h, format F5, indeksy DWORD 0, 1, 2 i 7FD04210h.
  W **obu** przypadkach poprzedni format zmienia się wyłącznie w liście
  synchronizującej. Kolejność komenda–format odpowiada emiterowi 6077.
* Rekord 20 B jak K0. Opis krótki S ma sześć słów
  `7FD02C0B, 7FD1llll, 7FD2hhhh, 7FD33210, 7FD40004, 7FD50000`.
  `llll` i `hhhh` to dolna i górna połowa adresu GPU bufora.
* Opis rozszerzony E zmienia ostatnie słowo na 7FD50200h i dokłada
  12 słów 7FD6. Dla każdej liczby float32 najpierw dolne 16 bitów,
  potem górne. Na początek użyć (1,1,1,0,0,0). To hipoteza neutralnego
  viewportu. Nie zmieniać oddzielnie bitu 9 i liczby słów, dopóki
  nie znamy reguły określającej długość pakietu.

### Kolejność wysyłki i przewidywania

| ID | Opis | Synchronizacja | Cała lista | Przewidywane XYZ **drugiego** rekordu, jeśli od 7FD0 idą zwykłe dane |
| --- | --- | --- | ---: | --- |
| P1 | S | F5 | 36 DWORD | 7FD50000, FFE88081, FFC3E020 |
| P2 | S | F7 | 36 DWORD | FFC3E020, 00000000, 00000001 |
| P3 | E | F5 | 48 DWORD | 7FD50200, 7FD60000, 7FD63F80 |
| P4 | E | F7 | 48 DWORD | 7FD63F80, 7FD60000, 7FD63F80 |

To przewidywania dla słów wejściowych. K2 wskazuje, czy i gdzie
widać dany rekord. Liczby o nietypowym wykładniku mogą się zmienić
w zatrzaskach. Zgodność oceniać razem z pozycjami słów i konwersją,
którą daje kontrola. Sam brak dosłownej zgodności nie potwierdza dekodowania.

1. Wykonać K0, K1, K0, K2. Następnie P1 → P2 → P1. Po każdym P
   najpierw odczyt, potem kontrola K0 po odzyskaniu granicy rekordu.
   Jeśli widać prawidłowy trójkąt albo dane z VB, przejść od razu do B.
2. Przy starych slotach w krótkiej liście porównać P1 i P2 z wariantem
   po **dwa** komplety indeksów 0,1,2. Za terminatorem jedno jawne
   F5 do wyrównania (40 DWORD łącznie). Powtórzyć w odwrotnej kolejności.
   Wynik porównywać wewnątrz pary o tej samej długości. Przejście 36→40
   zmienia też liczbę indeksów, więc nie dowodzi progu DMA.
3. Po sprawnej kontroli, jeśli S nie dał pobrania, osobno dopuścić
   P3 → P4 → P3. To pierwsze użycie rozszerzenia 6077 na tym stanowisku.
   Nie odtwarzać w ciemno zawartości innych rejestrów z 6077.
4. Jeśli po P stan jest prawidłowy, wykonać B1 nawet przy pustym obrazie.
   Gdy w obu formatach przewidywane słowa zmieniają położenie zgodnie
   z modelem i brak reakcji na dane VB, zamknąć ten wariant jako
   **zgodny z interpretacją bezpośrednią**.

### Kontrola starego wyniku

K0 i grupa A w B1 zawierają te same pozycje. Dlatego przed każdym P
i B po kontroli K0 zostawić w slotach znany rekord K2 spoza badanego VB.
Wyczyścić cel do 1234h, potwierdzić odczytem tła, wykonać synchronizację
i zapisać sloty tuż przed badaną listą. Po liście najpierw zebrać wynik,
dopiero potem wykonać kolejne polecenia. Jeżeli obraz pozostał pusty
i sloty są stare, powtórzyć raz z innym rekordem K2 przy identycznej
liście i VB. Gdy odczyt podąża za rekordem K2, oznaczyć **stare dane**.
Gdy oba odczyty są jednakowe mimo różnych stanów początkowych, sprawdzić
ich zgodność z tabelą P i B1. Bez dopasowania wynik jest nierozstrzygnięty.

## 4. Sesja druga. Pochodzenie danych B

Użyć stabilnego wariantu P. Adres bazowy, rozmiar, mapa, komenda,
viewport i stan rasteryzatora stałe. Bufor zawiera sześć rekordów.
Grupa A ma XY jak K0. Grupa B to A przesunięte o (+8,+4). Na początku
wszystkie wierzchołki są zielone. Obie maski mają 820 pikseli,
dlatego sama liczba pikseli nie rozróżnia grup.

| ID | Zmienna | Sekwencja | Kryterium |
| --- | --- | --- | --- |
| B1 | Wyłącznie XY w rekordach 0–2 | A → B → A, indeksy 0,1,2 | Identyczna binarnie lista. Obraz przesuwa się i wraca lub unikatowe XYZ w slotach idą za zawartością |
| B2 | Wyłącznie trzy indeksy | Stały VB z A i B, 0,1,2 → 3,4,5 → 0,1,2 | Obraz lub sloty wybierają odpowiednią grupę. Przejrzeć różnicę listy |
| B3 | Wyłącznie kolor rekordów 0–2 | Zielony → czerwony → zielony przy stałym A | Maska identyczna, kolor wnętrza 07E0h → F800h → 07E0h |
| B4 | Dane nieużywane | Zmienić wyłącznie grupę B przy indeksach 0,1,2 | Brak zmiany obrazu i wybranych współrzędnych |

Każdą dodatnią serię potwierdzić odwróconą kolejnością B–A–B po ponownej
inicjalizacji. W B1 i B3 porównać bajty listy, w B2 bajty VB. Jeżeli
obraz jest pusty, dla dowodu pobrania ze slotów wymagane są dwie różne
trójki współrzędnych z VB, których nie zawiera lista, oraz poprawne B2
i B4. Dla takiej kontroli użyć w A i B różnych ułamkowych Z przy
wyłączonym teście Z, w osobnej serii. Bez wiarygodnego obrazu nie
przechodzić do oceny V i W na podstawie pikseli.

**Gdy brak pobrania.** Sprawdzić najpierw zgodność mapy i adresu
z [dokumentem 20](20-7fd5-i-bufor-6077.md). Jedyna przewidziana
alternatywa formatu to pełny wariant 32 B z ośmioma polami z próby
`g`, uzupełniony o rozszerzenie E. Krok, mapa, format i dane zmieniają
się razem, więc traktować go jako osobną konfigurację, z własną kontrolą
bezpośrednią. Jeśli również zawiedzie, przerwać poszukiwanie przez
ten interfejs do uzyskania nowej przesłanki. Nie skanować rejestrów.

## 5. Sesja trzecia. Rozdzielenie viewportu i W

Tylko po pozytywnym B. Dla 7FD6 wymagany działający wariant E.
Cel 128×128, granice przycinania stałe, bez tekstur, mgły, testu
głębokości, mieszania, ditheringu i odrzucania ścian. Zmiana rozmiaru
wymaga nowych kontroli w tej samej rozdzielczości. Zanim użyjemy
współrzędnych znormalizowanych, sprawdzić trójkąt ekranowy z B.

**Wzorce.** Dla każdego modelu policzyć na CPU ekranowe XY i narysować
je znaną drogą bezpośrednią. Porównać cały obraz z tym wzorcem.
Oczekujemy zera różnic. Przy różnicach wyłącznie na krawędzi podać
ich liczbę i zachować wynik jako niejednoznaczny do wyjaśnienia reguły
pokrycia. Nie dobierać tolerancji po obejrzeniu wyników.

Wejście V0 to XY (−1/4,−1/4), (1/4,−1/8), (0,1/4), Z=1/4, q=1.
q oznacza czwarte pole bez założenia jego semantyki. Współczynniki
7FD6 w kolejności z [dokumentu 18](18-xp2-i-viewport-6077.md)
wynoszą (64,48,1,64,64,0).

| ID | Jedyna zmiana względem V0 | Przewidywane ekranowe XY dla dodatniej osi Y |
| --- | --- | --- |
| V0 | brak | (48,52), (80,58), (64,76) |
| V1 | przesunięcie X 64 → 72 | (56,52), (88,58), (72,76) |
| V2 | skala X 64 → 32 | (56,52), (72,58), (64,76) |
| V3 | przesunięcie Y 64 → 72 | (48,60), (80,66), (64,84) |
| V4 | skala Y 48 → 24 | (48,58), (80,61), (64,70) |

Dla ujemnej osi porównać z drugim zestawem `Y = przesunięcie − skala × y`.
Po każdym wariancie wrócić do V0. Dowód viewportu wymaga przesunięcia
oraz zmiany skali w odpowiedniej osi. Ubytek części obrazu przez obcięcie
nie wystarcza.

**W1–W3.** Zmieniać tylko q drugiego wierzchołka. Dla dodatniej osi Y
przewidywania są poniżej. Pozostałe dwa wierzchołki muszą pozostać stałe.

| Próba | q | Pominięcie q | Dzielenie przez q | Mnożenie przez q |
| --- | ---: | --- | --- | --- |
| W1 | 1 | (80,58) | (80,58) | (80,58) |
| W2 | 2 | (80,58) | (72,61) | (96,52) |
| W3 | 1/2 | (80,58) | (96,52) | (72,61) |

W4 sprawdza wynik niezależnie. Podwoić XYZ drugiego wierzchołka.
Przy dzieleniu przez q przyjąć q=2, przy mnożeniu q=1/2.
W obu przypadkach powinien wrócić obraz W1. Przy braku działania V
użyć osobnego ekranowego trójkąta (8,8), (40,16), (8,48), z tymi
samymi q. Trzy możliwe pozycje drugiego punktu to (40,16), (20,8)
i (80,32). Gdy B działa tylko dla S, użyć wyłącznie tej wersji.

## 6. Dalsze sesje warunkowe

**M wymaga zidentyfikowanego sposobu załadowania macierzy.** Sam adres
portu XP4 go nie zapewnia. Przy stałym VB, q=1 i stałym V0 kolejno
ustawiać macierz jednostkową, ścinanie X o +Y/2, jednostkową, ścinanie o −Y/2
i jednostkową. Dla dodatniej osi X i trzech pozycji V0 oczekiwane X wynoszą kolejno
(48,80,64), (40,76,72), (48,80,64), (56,84,56), (48,80,64).
Następnie zmienić zależność na X+Z/2 dla różnych Z. Wartości VB
i mapy muszą pozostać identyczne. Dowód mieszania osi nie wystarcza
jeszcze do ogłoszenia pełnej macierzy 4×4.

**L wymaga rozpoznanego wejścia normalnych i kierunku światła.**
Stałe pozycje, białe diffuse, czarne ambient, emisja i specular,
normalne +X, −X, +Y. Kierunki +X, −X, +Y mają kolejno przenosić
maksimum między wierzchołkami. Porównać z obrazami z kolorami policzonymi
na CPU dla obu konwencji znaku kierunku. W kontroli odłączyć światło
i powtórzyć zmianę kierunku. Na krawędzi między przeciwnymi normalnymi
porównać też interpolację według [dokumentu 22](22-jak-wykryc-tnl-w-9910.md).
Przy braku formatu normalnych nie zastępować ich słowami koloru.

## 7. Format dowodu i zakończenie

Jeden katalog na próbę pod `work/results/tnl/<sesja>/<id>-<powtórzenie>/`.
Pliki poniżej są specyfikacją nowego programu.

| Plik | Zawartość |
| --- | --- |
| `plan.txt` | ID, hipoteza, zmienna, przewidywania, wersje, ABI, parametry celu i ryzyko |
| `sync.bin`, `list.bin`, `vb.bin` | Faktyczne wejścia wraz z wyrównaniem, długościami i adresami w raporcie |
| `pre.txt`, `post.txt` | Stan przed i po, sloty, czas, wynik synchronizacji i kontroli |
| `image.565`, `reference.565` | Obraz oraz wybrany wzorzec z metadanymi rozmiaru |
| `verdict.txt` | Liczba różnic dla każdego modelu, lista zmienionych DWORD, wynik i dozwolony kolejny krok |

Rozróżnić wynik **potwierdzony**, **sprzeczny z modelem w tym trybie**,
**nierozstrzygnięty**, **przerwany** i **brak znanego wejścia**.
W raporcie końcowym osobny wiersz dla parsera, pobrania, viewportu,
W, macierzy i światła. Nie zmieniać caps ani ścieżki produkcyjnej
na podstawie samego wyniku B, V lub W.
