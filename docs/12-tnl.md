# Sprzętowe T&L w CyberBlade XP (aktualizacja 17.12.2026)

**Wniosek dla Tecry 8200, 1023:9910 rev. 63, subsystem 1179:0001.**
Trident deklaruje adaptacyjny podział T&L z CPU także dla **osobnego
CyberBlade XP**. Dotychczasowy wniosek o prawdopodobnym braku użytecznej
jednostki w tej rewizji był zbyt mocny. Otwarte pozostają zakres operacji
w krzemie i sposób ich uruchomienia. Badane HAL-e 9910 nie udostępniają
sprzętowego T&L w Direct3D. Pozostawiamy geometrię na CPU i nie zmieniamy
deklaracji HAL-a.

[Plan wykrycia funkcji pominiętych przez sterownik](22-jak-wykryc-tnl-w-9910.md)
rozróżnia obecność obwodu i możliwość jego uruchomienia. Zawiera też
nową interpretację dawnych odczytów 7FD5 oraz kryteria rozpoznania
dzielenia przez W, mieszania osi i oświetlenia.

**Nowy ślad w Win98 6077.** [Dokument 18](18-xp2-i-viewport-6077.md)
opisuje sześć współczynników viewportu i głębokości wysyłanych przez 7FD6.
Wcześniejsze próby na Tecrze nie objęły tego wariantu. Wciąż nie wiadomo,
jak sprzęt używa tych danych.

**Porównanie z XP4.** [Dokument 19](19-xp4-tnl.md) pokazuje rozdział
programu wierzchołków, stałych i viewportu w XP4. Pola B6h–BBh mają tę
samą kolejność co sześć wartości 7FD6 w 6077. W ścieżce D3D dla XYZ
różnią się m.in. znakiem skali Y. To wzmacnia hipotezę o odwzorowaniu
na ekran, ale nie rozstrzyga o obsłudze macierzy lub świateł przez 9910.

[Dalsza analiza sterowników i VBIOS 1.70 Tecry 8200](17-tnl-sterownik-i-vbios.md)
obejmuje też desktopowy Blade XP, obsługę normalnych w HAL-u, ścieżki
OpenGL i kod startowy 9910 z aktualizacji systemowej Toshiby 1.60.

## Skąd pochodzi informacja

- **Trident Microsystems, CyberBLADE XP, Product Brief, listopad 2001**,
  plik `cyberbladexp.pdf` dostarczony przez użytkownika, s. 1, kolumna prawa,
  ostatni punkt „DirectX 7.0”. Producent pisze „Adaptive sharing of transform
  & lighting processing with CPU”. Nagłówek „NOTEBOOK SOLUTIONS–discrete”,
  logo XP i schemat z s. 2 identyfikują osobny procesor mobilny. Obsługa
  formatów wejściowych dla setupu jest osobnym punktem. To bezpośrednia
  deklaracja współpracy przy T&L. Brak podziału zadań, ID PCI i rewizji.
  Broszura dotyczy oferty dla notebooków Pentium 4. Na s. 2 producent
  wymienia Technical Reference Manual (TRM) oraz Software Programmer’s
  Guide (SPG). To dwa konkretne dokumenty do odnalezienia.
  SHA-256 dostarczonej kopii PDF
  `2e869a29cba0a381409514386de57ed03f9c370bacf10442f3cffa83cf045c53`.
- [ALi i Trident, M1644 Product Brief, wersja 0.61, s. 1–2](https://device.report/m/eadba6cfbe469d681b85fd273015f84c45decef951489175e30bb471b4f61e2b.pdf#page=1).
  We wstępie rzeczywiście jest deklaracja jednostki sprzętowego T&L w rdzeniu
  CyberBlade XP zintegrowanym z mostkiem M1644. Lista cech na s. 2 opisuje
  m.in. setup, cieniowanie i formaty wierzchołków. Brak interfejsu programowania
  i informacji o rewizjach. Przykład tej integracji to M1644M z
  [instrukcji serwisowej Portégé 2000](https://macdat.net/files/pdf/toshiba/service_manual/portege_2000.pdf#page=17).
- [Raport roczny Tridenta za 2002 r., sekcja Products](https://www.sec.gov/Archives/edgar/data/859475/000089161802004457/f84573e10vk.htm)
  rozróżnia osobny CyberBlade XP z zewnętrzną pamięcią, XPm, CyberALADDiN-T
  z rdzeniem XP i CyberALADDiN-P4 z rdzeniem XP2. Przy XP4 producent
  wprost wymienia sprzętowy vertex shader.
- [Opis CyberALADDiN-P4 w archiwum YJFY](http://www.yjfy.com/A/ALI/mainboardchipset/cyberaladdin-p4.htm)
  mówi o „partial hardware Transform and Lighting (T&L) unit” w M1672.
  To opis zintegrowanego układu. W kopii widnieje `XP?`. Dla identyfikacji
  rdzenia przyjmujemy XP2 według raportu Tridenta powyżej. M1671 w raporcie
  oznacza rdzeń mostka ALi użyty w projekcie. Nie przypisujemy sformułowania
  o częściowej jednostce bezpośrednio do 9910.
- [Załącznik techniczny do umowy Trident–XGI, s. 27–29](https://contracts.justia.com/companies/trident-microsystems-inc-38452/contract/887617/)
  przypisuje XP2 adaptacyjny podział pracy z CPU. Nie precyzuje, które
  operacje wykonuje GPU. Przy XP4 oddzielnie wymienia transformacje, mieszanie
  wierzchołków, oświetlenie i generowanie współrzędnych tekstur w vertex shaderze.
  Taki program może realizować funkcje klasycznego T&L. Nie trzeba do tego
  osobnego bloku o stałej funkcji.

## Pomiar na Tecrze

`TNLCAPS.EXE` wywołuje `IDirect3D7::EnumDevices` bez tworzenia kontekstu ani
zmiany trybu. Wynik na Win98 SE, `work/tl/tnlcaps.txt`, HRESULT 0, dwa urządzenia.

| Urządzenie | dwDevCaps | Rasteryzacja HW | T&L HW | VertexProcessingCaps | Światła | Macierze mieszania |
| --- | --- | --- | --- | --- | --- | --- |
| RGB Emulation | 0x00000551 | 0 | 0 | 0x3F | 0xFFFFFFFF | 4 |
| Direct3D HAL | 0x000ABE51 | 1 | 0 | 0x3F | 0xFFFFFFFF | 4 |

Brak osobnego `IID_IDirect3DTnLHalDevice`. [Dokumentacja D3DDEVICEDESC_V1](https://learn.microsoft.com/en-us/windows-hardware/drivers/ddi/d3dhal/ns-d3dhal-_d3ddevicedesc_v1)
opisuje, jak runtime składa dane dla aplikacji. Sprawdzamy przede wszystkim
`dwDevCaps & D3DDEVCAPS_HWTRANSFORMANDLIGHT` (0x00010000). Liczba świateł,
macierzy i `dwVertexProcessingCaps` z API obejmują tu możliwości programowe.
Samo odczytanie zwykłego HAL-a z D3DBENCH nie wykluczyłoby osobnego urządzenia.

## Porównanie binariów

Dwie lokalne wersje dla Windows 98 ([docs/03](03-analiza-sterownika-win98.md))
oraz osiem pakietów NT z Microsoft Update Catalog. Linki w tabeli prowadzą do
konkretnych wydań. Wersje według nazw adapterów w INF. Porównujemy domyślne
struktury w DLL, a pomiar runtime powyżej dotyczy tylko Tecry. Kolumna DP2 to
offset plikowy tablicy dyspozycji w DLL. Ostatnia kolumna liczy różne adresy
z literałów nagłówków pojedynczego zapisu z pełną maską.

| PCI 1023 | Wersja | CAB | DP2 | dwDevCaps V1 | T&L | 0x7F88 |
| --- | --- | --- | --- | --- | --- | --- |
| 9910 | 6.50.6046 | lokalny | 0x467B4 | 0x0002BE51 | 0 | 66 |
| 9910 | 6.50.6077 | lokalny | 0x57158 | 0x0002BE51 | 0 | 66 |
| 9910 | 6.4022 | [1047034](https://www.catalog.update.microsoft.com/ScopedViewInline.aspx?updateid=20c59293-d24c-4408-9d6e-e863deed59b7) | 0x535A8 | 0x0002BE51 | 0 | 66 |
| 9910 | 5.8126 | [1879556](https://www.catalog.update.microsoft.com/ScopedViewInline.aspx?updateid=908fd2e4-cda0-42c6-b709-ae5b75d3d755) | 0x5228C | 0x0002BE51 | 0 | 66 |
| 8820 | 6.4230 | [4286389](https://www.catalog.update.microsoft.com/ScopedViewInline.aspx?updateid=8f62c121-77d9-4e13-84e6-650c21388d6f) | 0x56724 | 0x0002BE51 | 0 | 68 |
| 8820 | 5.9123 | [4286756](https://www.catalog.update.microsoft.com/ScopedViewInline.aspx?updateid=bd3585b2-fb5e-4ccd-9f06-ef91b3ee0fb2) | 0x57678 | 0x0002BE51 | 0 | 68 |
| 9960 | 6.5103 | [6186057](https://www.catalog.update.microsoft.com/ScopedViewInline.aspx?updateid=7a38fbad-b058-4b50-9409-0d46a6beac6b) | 0x5D358 | 0x0002BE51 | 0 | 78 |
| 9960 | 5.8399 | [6186108](https://www.catalog.update.microsoft.com/ScopedViewInline.aspx?updateid=4e788133-e6a2-4bb5-b30e-19b518c45047) | 0x5DC68 | 0x0002BE51 | 0 | 78 |
| 2100 | 6.4823-104 | [5887821](https://www.catalog.update.microsoft.com/ScopedViewInline.aspx?updateid=b45a806e-f3b2-438d-8c12-9ed00589b8e9) | 0x9E128 | 0x020BBED1 | 1 | 0 |
| 2100 | 6.4823-120 | [6294605](https://www.catalog.update.microsoft.com/ScopedViewInline.aspx?updateid=1193b63e-4b4f-4d85-b1a5-92fe905da873) | 0x9EBA8 | 0x020BBED1 | 1 | 0 |

**Najmocniejszy dowód w kodzie** to obsługa konkretnych komend Direct3D.
W ośmiu HAL-ach serii XP, XP Ai1 i XP2 kody DP2 33–36 (`SETMATERIAL`,
`SETLIGHT`, `CREATELIGHT`, `SETTRANSFORM`) mają ten sam indeks co nieznane
polecenia. W tej samej tablicy rysowanie trójkątów, stan tekstur i Clear
mają własne wpisy. W obu wersjach XP4 każdy z czterech kodów ma odrębną
funkcję. Wpis transformacji przewiduje 68 bajtów na rekord, co odpowiada
identyfikatorowi i macierzy 4×4. Oba XP4 podają też 8 świateł, 4 macierze
mieszania i `dwVertexProcessingCaps = 0x7F`. W wersji 6.4823-120 inicjalizacja
caps zapisuje wersję vertex shadera 1.1 i 114 stałych. To dowód na odrębną
ścieżkę sterownika. Nie testowaliśmy fizycznej karty XP4.

**Czy można przenieść kodowanie komend?** W XP Ai1 dochodzą 0x2D18 i 0x2D1C
w sąsiedztwie stanu tekstur. XP2 dodaje jeszcze 0x2100, 0x212C, 0x2144,
0x2148, 0x214C, 0x2180, 0x2184, 0x2368, 0x2DC4 i 0x2F50. Nie widać
sekwencji ładowania macierzy i świateł. XP4 nie ma nawet wspólnego zestawu
literałów 0x7F88. Nie ustalono zgodności jego interfejsu geometrii z XP.
To zestawienie nie obejmuje adresów wyliczanych dynamicznie, serii, zapisów
bezpośrednich ani portów indeksowanych. [Odczyt MMIO](08-rejestry-3d.md)
też ma ograniczenie, bo część rejestrów stanu jest tylko do zapisu.

## Powtórzenie

Rozpakować każdy CAB do osobnego katalogu `work/tl/<numer>` przez
`cabextract -L -d work/tl/<numer> work/tl/<numer>.cab`. Nie uruchamiać
plików z pakietów. Pliki producentów i wyniki analizy zostają lokalnie.

```sh
python3 -I tools/tnlcompare.py work/files/trid9910.dll work/tecra/bak6077/TRID9910.DLL work/tl/*/tridxp*.dll
make -C tools/tecra/bench build/tnlcaps.exe
python3 -I tools/tecra/tecractl.py put tools/tecra/bench/build/tnlcaps.exe 'C:\TRIDTEST\TNLCAPS.EXE'
python3 -I tools/tecra/tecractl.py run 'C:\TRIDTEST\TNLCAPS.EXE'
python3 -I tools/tecra/tecractl.py get 'C:\TRIDTEST\TNLCAPS.TXT' work/tl/tnlcaps.txt
```

Skrypt rozpoznaje układy danych heurystycznie. Dla tych pakietów sprawdzono
też instrukcje odwołujące się do tablic i literały w dezasemblacji x86.
Przy innym wydaniu trzeba ponownie sprawdzić odwołania. Brak stałej EXT
w 6046 jest spodziewany, bo ta wersja wypełnia strukturę w trakcie pracy.

## Próby programowania 9910 poleceniami XP4

Na Tecrze 8200 pod Win98 SE z HAL 6046 w trybie new uruchomiono
[TLPROBE](../tools/tecra/bench/tlprobe.c). Każdy przebieg zakończył się
kodem 0 w 0,4 s. Kod 0 oznacza poprawną kalibrację i zakończenie list.
Program zapisuje surowe odczyty, ocenę T&L wykonujemy osobno.

### Skąd znamy pakiet

W sterowniku XP4 z pakietu 6294605 procedura pod adresem 0x572C4
przelicza wykładniki stałych wierzchołków. Wartości 0, 1 i 2 mają kody
0x40000000, 0 i 0x00800000. Stała D3D c0 zaczyna się po ośmiu wektorach
w buforze wskazanym przez pole kontekstu +0x1E8C. Przy 0x86735
widać wariant z dolną granicą długości równą 68 plus sześć wektorów
na każde miejsce do ostatniego zajętego włącznie. Pierwszy rekord
światła zaczyna się w wektorze 67 bloku wskazanego przez +0xE68.
Przy 0x86756–0x8675F powstaje nagłówek `0x09004400 | liczba_słów`.
Ścieżka bezpośrednia wysyła nagłówek i dane przez procedurę 0x4D6B0
z zapisem pod MMIO +0x2810. Adresy dotyczą lokalnej dezasemblacji tej wersji.

### Lista AGP

- Kalibracja (`c`). Słowa A = 0xFFC3E020 i B = 0xFFC3EC20 ustawiają
  0x2818 odpowiednio na 0x0003E020 i 0x0003EC20. Po A i szesnastu B
  odczytano B. Gdy poprzedzono te same B nagłówkiem serii do palety
  0x2CC0, pozostało A. Zatem da się rozróżnić polecenia i dane.
- Próba długości (`x`). Po 0x09004404 i czterech znacznikach format
  pozostał bez zmian. Po 0x09004410 i szesnastu znacznikach przyjął
  wartość znacznika. Wynik powtórzył się po zamianie A i B.
- Próba rozstrzygająca (`v`). Wysłano kolejno format, 0x09004404,
  1,5, 0,25, 1, kolor 0xFF123456 i dwa słowa C = 0xFFC3F020.
  Każdą listę wysłano dwukrotnie, bo 0x2A00 po pojedynczej próbie
  pokazywał jeszcze poprzednie X.

| Format wejścia | 0x2818 po próbie | 0x2A00 | 0x2A0C i 0x2A10 |
| --- | --- | --- | --- |
| A bez UV | 0x0003F020 (C) | 0x36000000 | poprzednie UV |
| B z UV | 0x0003EC20 (B) | 0x36000000 | oba 0xFFC3F020 |

W obu przypadkach 0x2A04, 0x2A08, 0x2A1C i 0x2A20 zawierały dokładnie
Y, Z, RHW i kolor. Zastąpienie nagłówka liczbą 2 lub 0 dawało odpowiednio
2 lub 0 w 0x2A00. **9910 interpretuje nagłówek w pozycji X wierzchołka.**
O liczbie pobranych słów decyduje format 9910. To wyjaśnia pozorny sukces
próby czterosłowowej. Bezpośrednie użycie pakietu XP4 na tej liście odpada.

### Port 0x2810

W próbie `p` wysłanie B, a następnie krótkiego pakietu XP4 nie zmieniło
formatu ani widocznego stanu silnika. W próbie `m` wysłano macierz
jednostkową, skalowanie X ×2 i ponownie jednostkową, najpierw od wektora
0, potem od 8 z ośmioma zerowymi wektorami przed macierzą. Po każdej
zmianie podano ten sam wierzchołek ekranowy przez listę 9910.
Odczyt X wynosił stale 2. Kontrola z X = 4 dała 4.

To test wpływu samych stałych na istniejącą ścieżkę XYZRHW. Brakuje
potwierdzenia odbioru przez port, programu wierzchołków i trybu danych
obiektowych. Odczyt może poprzedzać ewentualną transformację. Wynik nie
wyklucza osobnej jednostki ani innego sposobu jej włączania. Oświetlenie
pozostaje niesprawdzone.

### Powtórzenie na wolnej Tecrze

Ryzyko zawieszenia GPU. Zamknąć programy 3D i zapisać pracę.
Program przywraca odczytany format po udanym przebiegu, pozostawia
zmienione wpisy palety tekstur i zawartość gniazd wierzchołków.
Oryginał ładuje paletę przy użyciu tekstury paletowej. Każdy tryb
zaczyna od kalibracji. Przykład dla próby formatu i UV.

```sh
make -C tools/tecra/bench build/tlprobe.exe
python3 -I tools/tecra/tecractl.py put tools/tecra/bench/build/tlprobe.exe 'C:\TRIDTEST\TLPROBE.EXE'
python3 -I tools/tecra/tecractl.py run 'C:\TRIDTEST\TLPROBE.EXE' 'C:\TRIDTEST\TLV.TXT' v
python3 -I tools/tecra/tecractl.py get 'C:\TRIDTEST\TLV.TXT' work/tl/probe-v.txt
```

## GEOPROBE na 9910 rev. 63

[Program](../tools/tecra/bench/geoprobe.c) pod Win98 SE z HAL 6046 new.
DirectDraw przydziela cel RGB565 w pamięci lokalnej. Po sprawdzeniu formatu
i zablokowaniu powierzchni test wysyła własną listę AGP. Bufor z rekordami
leży 64 KiB od początku pożyczonego bufora listy. Po każdej próbie odczytujemy
4096 pikseli, format i wybrane słowa z zakresu 0x2A00–0x2AA0. Układ pól
w trzeciej grupie jest inny. Podstawą oceny jest obraz.

**Kontrola.** Zielony trójkąt (8,8), (48,8), (8,48) na tle 0x1234.
Piksel należy do trójkąta dla x ≥ 8, y ≥ 8 i x+y < 56. Kontrola CPU
po podwojeniu X ma x ≥ 16, y ≥ 8 i x+2y < 112 w tym samym oknie 64×64.
Oba obrazy z GPU zgadzają się z obliczeniami CPU co do piksela.

| Przebieg | Zapisane piksele | Różnice względem zwykłego trójkąta |
| --- | ---: | ---: |
| XYZRHW i kolor | 820 | 0 |
| CPU mnoży X przez 2 | 1368 | 1132 |
| Port XP4, macierz jednostkowa lub mnożenie X przez 2 | 820 | 0 |
| Port XP4, mnożenie X przez 2, bez bitu 22 lub bez RHW | 820 | 0 |
| RHW = 0,5 lub 2, także RHW = −1 dla jednego wierzchołka | 820 | 0 |
| Z = −1 lub 2 dla jednego wierzchołka, test Z wyłączony | 820 | 0 |
| XYZ i kolor, pominięto RHW | 820 | 0 |
| XYZ bez koloru albo usunięcie bitu 16 lub 17 razem z odpowiednim słowem | 0 | 820 |

Próby macierzy powtórzono od wektora 0 i 8, tak jak w TLPROBE.
Wyklucza to przeoczenie zmiany położenia widocznej dopiero po rasteryzacji
w badanym trybie. Brak efektu po zmianie Z i RHW jest zgodny z podawaniem
współrzędnych ekranowych. Nie udało się wskazać trybu współrzędnych
jednorodnych. W formacie 0xFFC3F020 trzy liczby po XYZ wpadają w pola RHW,
diffuse i specular. Próby (1,0,1) i (1,0,−1) nie ustanawiają formatu
normalnych. Nie znaleziono sposobu ustawienia światła.

Przy budowaniu mapy 7FDx HAL 6046 używa bitu 17 dla pola 0 i bitu 16
dla pola 1 (prawdopodobnie X i Y). Obserwacja braku obrazu po ich usunięciu
nie wystarcza do ustalenia semantyki. Bit 22 formatu można było zgasić
bez zmiany obrazu w tej scenie. W pierwszej wersji testu pojawiło się
49 dodatkowych pikseli po niepełnym rekordzie. Po przesunięciu czyszczenia
celu za serię synchronizujących słów formatu efekt zniknął. Nie przypisujemy
go bitowi 22.

Mediany trzech czasów listy 64 trójkątów wyniosły 224,54 µs dla zwykłego
formatu, 224,27 µs bez bitu 22 i 224,75 µs bez RHW. Jeden przebieg kontrolny
trwał 397,48 µs. Pomiar obejmuje rasteryzację i koszt startu listy.
Nie rozdziela kosztu geometrii od wypełnienia.

### Ograniczenia pobierania przez 7FDx

Dla rekordu 20 B użyto 0x7FD02C0B, adresu AGP w 7FD1/2, mapy 0x43210
w 7FD3/4 i 0x7FD50000. Wariant 32 B obejmował także pełną mapę 0x76543210.
Sprawdzono indeksy 0,1,2, powtórzenie trójkąta, obie kolejności komendy
i formatu oraz poprzedzenie pakietu 0xFF800000. Żaden wariant nie dał
obrazu. W części prób odczytano 0x7FD50000 jako X i kolejne słowa listy
jako Y i Z. Pakiet nie został poprawnie zdekodowany w tym stanie silnika.
Raport z testu VertexBufEnable w docs/05 nie zawiera przechwyconej listy
potwierdzającej pobieranie przez sprzęt. Żeby ustalić brakujący warunek,
trzeba przechwycić rzeczywistą listę i stan startowy oryginału przy udanym
rysowaniu z bufora. Do tego czasu próby zmiany formatu przez 7FDx są
nierozstrzygające.

### Inne ślady w sterownikach

W ośmiu analizowanych HAL-ach XP, XP Ai1 i XP2 z rodziny 7FB znaleziono
literały 0x7FB04330 (seria do 0x2CC0) i 0x7FB00354 (baza dla 0x2D50).
Nie widać odrębnego celu dla macierzy. Metoda pomija kodowania w całości
obliczane w czasie pracy. Przy resecie 6046, 6077 i XP2 z CAB 6186057
wartości 0x2F40–0x2F50 są zgodne (1, 0x830097, 0x87009F, 0xBF0003,
0xF00B6C1B). Nie wytypowano bitu aktywacji T&L. GEOPROBE nie zapisuje
tych rejestrów.

### Powtarzanie

Tylko na wolnej Tecrze z pulpitem 565. Zapisać pracę przed próbą.
Wczesna wersja po nieudanym 7FDx raz przekroczyła limit 200 ms, powrót
zajął 8,3 s. Następna kontrola była poprawna. Program przywraca odczytany
format po zakończeniu list. Pozostały stan 3D, w tym adres celu, musi
zainicjować kolejny użytkownik silnika. Test nie zmienia konfiguracji HAL-a.

```sh
make -C tools/tecra/bench build/geoprobe.exe
python3 -I tools/tecra/tecractl.py put tools/tecra/bench/build/geoprobe.exe 'C:\TRIDTEST\GEOPROBE.EXE'
python3 -I tools/tecra/tecractl.py run 'C:\TRIDTEST\GEOPROBE.EXE' 'C:\TRIDTEST\GEOM.TXT' m
python3 -I tools/tecra/tecractl.py get 'C:\TRIDTEST\GEOM.TXT' work/tl/geo-m.txt
```

Tryby to kontrola `c`, format `i`, geometria i czas `t`, macierze `m`,
pobieranie `a`, warianty `d`, poprzedzenie NOP-em `n`, pełny rekord `g`.
Tryby `f` i `w` wymagają poprawnego obrazu z `a` w tym samym przebiegu.
Kod 10 oznacza zastój, 11 niezgodność kontroli lub pobierania, 12 utratę
synchronizacji. Kod 0 oznacza ukończenie i poprawne kontrole, bez oceny T&L.

## Kiedy wrócić do odblokowania

Wystarczy rozpoznać choć jedną operację przekazywaną GPU. Osobno szukamy
przesyłania macierzy i pozycji obiektowych, osobno parametrów światła
i normalnych. Możliwa jest też węższa funkcja opisana w [dokumencie 17](17-tnl-sterownik-i-vbios.md).
Ewentualny przyszły test powinien zmieniać tylko macierz, a potem tylko kierunek
światła przy tym samym buforze wejściowym. Wymaga porównania obrazu z CPU
i sprawdzenia listy poleceń, aby wykluczyć przeliczenie wierzchołków przez
sterownik. Samo włączenie flagi HAL-a skierowałoby do niego nieobsługiwane
polecenia. Pakiety pobierania wierzchołków 0x7FD0–0x7FD5 mogą ograniczyć
koszt przesyłania już przekształconej geometrii, lecz nie dowodzą T&L.
