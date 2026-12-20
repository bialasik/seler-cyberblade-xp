# CyberBlade XP i Blade XP. Ślady T&L w sterownikach i VBIOS (16.12.2026)

**Dla 1023:9910 w Tecrze 8200 pozostawiłbym transformację i oświetlenie na CPU.**
Najmocniejszym nowym dowodem jest sposób czytania wierzchołków. HAL Toshiby
6046 rezerwuje 16 bajtów na pozycję i nie przewiduje miejsca na normalną.
Siedem późniejszych lub pokrewnych HAL-i jawnie odrzuca format z normalną.
W oryginalnym OpenGL 6077 widać mnożenie macierzy i obliczenia światła na x87.
W odzyskanym VBIOS-ie Tecry nie znalazłem rozpoznawalnej inicjalizacji T&L.

To analiza statyczna. [Dokument 12](12-tnl.md) zawiera wcześniejsze wyniki
z Tecry, źródła deklaracji producentów i odnośniki do wszystkich pakietów.
Nie wykonywano nowych prób na sprzęcie. Brak sterowania danym blokiem
w badanych ścieżkach nie rozstrzyga o jego fizycznej obecności w rewizji 63.

## 1. Mamy VBIOS dokładnie dla tego modelu

[Archiwalny pakiet Toshiby 4820v16.exe](https://web.archive.org/web/20150626202259id_/http://cdgenp01.csd.toshiba.com/content/support/downloads/4820v16.exe)
zawiera aktualizację systemową **1.60** z 9 kwietnia 2002 dla Tecry 8200.
W środku jest osobny **TOSHIBA Video BIOS V1.70**. Nie wiemy, czy fizyczna
Tecra ma wgraną tę samą wersję. Obraz w aktualizacji może też różnić się od
kopii w RAM po POST.

| Obiekt | Rozmiar | SHA-256 |
| --- | ---: | --- |
| `4820v16.exe` | 781312 | `bf0f0d29ed6e2f225e48ee26cfe0678a3c5dcf03700e965f1c09922b5c2ec44c` |
| `biofc61t.com` | 254765 | `981946c8f2bd44a1eca055845884ab20a0b999237e78b75e3769681bd365a715` |
| Rozpakowany obraz systemowy | 524288 | `0788dd163a60df7198f1644dc06bc08a20a0befcb17c7d746876e62331cf3a21` |
| `tecra.rom` | 49152 | `f9d186c218a3c223708ffdfa85c665cbcc8d22a6baa68c674370925715a86406` |

W zakresie `[0x40000, 0x4C000)` obrazu systemowego jest ROM VGA.
Sygnatura `55 AA`, rozmiar `0x60 × 512`, suma bajtów modulo 256 równa 0.
Wskaźnik z +0x18 prowadzi do `PCIR` pod +0x34. Identyfikator `1023:9910`,
klasa 030000, długość ponownie 0x60 bloków. Napisy pod +0x80 i +0xAA1C
wskazują odpowiednio Trident CYBER 9910 i wersję Toshiby. Dalej wszystkie
offsety BIOS-u liczymy od początku tych 48 KiB.

### Co faktycznie robi POST

| Offset w ROM | Ustalenie |
| --- | --- |
| 0003 → 004C → 67FC | Wejście do 16-bitowego POST. Wywołanie z 684F prowadzi do inicjalizacji 25B7. |
| 25BD–25E4 | Bajt z ROM +007B ma wartość 74h. Trafia do GRB8, z jego bitów 7, 6 i 4 powstaje początkowe CR5D = 03h. Pomocniki 2373 i 2386 wybierają odpowiednio kontroler grafiki i CRTC. |
| 262F–265A | Bit 4 odczytany z GRB8 wybiera zestaw zapisów do GR99–GR9C. Brak powiązania tej gałęzi z poleceniami geometrii. |
| 26A4–26BB | Pomocnik 22FB wybiera port 3C4h. Pętla wysyła dziesięć par indeks i wartość z +2840. Para pod +284A to SR7A = 00h. README Toshiby wiąże ten zapis z uszkodzeniem obrazu przy odtwarzaniu AVI. |
| 26E0–26F9 | Po wyborze CRTC pętla wysyła 20 par z tabeli pod +2818, w tym CRC1 = 40h. **2818h jest tu offsetem danych w ROM.** Jedyny literał 18 28 w obrazie jest argumentem tej pętli. Nie ma tu zapisu do MMIO +2818, który steruje formatem wierzchołka. |
| 68EB–6911, 6948 | Instalacja wektora INT 10h pod CS:010C. Funkcje AH poniżej 1Dh korzystają z tabeli +00D2, AH = 4Fh trafia do 8EAE, pozostałe przechodzą przez INT 42h. |
| 8E82–8F03 | Dyspozytor VBE i odpowiedź 4F00h. Dla zapytania z sygnaturą VBE2 wersja z tabeli +8E6D to 0200h, inaczej 0102h. |

**Uwaga na trzy rejestry o indeksie 5Dh.** [Sterownik X.org](https://github.com/NetBSD/xsrc/blob/trunk/external/mit/xf86-video-trident/dist/src/trident_driver.c#L2666-L2696)
sprawdza u części kart desktopowych **SR**5D przez 3C4h. W POST powyżej
jest **CR**5D przez 3D4h lub 3B4h. Pomocnik +2341 wybiera jeszcze **GR**5D
przez 3CEh. Wartość 03h z POST nie pozwala rozpoznać wariantu desktopowego.

### Granice poszukiwania

W całych 48 KiB sprawdziłem również literały little-endian. Brak słów
`2810`, `2A0C`, `2A10`, `2F40/44/48/4C/50`, `7F88`, `7FD0`–`7FD5`
oraz DWORD-ów `09004400`, `00830097`, `0087009F`, `00BF0003`, `F00B6C1B`.
Ostatnie cztery pochodzą z inicjalizacji sterownika opisanej w dokumencie 12.
Nie znalazłem ciągu ładowania macierzy, normalnych ani świateł. Adresy
składane z kilku instrukcji, pośrednie zapisy i kod systemowy poza ROM-em
mogą umknąć tej metodzie. Sam VBIOS wystarcza do uruchomienia wyświetlania
i może w ogóle nie inicjalizować silnika 3D. Dlatego jego wynik waży mniej
od analizy HAL-a.

### VBIOS 1.60 w Tecrze a VBIOS 1.70 z aktualizacji (20.12.2026)

Tecra ma BIOS systemowy 1.50 i **VBIOS 1.60** z 14.02.2001 (zrzut z flash i z C0000,
`work/results/rom-2026-12-20b/`, zgodny bajtowo z nocnym `work/results/rom37/`). Aktualizacja
systemowa 1.60 niesie VBIOS 1.70 z 09.10.2001 (`tecra.rom` wyżej). Porównanie bajtowe z
dopasowaniem przesunięć (pewne):

- Jedyna zmiana w kodzie to dodatkowa instrukcja `xor ah, 40h` w 1.70 pod +44BF, w gałęzi
  ustawiającej bity 6–7 rejestru Misc Output (3C2h, biegunowość synchronizacji poziomej
  i pionowej). Odwraca biegunowość synchronizacji poziomej w tej gałęzi. Pasuje do wpisu
  w historii BIOS-u 1.60: „some CRTs will not display when set to 1024x768 simultaneous
  display mode”.
- Reszta z ok. 540 różniących się miejsc to przesunięte o 2 bajty wskaźniki i skoki (wstawione
  3 bajty, usunięty 1 bajt wypełnienia), napis wersji i daty oraz bajty sumy kontrolnej.
- Tablice zegara pamięci (SR16/SR17) i CR1B–CR1D, numer częstotliwości (3, czyli 133 MHz),
  tablice startowe SR i CRTC (+2818, +2840) oraz tablice trybów są identyczne.

Wniosek: VBIOS 1.70 nie zmienia nic, co wpływa na wydajność 2D lub 3D. Historia zmian BIOS-u
systemowego 1.60 też nie wymienia niczego związanego z grafiką poza tym jednym przypadkiem
monitora CRT (zmianę rejestru AGP chipsetu wprowadził już BIOS 1.40, Tecra ma 1.50).

## 2. Czy desktopowy Blade XP otwiera dodatkową ścieżkę

W [pakiecie 1047034](https://www.catalog.update.microsoft.com/ScopedViewInline.aspx?updateid=20c59293-d24c-4408-9d6e-e863deed59b7)
pliki `trident.inf` i `t9910dti.inf` opisują CyberBlade-XP i Blade-XP
6.4022-003LICD. Oba wskazują `DEV_9910&SUBSYS_99101023` i te same
`tridxp.dll`, `tridxpm.sys`, `tridicdf.dll`. To daje bezpośrednie porównanie
wariantów referencyjnych. Tecra ma subsystem `00011179`. Wspólny sterownik
nie gwarantuje identycznej rewizji, pamięci ani konfiguracji krzemu.

* Desktop ustawia `DesktopProduct=1`, `InternalBus128=1` i `PowerSavingOff=1`.
  Wariant mobilny usuwa pierwszą wartość i ustawia dwie pozostałe na 0.
* W miniporcie NT z tego pakietu odczyt `DesktopProduct` przy VA 177B4
  prowadzi przy wartości 1 do wyzerowania bitu 80h w polu struktury +B0.
  Przy 1D57C–1D5C3 wartość 0 dla `InternalBus128` kasuje bity 40h i 20h
  w polu +62C. Wartość 1 omija kasowanie. Brakuje podstaw, aby z tego
  wyprowadzać fizyczną szerokość szyny albo sposób włączania T&L.
* Sekcja PE `.biosdll` w `tridxpm.sys` zawiera m.in. tabelę trybów od
  VA 3A780. Kod 1D76F–1D7A9 czyta parametry rekordów co 1Eh bajtów.
  Napisy o rozszerzeniu BIOS-u nie identyfikują jej jako ROM-u VGA.

[Deklaracja ALi M1644](https://device.report/m/eadba6cfbe469d681b85fd273015f84c45decef951489175e30bb471b4f61e2b.pdf#page=1)
dotyczy integracji w mostku. [Raport Tridenta](https://www.sec.gov/Archives/edgar/data/859475/000089161802004457/f84573e10vk.htm)
rozdziela te produkty. Dla odmiany zintegrowanej szczególnie istotny jest
więc poniższy wynik dla 8820, choć nie obejmuje wszystkich wydań OEM.

## 3. Direct3D od formatu wejściowego do polecenia pobierania

Adresy w tej części i w części OpenGL to VA danego pliku, nie offsety
plikowe tabel z dokumentu 12. Wszystkie liczby adresowe są szesnastkowe.

**Win98 6046.** W `trid9910.dll` B00F2285–B00F22E8 krok rekordu zaczyna
się od 16 B. Flagi diffuse i specular dokładają po 4 B. Dalej dochodzą
współrzędne tekstur. Wynik trafia do +3E0, FVF do +3E8. Kod nie dolicza
12 B dla normalnej ani nie przełącza podstawy na 12 B dla XYZ. Przykładowo
XYZRHW + diffuse + TEX1 daje 28 B, a XYZ + normalna + TEX1 wymaga 32 B
i według tego rachunku dostałoby 24 B. To ilustracja ograniczenia parsera.
Nie ma tu jawnego błędu za normalną. Dyspozytor B00F246E–B00F2484
ogranicza własną tabelę DP2 do kodów 1–42.

**Nowsze HAL-e.** Oto miejsca, w których ustawiony bit `D3DFVF_NORMAL`
(`0x10`) kieruje walidację formatu do błędu `E_INVALIDARG` (80070057h).

| PCI | Wersja lub CAB | Sprawdzenie bitu | Gałąź błędu |
| --- | --- | --- | --- |
| 9910 | 6077 Win98 | B00C79C0 | B00C7BA2 |
| 9910 | 1047034 | 573F1 | 57546 |
| 9910 | 1879556 | 58EB1 | 59006 |
| 8820 | 4286389 | 5A581 | 5A6D6 |
| 8820 | 4286756 | 5E271 | 5E3C6 |
| 9960 | 6186057 | 5E651 | 5E883 |
| 9960 | 6186108 | 62631 | 6284C |

**Dlaczego DP2 nr 47 wygląda obiecująco.** W tych siedmiu tablicach
`SETVERTEXSHADER` ma własną obsługę. Kody 44–46 i 48, w tym tworzenie
programu i ustawianie stałych, trafiają do ścieżki domyślnej.
[Microsoft opisuje obowiązek obsługi kodu 47](https://learn.microsoft.com/en-us/windows-hardware/drivers/ddi/d3dhal/ns-d3dhal-_d3dhal_dp2vertexshader)
także przy braku programowalnych wierzchołków. Wówczas uchwyt określa
format FVF strumienia zerowego. Tak działa badana ścieżka w 1047034.

1. Dyspozytor 5D9C6–5D9DA używa tabel 635A8 i 63514. Kod 47 przez indeks
   19h prowadzi do 62E8B. Tam jeden DWORD trafia do 5D0F0.
2. Poza zapisem bloku stanu kod 5D128–5D145 pomija zero i wartości
   nieparzyste. Pozostałe zapamiętuje w +5F0 i zaznacza zmianę w +448.
3. Przy 5D98D format z +5F0 trafia do 573B0. Po odrzuceniu normalnych
   kod różnicuje rozmiary XYZ i XYZRHW (12 i 16 B), dolicza atrybuty
   i zapisuje krok w +85C. To wyjaśnia obecność obsługi XYZ. Sam krok
   12 B nie mówi, w jakiej przestrzeni są współrzędne.
4. Przy 4D813–4D840 ten krok uczestniczy w konstrukcji nagłówka 7FD0.
   To bezpośrednie powiązanie z pobieraniem danych. Brakuje dowodu,
   że po pobraniu następuje przemnożenie pozycji przez zadaną macierz.

Odrzucenie normalnych jest silnym argumentem przeciw standardowemu
oświetleniu w tych HAL-ach. **Sama transformacja pozycji** może działać
bez normalnych. Tutaj obciążają ją osobno brak obsługi SETTRANSFORM,
brak rozpoznanej wysyłki macierzy i wcześniejszy wynik prób z dokumentu 12.

## 4. OpenGL jako niezależne źródło

W Win98 6077 w `TRIDICDF.DLL` punktem wyjścia jest kopia tablicy opisana
w [dokumencie 14](14-opengl-mesa-i-koszt-klatki.md). Pod 690D2770 jest
licznik 150h, a od 690D2774 zaczynają się wskaźniki funkcji.
6046 z pakietu Toshiby nie dostarcza własnego ICD.

* `glLoadMatrixf` (slot 291, 69056740) prowadzi przez 69057960 do wyboru
  macierzy modelu i widoku, projekcji albo tekstury. `glMultMatrixf`
  (294, 690568C0) prowadzi przez 69057A70 i 690562B0 do wywołania przez
  +204C. Pod 69011E82 zainstalowano tam 6900BCA0. Pętla od 6900BD03
  mnoży i dodaje składowe na x87. To dowód na składanie macierzy na CPU.
* `glLightfv` (160, 690846E0) wybiera rekord światła o rozmiarze 74h.
  Kod 69061D1F buduje listę aktywnych świateł pod +2EA4. Przy 69060381
  widać pobranie listy, a 690603D5–690603F2 liczy na x87 iloczyn skalarny
  trzech składowych i dalej porównuje wynik. To więcej niż samo
  przechowywanie parametrów API. Nie rozstrzyga o wszystkich wariantach ICD.

Osobno porównałem sekcje kodu ICD, korzystając z maski pojedynczego zapisu
z [tnlcompare.py](../tools/tnlcompare.py). Liczby dotyczą różnych adresów
wyliczonych z literałów `7F88` z pełną maską, nie liczby zapisów w klatce.

| ICD | Liczba adresów | Literał 09004400 na plik |
| --- | ---: | ---: |
| 9910 Win98 6077 oraz oba 9910 i oba 8820 NT | 53, identyczne zbiory | 0 |
| oba 9960 NT | 57 | 0 |
| oba XP4 NT, `tridicdm.dll` | 0 | 2 |

Cztery dodatkowe adresy XP2 to 2D50, 2D80, 2D98, 2DB0. Odpowiadają
[adresowi, skokowi wiersza i wymiarom tekstury](08-rejestry-3d.md).
W XP4 6294605 przy 69010188 i 690101F5 kod rzeczywiście składa nagłówek
z 09004400 i zapisuje do bufora. To kontrola metody na sterowniku z obsługą
geometrii. Metoda pomija pakiety składane bez takich stałych.

## 5. Co zmienia broszura osobnego CyberBlade XP

**Aktualizacja po porównaniu z XP2.** W [dokumencie 18](18-xp2-i-viewport-6077.md)
zidentyfikowano przesyłanie parametrów viewportu do listy w HAL-u 6077.
To nowa przesłanka dla drugiego wiersza tabeli poniżej.

Trident w listopadzie 2001 osobno wymienił adaptacyjny podział T&L z CPU
i sprzętową obsługę formatów dla setupu. [Dokument 12](12-tnl.md)
zestawia tę deklarację z materiałami dla M1644 i M1672. Identyczną
formułę o podziale pracy producent stosuje dla XP2. Pokrewieństwo opisu
uzasadnia porównanie tych generacji, ale nie gwarantuje zgodności poleceń.

**Najciekawszy trop to pomost między obliczeniami CPU a wejściem rasteryzatora.**
Sterownik może przejąć od aplikacji macierze i światła, obliczyć część
wyników na CPU, a resztę przekazać urządzeniu we własnym formacie.
W takim wariancie ani odrzucenie normalnych w HAL-u D3D, ani mnożenie
macierzy na x87 w ICD nie wykluczają udziału GPU w pozostałych etapach.

| Hipoteza | Czego szukać w kodzie przed emisją | Co już ogranicza hipotezę |
| --- | --- | --- |
| Transformacja pozycji | Dane zależne od macierzy trafiają do listy poza rekordami wierzchołków. Pozycje pozostają w przestrzeni obiektu. | Brak SETTRANSFORM i brak efektu po próbach z portem XP4. |
| Tylko dzielenie przez W lub odwzorowanie na ekran | Do urządzenia trafiają współrzędne jednorodne albo znormalizowane i parametry viewportu. | W znanym formacie 2818h X i Y są już w pikselach. Dawna zmiana RHW nie przesunęła trójkąta. |
| Częściowe oświetlenie | Do listy trafiają wyniki pośrednie zależne od normalnej lub światła. Trzeba ustalić, gdzie powstaje końcowy kolor wierzchołka. | W znanych rekordach są gotowe kolory diffuse i specular. Samo ich interpolowanie nie dowodzi obliczania oświetlenia wierzchołka. |

W pierwszej kolejności warto prześledzić wstecz źródła X, Y, RHW i obu
kolorów w emiterach ICD 6077 i porównać je z ICD 9960. Punkt rozstrzygający
to ostatnia operacja wykonana na każdej z tych wartości **przed** zapisem
do listy. Jeżeli CPU daje już piksele ekranu i gotowy kolor, taki przebieg
nie potrzebuje od GPU żadnej z wymienionych operacji. Nadal mogą istnieć
inne ścieżki. Broszura nie wskazuje błędu krzemu, blokady ani mikrokodu.

## 6. Co może zmienić decyzję

Najwięcej wniósłby sterownik 9910 lub M1644 z działającą ścieżką macierzy
albo dokumentacja interfejsu geometrii. Szukałbym **dwóch oddzielnych
zależności**. Pierwsza to zmiana macierzy prowadząca do wysłania stałych GPU
przy niezmienionych pozycjach wejściowych. Druga to normalne oraz zmiana
światła prowadzące do obliczenia koloru przez GPU. Pierwsza wystarczyłaby
do rozważenia częściowej akceleracji. Wspólne PCI ID, ustawienie desktopowe
i obsługa bufora wierzchołków nie wystarczają do włączenia caps.

W obecnym projekcie zachowałbym możliwość wymiany etapu transformacji
przed pakowaniem wierzchołka. Nie uzależniałbym emitera ani HAL-a od
istnienia T&L. Osobny ROM desktopowego Blade XP pozostaje do porównania.

## Odtworzenie ekstrakcji bez uruchamiania aktualizacji

Pliki producenta i listingi zostają w ignorowanym `work/tl/bios/`.
Z pakietu ZIP z nagłówkiem EXE wystarczy wypakować `biofc61t.com`
i `readme.txt`. [Format kompresji Toshiby](https://github.com/LongSoft/ToshibaComExtractor/blob/master/comextract.c)
to w tym pliku bloki z drzewami prefiksowymi od +100h.
[Lokalny ekstraktor](../tools/tecra_vbios.py) rozpoznaje obrazy Tecry i
Satellite po SHA-256 i zapisuje nowy plik. Polecenia z katalogu repozytorium dla
świeżej kopii pakietu są następujące.

```sh
unzip -n work/tl/bios/4820v16.exe biofc61t.com readme.txt -d work/tl/bios
python3 -I tools/tecra_vbios.py work/tl/bios/biofc61t.com work/tl/bios/tecra.rom
i686-w64-mingw32-objdump -b binary -m i8086 -Mintel -D --start-address=0x67fc --stop-address=0x68db work/tl/bios/tecra.rom
```
