# Quake 3 na Tecrze a karty Riva TNT i TNT2: oszacowanie z testów w sieci

19.12.2026 · Oszacowanie z publikowanych testów, bez pomiarów na kartach NVIDII.
Odniesienie: nasze wyniki `demo001` z [docs/09](09-wydajnosc-opengl-16bpp.md)
i [docs/10](10-przekazanie.md).

**W 1024×768×16 CyberBlade XP z naszym ICD (27,3–27,9 fps) jest na poziomie
Rivy TNT lub TNT2 M64. Do zwykłego TNT2 brakuje ok. 25–35%. Cel 35 fps
z [docs/09](09-wydajnosc-opengl-16bpp.md) odpowiada mniej więcej TNT2.
W 640×480×16 karty TNT2 doszłyby na Tecrze do granicy procesora (ok. 62–75 fps).
Nasze 57,0 fps z `lazyfinish=1` ogranicza koszt CPU po stronie ICD,
nie układ.**

## Założenia

- Reszta sprzętu bez zmian: Pentium III-M 847 MHz, i815EM, AGP 4x
  (TNT tylko 2x).
- Ustawienia jak w naszych pomiarach: `demo001` z Quake 3 Demo 1.11, 16 bpp,
  `r_picmip 1`, `GL_LINEAR_MIPMAP_NEAREST`, mapy światła, wszystkie efekty.
- 16 MB pamięci karty wystarcza. Obraz z buforem Z w 1024×768×16 zajmuje
  ok. 4,5 MB, reszta zostaje na tekstury `demo001` przy `picmip 1`.

## Wynik

| Karta | 1024×768×16 | 640×480×16 |
| --- | ---: | ---: |
| Riva TNT (90/110 MHz, 128 bit) | ok. 25–28 | ok. 55–62 |
| TNT2 M64 (125/143, 64 bit) | ok. 28–32 | ok. 58–66 |
| TNT2 (125/150, 128 bit) | ok. 35–40 | ok. 62–72 |
| TNT2 Ultra (150/183, 128 bit) | ok. 42–49 | ok. 65–75 |
| **CyberBlade XP, nasz ICD (pomiar)** | **27,3–27,9** (`flip=1`, `lazyfinish=1`, `frontsort` dla 27,9) | **48,9** (domyślnie), **57,0** (`lazyfinish=1`) |

Pewność: rząd wielkości (prawdopodobne). Dokładność ok. ±15% w 1024×768
i ±10–15% w 640×480. Najmniej pewny jest wynik Rivy TNT (jeden wpis
z forum) i koszt CPU sterownika NVIDII na PIII-M 847.

## Dane źródłowe

### Tom's Hardware, „32 Graphic Card Meltdown – Part Two” (1999)

Quake 3 Test v1.08, `q3demo2`. 16 bpp w ustawieniach „Normal”, 32 bpp
w „High Quality”. Liczby odczytane z wykresów GIF i sprawdzone ręcznie
dla 1024×768×16. Na stronach w obecnej wersji serwisu nie ma opisu
komputera testowego (procesor nieznany). Nazwy kart jak na wykresach.

| Karta | 640×480×16 | 1024×768×16 | 1600×1200×16 | 640×480×32 | 1024×768×32 | 1600×1200×32 |
| --- | ---: | ---: | ---: | ---: | ---: | ---: |
| Hercules TNT2 Ultra | 71,0 | 63,9 | 30,4 | 69,5 | 43,5 | 20,2 |
| Guillemont MaxiGamer Xentor32 | 71,7 | 63,8 | 30,5 | 69,2 | 42,4 | 18,0 |
| Creative Labs TNT2 Ultra | 71,9 | 60,1 | 27,0 | 66,3 | 38,2 | 16,1 |
| Leadtek Winfast S320 II Ultra | 71,4 | 56,6 | 26,5 | 67,5 | 38,3 | 16,3 |
| Hercules TNT2 | 71,1 | 58,3 | 25,2 | 67,0 | 35,8 | – |
| Creative Labs TNT2 | 71,2 | 52,7 | 22,1 | 62,7 | 30,5 | 12,9 |
| ASUS AGP-V3800/32M | 63,2 | 49,6 | 24,5 | 57,8 | 34,5 | 15,4 |
| ELSA Erazor III | 71,3 | 51,6 | 21,4 | 62,0 | 28,6 | 12,3 |
| ASUS AGP-V3800 Magic (M64) | 69,4 | 41,1 | 14,6 | 49,3 | 20,5 | 6,7 |
| Voodoo3 3000 (dla porównania) | 74,1 | 42,4 | 19,0 | – | – | – |
| Matrox G400 MAX (dla porównania) | 45,9 | 43,9 | 30,8 | 44,5 | 35,5 | 17,2 |

W 640×480×16 prawie wszystkie karty mają 70–72 fps. To granica procesora
stanowiska Tom's. W 1024×768 o wyniku decyduje już wypełnianie.
M64 ma tam 78% wyniku Creative TNT2, a na Athlonie 750 z Vogons 81%.

### Inne źródła

| Karta | Ustawienia | Komputer | fps | Źródło |
| --- | --- | --- | ---: | --- |
| Riva TNT 16 MB | 1024×768×16 / ×32 | PIII-S 1,26 GHz | 22,4 / 13,4 | forum VOGONS (jeden wpis) |
| TNT2 M64 (125/143) | 1024×768×16, High, trilinear, `timedemo 1` | Athlon 750, Win98 SE | 24,6–25,8 | Vogons Wiki, Athlon 750 |
| TNT2 M64 | jw., ×32 | jw. | 12,9–13,2 | jw. |
| TNT2 ASUS V3800 (125/150) | 1024×768×16, High, trilinear | jw. | 29,7–31,8 | jw. |
| TNT2 ASUS V3800 | jw., ×32 | jw. | 22,3–23,4 | jw. |
| TNT2 M64 | 1024×768×16, High, trilinear | P4 2,66 GHz, WinXP | 27,5 | Vogons Wiki, 3dfx Benchmarks |
| TNT2 Ultra (V770) | jw. | jw. | 39,4 | jw. |
| Viper V770 Ultra | „Normal”, `demo001` v1.11, 640×480×16 / 800×600×16 / 1024×768×16 | P3 1400 | 108,0 / 82,3 / 47,6 | thandor.net |

Wyników Vogons Wiki dla 640×480 („default settings”: TNT2 57–66,
M64 36–39) nie używamy. Proporcje do 1024×768 wskazują na 32 bpp
z filtrem trójliniowym.

## Przeliczenie

### 1024×768

- Procesor ma tu mało znaczenia. M64 daje 24,6–25,8 fps na Athlonie 750
  i 27,5 na P4 2,66 GHz. Wyniki z Athlona 750 przenosimy prawie 1:1
  (prawdopodobne).
- Testy Vogons Wiki używają „High” z filtrem trójliniowym i `picmip 0`.
  Nasze ustawienia są lżejsze. Przelicznik ok. ×1,2 z TNT2 Ultra:
  47,6 fps w „Normal” wobec 39,4 w „High”, z różnych komputerów.
- Przy wynikach Tom's `q3demo2` jest lżejsze od `demo001`. TNT2 Ultra
  w „Normal” ma u Tom's 60–64 fps, na `demo001` 47,6, czyli przelicznik
  ok. 1,3. Porównanie 1024×768×32 Tom's i Vogons Wiki daje ok. 1,5.
  Zakresy w tabeli wyniku obejmują oba przeliczniki.
- Oba sposoby dają zgodne przedziały. Dane Tom's zawęziły szacunek
  M64 z 29–33 do 28–32 fps, a TNT2 z 35–38 do 35–40.

### 640×480

- Karty TNT2 dochodzą do granicy procesora. TNT nie ma sprzętowego T&L,
  więc sterownik NVIDII też przelicza wierzchołki na procesorze.
- Granica CPU na Tecrze: gra z rdzeniem Mesy bez rysowania 77,7 fps
  (tryb null, [docs/07](07-opengl.md)). Do tego dochodzi koszt wysyłania
  przez sterownik NVIDII (nieznany), stąd zakres 65–75 fps dla TNT2 Ultra.
- Kontrola: TNT2 Ultra z P3 1400 daje 108 fps. Przeskalowane do 847 MHz
  to ok. 65 fps. To dolna granica, bo przy 1400 MHz część czasu ogranicza
  już wypełnianie.
- M64 i TNT są częściowo ograniczone wypełnianiem. Wynik z 1024×768
  razy stosunek pikseli 2,56 daje ok. 75 fps dla M64. Części pracy układu
  (przygotowanie trójkątów, stan) nie da się przeskalować pikselami,
  więc przyjmujemy 58–66 fps.

## Wnioski dla projektu

- 1024×768: nasz wynik ogranicza wypełnianie w układzie
  ([docs/09](09-wydajnosc-opengl-16bpp.md)). Poziom TNT2 to ok. 35–40 fps.
- 640×480: według [docs/09](09-wydajnosc-opengl-16bpp.md) sama praca CPU
  z naszym ICD (`nokick=1`) daje ok. 59,6 fps, tryb null 77,7. Ścieżka
  sprzętowa ICD kosztuje ok. 4 ms CPU na klatkę. Żeby dojść do TNT2,
  trzeba zmniejszyć ten koszt (por. [docs/16](16-tnt-emisja-geometrii.md)).

## Źródła

- [Tom's Hardware: 32 Graphic Card Meltdown – Part Two, Quake 3 640×480×16](https://www.tomshardware.com/reviews/32-graphic-card-meltdown,127-19.html)
  (dalej strony [-20](https://www.tomshardware.com/reviews/32-graphic-card-meltdown,127-20.html) 1024×768×16,
  [-21](https://www.tomshardware.com/reviews/32-graphic-card-meltdown,127-21.html) 1600×1200×16,
  [-22](https://www.tomshardware.com/reviews/32-graphic-card-meltdown,127-22.html) 640×480×32,
  [-23](https://www.tomshardware.com/reviews/32-graphic-card-meltdown,127-23.html) 1024×768×32,
  [-24](https://www.tomshardware.com/reviews/32-graphic-card-meltdown,127-24.html) 1600×1200×32)
- [Vogons Wiki: Athlon 750 Benchmarks](https://www.vogonswiki.com/index.php/Athlon_750_Benchmarks)
- [Vogons Wiki: 3dfx Benchmarks](https://www.vogonswiki.com/index.php/3dfx_Benchmarks)
- [thandor.net: benchmark Quake 3](https://thandor.net/benchmark/17)
- [VOGONS: Quake III Arena Benchmark Thread](http://www.vogons.org/viewtopic.php?p=755012)
  (Riva TNT, jeden wpis)
