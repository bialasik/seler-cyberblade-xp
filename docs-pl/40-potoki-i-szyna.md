# Potoki, szyna pamięci i pamięć podręczna tekstur: co układ potrafi, a czego nie używamy

22.12.2026 · Tecra 8200 · 1023:9910 rev. 63h · Windows 98 SE · HAL `new` · `PIPETEST`, `TEXCACHE`

**Wniosek.** Oba potoki pikseli pracują i w sterowniku nie ma czego włączyć. Szyna pamięci
w Tecrze ma 64 bity: tak konfiguruje ją VBIOS Toshiby, a drugiego portu pamięci nie ma. Rezerwa
jest gdzie indziej. Pamięć podręczna tekstur jest mała i gdy tekstura biegnie w poprzek wierszy
ekranu, układ zwalnia nawet 6,7 raza. Rysowanie takich trójkątów pionowymi pasami 64 px skraca
czas do 3,9 raza przy tym samym obrazie albo różnicach zaokrąglenia. Tego nie robi ani oryginał,
ani nasz ICD.

## 1. Potoki pikseli i jednostki tekstur

Własne listy, cel 1024×768 poza ekranem, dwie warstwy. Zapis koloru wyłączony maską 0x2C94 = 0
zostawia sam potok, bez ruchu do pamięci. Takt = 133,04 MHz (SR16/SR17 = D7/84). Dwa przebiegi
zgodne w granicach 2%, zwykle 0,1%.

| Praca | Mpix/s | Pikseli na takt | Co ogranicza |
| --- | ---: | ---: | --- |
| sam rasteryzator (maska 0 albo alfa „nigdy”) | 264,7 | 1,99 | 2 potoki |
| jedna tekstura dwuliniowa z pamięci podręcznej | 264,6 | 1,99 | 2 potoki |
| dwie tekstury, najbliższa próbka albo dwuliniowo | 132,4 | 1,00 | druga tekstura to drugi takt |
| odrzucanie przez Z | 430 | 3,2 | odczyt Z (860 MB/s) |
| kolor 16 bpp | 260 | 1,95 | 2 potoki |
| kolor 32 bpp | 213–217 | 1,6 | pamięć (850–870 MB/s) |
| test i zapis Z, kolor 16 bpp | 123 | 0,92 | pamięć (738 MB/s) |
| jedna tekstura 256×256, bez zapisu | 162 | 1,2 | pobieranie tekstury |
| dwie tekstury 256×256 z zapisem | 64 | 0,5 | pobieranie tekstur |

- **Zegar silnika = zegar pamięci = 133 MHz, 2 potoki** (pewne). Zgadza się z broszurą
  (332 Mpix/s = 2 × 166 MHz) przeliczoną na zegar Tecry.
- **Jedna próbka dwuliniowa na potok na takt** (pewne). Katalogowe 1328 Mtex/s to
  2 × 4 teksele × 166 MHz, czyli to samo. Dwie tekstury zawsze kosztują dwa takty, także bez
  filtra, więc nie jest to brakujące ustawienie filtra ani formatu.
- Test Z idzie szerzej niż 2 piksele na takt (co najmniej 3,2), dlatego odrzucanie jest tanie.
- **Ukrytego przełącznika nie widać** (prawdopodobne). Wszystkie sterowniki Tridenta dla
  9910, 8820 i 9960, które mamy (także wspólne dla desktopowego Blade XP), wpisują do chronionych
  rejestrów 0x2F40–0x2F50 te same stałe co nasz. Nieznanych bitów nie próbowałem na ślepo:
  przy CR1B–CR1D skończyło się to zepsutą pamięcią ([33](33-plan-d3d.md)).

### Porównanie z tabelą katalogową

| Pozycja | Tabela | Tecra | Zgodność |
| --- | ---: | ---: | --- |
| jednostki wierzchołków | 0 | 0 używanych; HAL-e 9910 nie wystawiają sprzętowego T&L ([17](17-tnl-sterownik-i-vbios.md)) | tak |
| potoki pikseli | 2 | 1,99 piksela na takt | tak |
| ROP | 2 | 1,95 piksela na takt z zapisem 16 bpp | tak |
| jednostki tekstur | 2 | 1,99 próbki dwuliniowej na takt | tak |
| piksele | 333 M/s | 264,7 M/s | zegar 133 zamiast 166 MHz |
| teksele | 333 M/s | 264,6 M/s | zegar 133 zamiast 166 MHz |

Liczby 333 to 2 × 166 MHz. Przy 133,04 MHz granica wynosi 266,1 M/s i układ osiąga z niej 99,5% (pewne).
Zegar ustawia VBIOS: tablica pod +6E6E ma osiem pozycji od 100 do 202 MHz, a POST wybiera na stałe
pozycję 3 (133,0 MHz, kod pod +268D). Pozycja 6 to 164,7 MHz, ale z innymi timingami SDRAM
(85 A6 64 zamiast 75 9D 63). W dekompilacji `.drv` 6046 nie ma zapisu SR16/SR17 (prawdopodobne), a `PowerSavingOn`
(CR2A bit 0) jest na Tecrze wyłączone, więc nic nie obniża zegara w trakcie pracy. **Do wartości z tabeli brakuje tylko taktowania,
którego w tym projekcie nie zmieniamy** (decyzja z 13.12.2026).

## 2. Szyna 128-bit

| Dowód | Co mówi | Pewność |
| --- | --- | --- |
| VBIOS +25BD | GRB8 **nie jest zworką odczytywaną z płyty**: POST wpisuje tam bajt 74h z ROM-u (+7Bh), a z jego bitu 4 robi CR5D bit 0. Toshiba ustawiła więc 64 bity w ROM-ie dla tej płyty | pewne (kod), prawdopodobne (znaczenie bitu) |
| miniport NT 1047034 | nazywa układ według tych bitów: CR5D bit 0 = 0 albo CR2A bit 7 = 1 to „Blade XP” (128-bit albo dwa porty), CR5D bit 0 = 1 to „Blade T64” powyżej 16 MB i „Blade T16” do 16 MB. Broszura T64 podaje 64 bity. Tecra: CR5D = 03, CR2A = 50, 16 MB | pewne |
| odczyt FB + 16 MB | tam `.drv` i HAL kładą drugi port. Same jedynki, zapis nie zostaje | pewne |
| przepustowość | najwięcej 850–876 MB/s z 1064 MB/s przy 64 bitach (reszta to m.in. odświeżanie ekranu, ok. 94 MB/s). Kolor 32 bpp staje na 213 Mpix/s; przy 128 bitach doszedłby do granicy potoków, 265 | pewne |

Bit 1 rejestru 0x2126 (`InternalBusIs128`) sprawdziliśmy wcześniej: bez zysku ([33](33-plan-d3d.md)).
Zostaje CR5D bit 0, czyli konfiguracja kontrolera pamięci. **Nie próbowałem go zmieniać.** Jeśli
górne 64 linie nie są podłączone, połowa danych w pamięci karty będzie przypadkowa, a nie wiemy, do
czego Toshiba użyła tych nóżek. Ostatecznie rozstrzygnęłyby to oznaczenia kości pamięci na płycie.

`.drv` przy `EnableMemPatch` = 1 wpisuje w GR99–GR9C te same wartości co VBIOS dla 128 bitów
(00 00 BB 00), ale dla każdej rewizji od 63h, bez patrzenia na szerokość szyny. To nie jest dowód
na 128 bitów.

## 3. Pamięć podręczna tekstur

Jedna tekstura 565, 1 teksel na piksel, bez zapisu koloru:

| Kąt osi u do wiersza ekranu | 256×256 [Mpix/s] | 128×128 | 64×64 |
| --- | ---: | ---: | ---: |
| 0° | 162 | 230 | 245 |
| 15° | 66 | | |
| 45° | 28 | | |
| 90° | **24** | 232 | 248 |

- Przy 90° i 256×256 wychodzi ok. 41 ns na piksel, czyli jedno pobranie linii na piksel
  (linia 32 B, prawdopodobne). Pamięć mieści 128 takich linii, 256 już nie (ok. 4 KB, prawdopodobne).
- **Bez wpływu** (pewne): adres tekstury, odstęp między teksturami dwóch jednostek (0 B–1 MB),
  pitch, bity 13/29 pitch. Układanie tekstur w pamięci karty nic nie da.
- Format działa przez liczbę bajtów: 256×256 przy 0° to 232 (L8), 162 (565 i 4444), 117 (8888) Mpix/s.

### Pasy pionowe

Ten sam prostokąt rysowany kilka razy, za każdym razem z nożyczkami (0x2C84) na kolejny pas 64 px.
Linie pobrane w jednym wierszu pasa są jeszcze w pamięci podręcznej w następnym. Scena jak świat
Quake 3: dwie tekstury (baza 1:1, mapa światła powiększona 10×), test i zapis Z, kolor. Czas
w ms na ekran 1024×768:

| Kąt | baza 256×256 | z pasami | baza 128×128 | z pasami |
| --- | ---: | ---: | ---: | ---: |
| 0° | 10,9 | 11,7 | 10,7 | 11,7 |
| 15° | 21,8 | 13,3 | 20,8 | 12,9 |
| 30° | 30,0 | 14,5 | 28,5 | 13,9 |
| 45° | 36,6 | 20,1 | 33,8 | 19,0 |
| 60° | 42,2 | 21,2 | 39,7 | 20,4 |
| 75° | 45,4 | 21,2 | 42,6 | 20,1 |
| 90° | 43,8 | 11,3 | 40,1 | 11,1 |

- **Obraz:** przy 0° i 90° identyczny. Przy innych kątach do 16% pikseli różni się o najwyżej 2/31
  na teksturze z szumem o pełnym kontraście (zaokrąglenie współrzędnych tekstury od nowej krawędzi).
  Powtórka bez pasów jest bitowo identyczna, więc różnica pochodzi z pasów.
- Przy 0° pasy 64 px kosztują 8%, więc trzeba je włączać tylko dla trójkątów z dużym krokiem
  wierszy tekstury na piksel i szerszych od pasa. Pas 32 px jest lepszy przy 45° (15,8 ms), gorszy
  przy 0° i 90°.
- Inna droga dla kątów bliskich 90° to transponowana kopia tekstury i zamiana u z v. Nie mierzona.

### Ile z tego dostanie gra

To pomiar syntetyczny, najgorszy przypadek. W `demo001` (1024×768, `r_picmip 1`) zdjęcie jednego
poziomu mipmap z bazy świata skraca klatkę tylko o 1,44 ms z 39,6 ([35](35-multitexturing.md)), więc
średni zysk z pasów będzie tam najwyżej rzędu 1–1,5 ms (szacunek, ok. 3%). Więcej można oczekiwać
przy `r_picmip 0`, w widokach z dużą podłogą lub sufitem i w grach z teksturami 256×256. Bez
pomiaru w grze nie wiadomo ile.

Perspektywa i bufor Z są już sprawdzone ([41](41-plan-pasy-tekstur.md), etap 0). Niesprawdzone: pasy przy mieszaniu
i w D3D oryginału.

## 4. Następny krok

Opcja ICD `texstrip` jest napisana i zmierzona ([docs/41](41-plan-pasy-tekstur.md)): Quake 3 1024×768 +0,9% przy
`r_picmip 1` i +3,4% przy `r_picmip 0`, Quake 2 i 640×480 w Quake 3 bez zysku, GLExcess scena 11 z 12 do 31 fps. Poziom 1 (jedna
tekstura) jest domyślnie włączony.

## Odtworzenie

```sh
make -C tools/tecra/bench build/pipetest.exe build/texcache.exe
python3 -I tools/tecra/tecractl.py put tools/tecra/bench/build/texcache.exe 'C:\TRIDTEST\TEXCACHE.EXE'
python3 -I tools/tecra/tecractl.py run --timeout 40 --guard 'C:\TRIDTEST\TEXCACHE.EXE' 'C:\TRIDTEST\TEXC4.TXT' w
```

`TEXCACHE` bez grup mierzy rozmiar, konflikty, pitch, format, kierunek i świat (2 s), `a` kąty
i FB + 16 MB, `t` szerokości pasów, `w` tabelę pasów z porównaniem obrazu (9 s). `PIPETEST` trwa 2 s.
Pulpit stoi na czas testu. Wyniki lokalne w `work/results/pipe/`. Miniport: `work/tl/1047034/tridxpm.sys`,
konfiguracja od 1D3E0, nazwy od 1CD09.
