# Analiza oficjalnego sterownika Windows 98

Dec 11, 2026 · @marcin

## Pakiet i moduły

Instalator `t820vid8.exe` (2 275 256 B, SHA-256 `5fccacbe…3bda3c`) to samorozpakowujące się archiwum WinZip z plikami skompresowanymi formatem SZDD. INF `TRID22.INF` instaluje sterownik Trident w wersji 6.50.6046-003.22 z 30.01.2001 dla `PCI\VEN_1023&DEV_9910&SUBSYS_00011179`.

**Pakiet nie zawiera OpenGL ICD.** INF nie kopiuje żadnej biblioteki ICD ani nie rejestruje klucza `OpenGLDrivers`, a w plikach sterownika nie ma śladu OpenGL. W Windows 98 z tym sterownikiem OpenGL działa więc wyłącznie programowo (implementacja Microsoftu). Pakiety dla Windows 2000/XP mają `tridicdf.dll`, ten nie. Nowszy, ogólny sterownik Tridenta dla Windows 98/Me (6.50.6077-020 z 15.11.2001, był zainstalowany na testowej Tecrze, zob. `docs/05`) już ma ICD `tridicdf.dll` i rejestruje go w `OpenGLdrivers`. Wszystko poniżej dotyczy wersji 6.50.6046 z pakietu Toshiby.

| Plik | Format, rozmiar | Rola |
| --- | --- | --- |
| `trid9910.drv` | NE 16-bit, 170 368 B | ministerownik ekranu na silniku DIB („DIB Engine based Trident driver”); eksporty GDI (`BITBLT`, `OUTPUT`, `EXTTEXTOUT`, `STRETCHBLT`, `DIBBLT`…), przyspieszenie 2D przez rejestry 0x2124–0x2184 |
| `trid9910.dll` | PE 32-bit, 415 232 B (MSVC) | HAL DirectDraw i Direct3D (model DX7), dekoder MC/IDCT dla DVD; jedyny eksport `DriverInit` |
| `tvdd9910.vxd` | LE, 42 377 B | mini-VDD: prywatne API dla `.drv` (adresy flag, selektory, bufory AGP), przejścia do DOS-a i zarządzanie energią, `DeviceIoControl` 0x8002 („MiniVDD\_W32\_AGPAlloc”) dla buforów AGP HAL-a |
| `vgartd.vxd` | LE, 25 584 B | własny sterownik GART Tridenta, ładowany statycznie; opcje `DebugGART`, `Force1XRate`, `CommitOverhead` |
| `tguimm.vxd` | LE, 14 501 B | usługi multimedialne (HAL otwiera `\\.\tguimm.VXD` przy DVD) |
| `thotkey.vxd`, `trid_key.dll`, `tridhk32.dll` | LE, NE, PE | klawisze Fn, przełączanie wyświetlaczy, okienko informacyjne |
| `tbdl9910.dll` | NE, 31 696 B | „Video Mode Extension Driver”: rozszerzenia trybów BIOS (`S_SETVIDEOMODEEXT`, `S_GET_FREE_FRAMEBUF_SIZE`) |
| `tv_tvx.dll`, `dtvs_ch7.dll` | NE | sterowniki koderów TV (`S_DTV_CONTROL`), drugi dla układu Chrontel |
| `tdisplus.dll` i `*ctrl.dll` | PE | karty właściwości ekranu: LCD, CRT, TV, kolor, MultiView |

INF włącza domyślnie listy komend przez AGP i PCI (`AGPCmdListOff=0`, `PCICmdListOff=0`), tekstury w pamięci AGP (`AGPTexSys=1`) i kompensację ruchu DVD (`MCEnable=1`). Tryby: 8/16/32 bpp do 1400×1050, a 8/16 bpp także 1600×1200.

## Inicjalizacja i interfejs `.drv` ↔ `.dll`

HAL nie ma własnej konfiguracji sprzętu: wszystko bierze ze wspólnej struktury danych sterownika 16-bitowego. To właśnie ten prywatny interfejs trzeba zachować, podmieniając sam HAL.

`DriverInit(dwContext)` (0xB00B21D0) przyjmuje wskaźnik 16:16 i zamienia go na liniowy przez `MapSLFix`. Dalej nazywam tę strukturę G.

G leży w segmencie danych `trid9910.drv` (DGROUP:0x652A, 0x127 B); szczegóły od strony `.drv` są w sekcji o sterowniku 16-bitowym.

| Pole G | Znaczenie |
| --- | --- |
| +0x02 | punkt wejścia API VDD (używa go tylko `.drv`) |
| +0x06 | rodzaj wyświetlacza (1 lub 2 zmienia konfigurację D3D) |
| +0x16 | indeks urządzenia; dane urządzeń to tablica po 0x460 B pod adresem z +0x7A |
| +0x20 | liniowy adres framebuffera (adresy powierzchni liczone jako offset od niego) |
| +0x4C | liniowy adres MMIO (BAR1); wszystkie rejestry 0x2xxx są względem niego |
| +0x54 | selektor MMIO dla kodu 16-bitowego |
| +0x56, +0x5A, +0x5E, +0x62, +0x66 | flagi konfiguracji, m.in. AGP, listy komend, tryb resetu; układ bitów z rejestru Windows w tabeli przy ustawieniach `.drv` |
| +0x72 | wskaźnik 16:16 do danych DirectDraw (P): `DDHALINFO` (0x1CC B na urządzenie) i tabele callbacków |
| +0x88 | bajt „silnik zajęty”: 0xFF na czas pracy z układem; ustawiają go `.drv` i HAL, a mini-VDD rejestruje go w VDD jako flagę wstrzymującą przełączanie ekranu (sekcja o mini-VDD) |
| +0xD9 | callback runtime’u `D3dParseUnknownCommand` |
| +0xDD…+0x109 | blok list AGP udostępniany przez escape 0x1100/0x69. +0xDD wskazuje drugi opis, +0xE1 i +0xE9 wyznaczają zakres liniowy, +0xF1 zawiera adres GPU ([13](13-architektura-i-wydajnosc.md)) |
| +0x10D | baza opcjonalnego obszaru „dual port” przy G+0x5E bit 3, FB + 16 MiB. Na Tecrze bit jest zgaszony |

Po mapowaniu `DriverInit` wypełnia tabele callbacków w P. Sterownik 16-bitowy wkłada je do `DDHALINFO`.

| Struktura | Callback | Adres |
| --- | --- | --- |
| `DDHAL_DDCALLBACKS` (flagi 0xB2) | CreateSurface / CanCreateSurface | 0xB00B2DFE / 0xB00B2BBE |
|  | WaitForVerticalBlank / GetScanLine | 0xB00B35EE / 0xB00B34AE |
| `DDHAL_DDSURFACECALLBACKS` (0xF7B) | DestroySurface / Flip | 0xB00B32DE / 0xB00B3A3E |
|  | Lock / Unlock | 0xB00B405E / 0xB00B424E |
|  | Blt | 0xB00BBD90 |
|  | SetColorKey / GetBltStatus / GetFlipStatus | 0xB00BE48E / 0xB00B3F5E / 0xB00B3FFE |
|  | UpdateOverlay / SetOverlayPosition | 0xB00B7FE0 / 0xB00B7E10 |
| `DDHAL_DDEXEBUFCALLBACKS` (0x1F) | Can/Create/Destroy/Lock/UnlockExecuteBuffer | 0xB00B335E…0xB00B348E |
| `DDHALINFO` | GetDriverInfo | 0xB00B445E |
| `DDHAL_DDMISCELLANEOUS2CALLBACKS` (0x0E) | CreateSurfaceEx / GetDriverState / DestroyDDLocal | 0xB00BE3AE / 0xB00BE36E / 0xB00BE44E |
| `D3DHAL_CALLBACKS` (0x8C) | ContextCreate / ContextDestroy | 0xB00BEDE0 / 0xB00BF5B0 |
| `D3DHAL_CALLBACKS3` (0x0C) | ValidateTextureStageState / DrawPrimitives2 | 0xB00F7400 / 0xB00F2140 |

`GetDriverInfo` obsługuje GUID-y: Miscellaneous, Miscellaneous2, DDMoreSurfaceCaps, ZPixelFormats, NonLocalVidMemCaps, D3DExtendedCaps, D3DParseUnknownCommandCallback, D3DCallbacks3, VideoPortCallbacks, VideoPortCaps, KernelCallbacks, KernelCaps i ColorControlCallbacks. Na inne odpowiada `DDERR_CURRENTLYNOTAVAIL`.

Przy starcie HAL otwiera `\\.\TRID9910.vxd` i wywołuje `DeviceIoControl(0x8002)` ze strukturą 0x14 B (pola i działanie VxD w sekcji o mini-VDD). Żąda 15 MB na pierścień 5 buforów listy komend po 3 MB albo, przy P+0x543 bit 3, 16 MB: 4 bufory listy po 2 MB i drugi pierścień 4 × 2 MB, prawdopodobnie na wierzchołki ścieżki C. Gdy VxD przydzieli mniej, HAL bierze 4 bufory po (przydzielone MB × 64 KB). Gdy nie przydzieli nic albo wywołanie się nie uda, HAL zapala G+0x56 bit 18 (`AGPCmdListOff`) i pracuje bez list komend (pewne). Sterta tekstur AGP to (RAM − bufory − 12 MB)/2, najwyżej 20 MB, o ile nie nadpisze jej wartość z rejestru (`AGPTextureSize`).

## Możliwości Direct3D zgłaszane przez sterownik

Sterownik to klasyczny HAL DirectX 7 bez sprzętowego T&L: całą geometrię liczy CPU, a układ dostaje wierzchołki już przekształcone. Pod względem rasteryzacji zgłasza jednak sporo, więcej niż sugeruje opis „DX6” w katalogach.

| Cecha | Wartość | Źródło w kodzie |
| --- | --- | --- |
| Interfejs | DX7 DDI: `DrawPrimitives2` i `ValidateTextureStageState`; brak SETTRANSFORM, SETLIGHT | `D3DHAL_CALLBACKS3`, opkody DP2 |
| T&L | brak: `dwMaxActiveLights` = 0, `dwVertexProcessingCaps` = 0 | `D3DHAL_D3DEXTENDEDCAPS` |
| Tekstury | 1–2048 × 1–2048, powtórzenie i proporcje do 2048 | jw. |
| Multitekstura | `wMaxTextureBlendStages` = 3, `wMaxSimultaneousTextures` = 3 | jw. |
| Anizotropia | `dwMaxAnisotropy` = 2 | jw. |
| Guard band | −2048…+2047 (wyłączony dla klasy okna „Example” z SDK) | jw. |
| Wierzchołki poza guard band | układ staje przy x od ok. 2056 (2049 jeszcze rysuje); oryginał przepuszcza je, gdy gra podaje XYZRHW | [45](45-gta3-zaciecia.md) |
| Stencil, Z, W | stencil 8-bit, bufor W, mgła W, Z bias, LOD bias, antyaliasing niezależny od kolejności | `dwRasterCaps` = 0x1673BF |
| Filtrowanie | punkt, liniowe, mipmapy trójliniowe, anizotropowe | `dwTextureFilterCaps` = 0x1F03073F |
| Głębia renderowania i Z | 16 i 32 bit | `dwDeviceRenderBitDepth` = `dwDeviceZBufferBitDepth` = 0x500 |

**Czy układ ma T&L, którego sterownik nie używa? (13.12.2026, pliki z `work/tecra/bak6077/`)**
W badanych ścieżkach dla 9910 nie znaleziono programowania T&L. Porównanie z wersjami NT,
XP Ai1, XP2 i XP4 oraz pomiar na Tecrze zawiera [docs/12](12-tnl.md).
- HAL Toshiby 6046 zeruje `D3DHAL_D3DEXTENDEDCAPS` i nie ustawia świateł ani przetwarzania
  wierzchołków (pewne, z kodu).
- Nowszy HAL Tridenta 6077 ma tę strukturę jako stałą: `dwVertexProcessingCaps` = 0,
  `wMaxVertexBlendMatrices` = 0, za to `dwMaxActiveLights` = 0xFFFFFFFF i 6 płaszczyzn obcinania
  użytkownika. W obu wersjach `D3DDEVICEDESC_V1.dwDevCaps` = 0x0002BE51 bez bitu
  `HWTRANSFORMANDLIGHT`. Przy enumeracji na Tecrze zwykły HAL i RGB Emulation zwracają
  te same możliwości przetwarzania wierzchołków (0x3F), bez osobnego TnL HAL.
- Oba HAL-e zapisują pakietami ten sam zestaw 66 rejestrów (2D, początek obrazu, 3D
  0x2C00–0x2DD8, 0x2F10, 0x2F60). Nie ma rejestrów na macierze, światła ani wierzchołki
  nieprzekształcone; port wierzchołka i formaty z G1 przyjmują tylko x, y, z, 1/w po
  przekształceniu (pewne co do sterowników).
- ICD OpenGL Tridenta `TRIDICDF.DLL` (6077) ma ścieżkę geometrii na CPU („Generic/MMX”,
  zmienna `__GL_FORCE_MMX`), bez śladu geometrii w układzie.
- Broszura Blade T64 wspomina o podziale pracy z CPU bez szczegółów. Z liczby bramek
  nie można wywnioskować, jakie etapy geometrii zaimplementowano.

W broszurze M1644 jest deklaracja sprzętowego T&L dla zintegrowanego rdzenia XP.
Dla osobnego 9910 pozostaje to niepotwierdzone. W Quake 3 przy 1024×768 głównym
ograniczeniem jest wypełnianie pikseli (58 fps z samą pracą CPU wobec 23 fps
z układem, `docs/09`).

Formaty tekstur (18; dla niektórych gier sterownik celowo zgłasza mniej):

- RGB: X1R5G5B5, A1R5G5B5, A4R4G4B4, R5G6B5, X8R8G8B8, A8R8G8B8.
- Paletowe: P4, P8. Luminancja: L8, A8L8.
- Bump mapping: DuDv 16-bit (U8V8), DuDv z luminancją 24-bit i 16-bit (U5V5L6).
- Kompresja: DXT1, DXT2, DXT3, DXT4, DXT5.

Trzy stopnie tekstur przy dwóch jednostkach na potok najpewniej wynikają z renderowania wieloprzebiegowego; związek z liczbą stopni nie został jeszcze potwierdzony. DrawPrimitives2 powtarza cały zestaw prymitywów w pętli (funkcja 0xB00C1200), dopóki stan wymaga kolejnego przebiegu.

Z wybranym antyaliasingiem (`D3DRENDERSTATE_ANTIALIAS` = 2) sterownik dla powierzchni o szerokości 640 przydziela bufor 1024×960 i renderuje w nim z nadpróbkowaniem (współczynniki ok. 1,52 i 1,68).

## Ścieżki renderowania

DrawPrimitives2 (0xB00F2140, ok. 21 KB kodu) ma trzy ścieżki wysyłania trójkątów. Wybór zależy od flagi listy komend (`DAT_b010d0f4`) i flagi pobierania wierzchołków przez układ (`DAT_b010d134`).

| Ścieżka | Jak działa | Koszt na trójkąt |
| --- | --- | --- |
| A. Bezpośrednie MMIO | CPU zapisuje format wierzchołka (0x2818), komendę prymitywu (0x281C) i wartości wierzchołków do portu 0x2820–0x2864 | wywołanie funkcji na trójkąt i na wierzchołek, zapisy do niebuforowanego MMIO |
| B. Lista komend, wierzchołki z CPU | to samo, ale zakodowane w buforze AGP (słowa 0xFF80… plus dane wierzchołków) | kopiowanie wierzchołków przez CPU |
| C. Lista komend, pobieranie przez układ | pakiet 0x7FD0–0x7FD5 z adresem bufora wierzchołków, opisem układu składowych i trzema 16-bitowymi indeksami | nagłówek 8 słów na wywołanie, potem 3 słowa na trójkąt listy albo 2 słowa na kolejny wierzchołek paska; 12 słów na trójkąt tylko w trybach wypełnienia „punkty” i „siatka” |

**Status ścieżki C na 9910.** Format 7FDx odtworzono z kodu HAL-a.
W [próbach GEOPROBE](12-tnl.md) część nagłówków trafiła do pól
wierzchołka. [Zapis oryginału z 19.12.2026](25-tnl-vertexbufenable-6046.md)
potwierdził emisję 7FDx i uszkodzenie pierwszego obrazu.
Nie potwierdzono poprawnego pobrania z AGP. Poniższe opisy
ścieżki C dotyczą zamierzonego działania sterownika.

**Ścieżka C jest domyślnie wyłączona.** Włącza ją wartość `VertexBufEnable` = 1 w podkluczu `tConfig`, a INF jej nie ustawia. Nawet po włączeniu działa tylko dla buforów wierzchołków leżących w pamięci karty lub AGP. Wierzchołki z pamięci aplikacji, typowe dla gier DX5 i DX6, zawsze kopiuje CPU (ścieżka B). Bez listy komend zostaje ścieżka A.

Wspólne cechy wszystkich ścieżek:

- **Culling.** W ścieżkach A i B, gdzie CPU i tak kopiuje wierzchołki, sterownik liczy orientację każdego trójkąta i pomija tylne ścianki przed kopiowaniem. W ścieżce C odrzucanie robi układ: bit 27 rejestru 0x2C04 je włącza, a bit 16 komendy prymitywu wybiera kierunek.
- **Ponowne użycie wierzchołków.** W ścieżce B sterownik porównuje indeksy kolejnych trójkątów listy. Gdy trójkąt dzieli krawędź z poprzednim, wysyła tylko jeden nowy wierzchołek z kodem w komendzie: 0x8000 to trzy nowe wierzchołki, a 0x4600, 0x7000 i 0x3800 to jeden nowy w określonym miejscu. Układ ma więc sprzętowe pamiętanie trzech ostatnich wierzchołków.
- **Stan w rejestrach cieniowych.** Render states i texture stage states zmieniają tylko kopię rejestrów w kontekście. Przed pierwszym prymitywem po zmianie funkcja 0xB00E1470 (MMIO) lub 0xB00E2AA0 (lista komend) wysyła zmienione grupy rejestrów 0x2C00–0x2DD8.
- **Wieloprzebiegowość.** Po narysowaniu zestawu sterownik pyta funkcję 0xB00C1200, czy potrzebny jest kolejny przebieg, i wtedy wysyła geometrię jeszcze raz.
- **Zapis do bufora śledzenia.** Gdy w kontekście ustawiona jest flaga +0x294, każdy zapis rejestru trafia dodatkowo do bufora par (rejestr, wartość). To gotowy mechanizm do podglądu strumienia rejestrów w proxy-HAL-u.

## Mapa rejestrów MMIO (odtworzona z HAL-a)

Adresy są względem BAR1 (MMIO). Znaczenia pochodzą z tego, jak HAL używa rejestrów; pola oznaczone „?” są przypuszczeniem.

**Silnik 2D (używany przez DirectDraw Blt)**

| Rejestr | Zawartość |
| --- | --- |
| 0x2120 | stan. Bit 2 = 1: nie czeka żadna zmiana początku obrazu; gaśnie od zapisu 0x216C i wraca przy najbliższym odświeżeniu (pewne, `ENGTEST`, `docs/05`). HAL uznaje po nim Flip za zakończony, mini-VDD czeka na niego po zapisie 0x216C, a HAL także przed uruchomieniem każdej listy komend. Bit 7 = 1, gdy pracuje silnik 2D (pewne, `ENGTEST`); gaśnie ok. 1 µs przed bitem 31 rejestru 0x2800. Bit 5 = 1, gdy w kolejce w pamięci karty czekają zapisy (prawdopodobne, `ENGTEST` q, wiersz 0x2F00–0x2F08). W bezczynności 0x04 |
| 0x216C | początek obrazu: offset w bajtach (wyrównany do 4) z bitami 25 i 26; Flip wpisuje offset \| 0x06000000, przy kontekście D3D samo 0x02000000 i adres do ukrytego 0x2F10 (pewne co do kodu). Mini-VDD wpisuje 0x04000000 przed przejściem do VGA i przed uśpieniem, między dwoma czekaniami na 0x2120 bit 2 |
| 0x2110 | mini-VDD wpisuje 0x10000000 przed przejściem do VGA, ale tylko dla starszych układów (nie XP) |
| 0x2124 | słowo komendy: bajt 0 = operacja, bajt 1 = kod formatu pikseli, bajt 2 = flagi, bajt 3 = ROP; zapis uruchamia operację. Dekoder zna pięć operacji: bity 0–2 = 0 nic, 2 kopia ROP4 (wypełnienie), 3 odcinek poziomy, 4 linia Bresenhama (te trzy przy zgaszonym bicie 3), każda inna wartość to kopia (pewne, `OPPROBE`, `docs/11`). Skalowania nie ma |
| 0x2128 | flagi rysowania: 4 dla kopii, 0x4000 dla wypełnienia, 0x1000 klucz źródła, 0x10000 klucz celu, bity 0–1 dla powierzchni w AGP (`docs/06`). Bitów kierunku nie ma: przy nakładaniu układ sam wybiera kierunek (pewne, `ENGTEST`) |
| 0x2130, 0x2134 | klucz koloru źródła (0x2130, włączany bitem 0x1000 w 0x2128) i celu (0x2134, bit 0x10000). Przy 16 bpp wartość powielona w obu połówkach, przy 8 bpp w czterech bajtach; HAL bierze tylko dolną granicę zakresu (pewne, kod i `DDTEST` 10–11 w `docs/05`) |
| 0x2138 | współrzędne celu X<<16 \| Y |
| 0x213C | współrzędne źródła X<<16 \| Y |
| 0x2140 | rozmiar: szerokość<<16 \| wysokość (bez odejmowania 1); 0x2142 to długość odcinka (operacja 3) |
| 0x2144 | wzór linii (operacja 4, z `.drv`) |
| 0x2148, 0x214C | rogi prostokąta przycinania X<<16 \| Y (prawy dolny włącznie), włączane bitem 30 rejestru 0x2128 (z `BITBLT` w `.drv`, prawdopodobne) |
| 0x2150 | powierzchnia celu: bity 0–20 = offset/16, bity 22–31 = pitch/16 |
| 0x2154 | powierzchnia źródła, kodowanie jak 0x2150 |
| 0x2158, 0x215C | kolor pierwszego planu i tła |
| 0x2126 | bit 0 ustawiany przy inicjalizacji, bit 1 przy `InternalBusIs128` (z `.drv`) |
| 0x2180–0x21FF | okno danych: wzór 8×8 i dane jednobarwne, do 32 słów naraz (z `.drv`). Przy odczycie zbiór rejestrów silnika 2D to 0x2120–0x215F, a reszta 0x2100–0x21FF to jego lustra (`MMIOSCAN`, `docs/11`) |

**Listy komend (bus master)**

| Rejestr | Zawartość |
| --- | --- |
| 0x234C | długość: ((bajty/8) − 1) << 13 (w datasheecie i1: „X Direction”, liczba ośmiobajtowych słów minus jeden, bity 31–13) |
| 0x2350 | adres fizyczny bufora (i1: adres w pamięci systemowej, bit 0 to wyzwalacz operacji listy, ten sam co 0x2368 bit 19) |
| 0x2354 | zerowany przed startem |
| 0x2368 | start: 0xA0000 (pamięć lokalna/PCI) albo 0xA0001 (AGP). Według datasheetu i1: bit 19 = odczyt kanału 1 (list), bit 17 = cel kanału 1 to kolejka komend silnika, bit 16 = kanał 1 włączony, bit 18 = przerwanie kanału 1, bit 0 = kanał 0 (tekstury z AGP); HAL wpisuje więc bity 19 i 17, a przy AGP też 0 (prawdopodobne dla XP) |
| 0x236C | 0x10000000 przed startem (reset licznika?) |
| 0x2370 | stan; bit 8 = transfer w toku (i1: kanał 1 zajęty; bit 9 = przerwanie kanału 1, bit 0 i 1 kanał 0, bit 16 i 17 kanał 2) |

Układ rejestrów od 0x2300 zgadza się z opisem bus mastera w karcie katalogowej CyberBlade i1 (VT8601A).

**Silnik 3D: sterowanie i wierzchołki**

| Rejestr | Zawartość |
| --- | --- |
| 0x2800 | stan silników. Bit 31 = 1: silnik 2D bezczynny, gaśnie na czas operacji 2D razem z bitem 9 (pewne, `ENGTEST`); bit 0 = bezczynność 3D albo listy (przy operacji 2D się nie zmienia). `.drv` uznaje cały układ za bezczynny przy 0x2800 & 0xC1FF77FF = 0x80AA02FF; w bezczynności 0x84AA8AFF. W trakcie pracy 3D wartość zmienia się bez przerwy, przy samych operacjach 2D tylko na kilka µs na końcu każdej; na zatrzymanym układzie stoi, poza bitami 0, 1 i 17, które przy postoju silnika 2D migoczą. Przy zmianie trybu ekranu przez ok. 0,2 s odczyt daje same jedynki (pewne, [07](07-opengl.md)) |
| 0x2804 | `.drv` wpisuje przy ustawianiu trybu stałą 0x19980824 (znaczenie nieznane) |
| 0x2818 | format wierzchołka: bity 8–15 = składowe (0x8000 z, 0x4000 rhw, 0x2000 kolor, 0x1000 specular, 0x0C00 tekstura 0, 0x0300 tekstura 1), młodszy bajt = rodzaj prymitywu (`docs/08`) |
| 0x281C | komenda prymitywu; wzór 0x1FFF00 w bitach 8–20 oznacza zawieszenie |
| 0x2820–0x2864 | port danych wierzchołków (do 18 słów) |

**Silnik 3D: stan renderowania (zapisywany z rejestrów cieniowych)**

| Rejestr | Zawartość |
| --- | --- |
| 0x2C00 | bit 8 = stencil, bit 12 = Z bias |
| 0x2C04 | włączniki: bit 0 dithering, 1 alpha blend, 2 mgła, 3 specular, 5 klucz koloru, 8 perspektywa, 11 wzór linii, 12 stipple, 15 alpha test, 19 zapis Z, 20 test Z, 22 kolejka zapisów w pamięci karty (wiersz 0x2F00–0x2F08), 27 culling?. Stan D3D zapisuje cały rejestr, więc gasi też bit 22 |
| 0x2C08–0x2C14 | tryb mgły, kolor mgły, początek mgły, 1/(koniec − początek) (`docs/08`) |
| 0x2C1C, 0x2C20 | Z bias |
| 0x2C24, 0x2C28 | bufor Z: adres i pitch |
| 0x2C30, 0x2C38 | zero w stanie D3D; współczynniki mieszania są w 0x2C3C (`docs/08`) |
| 0x2C34 | bity 16–23 = wartość odniesienia alfa, bity 29–31 = funkcja testu alfa |
| 0x2C50, 0x2C54 | cel renderowania: adres, pitch; bity 24–27 rejestru 0x2C54 = ROP2 |
| 0x2C60–0x2C70 | stencil: maska zapisu, maska, wartość odniesienia, operacje i funkcja (bity 25–27) |
| 0x2C80, 0x2C84 | rozmiar celu i prostokąt obcinania |
| 0x2C8C | wzór linii |
| 0x2C94 | maska zapisu kolorów (plane mask) |
| 0x2CBC, 0x2CC0 | wybór tablicy (0x20000 = tablica mgły) i port danych tablicy, 64 słowa |
| 0x2D00–0x2DD8 | jednostki teksturujące, gniazda poziomów mipmap i kombinery: opis w `docs/08` (etap G1) |
| 0x2D28 | kolor ramki tekstury |

**Rejestry ukryte**

| Rejestr | Zawartość |
| --- | --- |
| 0x2FFC | klucz odblokowania; przed każdym zapisem do 0x2F40–0x2F50 HAL wpisuje kolejno 0x46455858 i 0x41584998 |
| 0x2F40–0x2F50 | parametry silnika 3D przywracane po resecie (stałe wartości) |
| 0x2F70, 0x2F74 | `.drv` wpisuje tu te same dwie wartości klucza co HAL do 0x2FFC, raz przed serią zapisów |
| 0x2F00–0x2F08 | kolejka zapisów rejestrów w pamięci karty, 256 KB: 0x2F00 = adres/16 (odczyt zwraca 0), 0x2F04 = rozmiar/16 − 1, 0x2F08 = 0x882000 (0x2000 to prawdopodobnie rozmiar/32, reszta nieznana); włącza ją bit 22 rejestru 0x2C04. Gdy silnik pracuje albo kolejka nie jest pusta, zapisy rejestrów trafiają do pierścienia, a układ wykonuje je sam po kolei; CPU nie czeka. Odpowiada „Command List Control Unit” z datasheetu CyberBlade i1 (tam rejestry 0x23B0/0x23B4). Sprawdzone `ENGTEST` q: cztery operacje zapisane w 2,2 µs, 50 kopii w 29 µs, wszystkie piksele dobre (pewne, że zapisy bez czekania wychodzą dobrze z kolejką; kontroli bez kolejki nie było) |
| GR2A bit 0 | `.drv` gasi go na czas odpytywania stanu i na stałe po załadowaniu HAL-a; znaczenie nieznane. Kolejka w pamięci karty działa przy nim zgaszonym i zapalonym, a stan da się czytać w obu ustawieniach (`ENGTEST` q, pewne) |

Pełne pary „offset rejestru cieniowego → rejestr” są w skrypcie `re/tools/regmap.py` w przestrzeni roboczej. Nie publikuję tu kodu ani listingów Tridenta, tylko wnioski o rejestrach sprzętu.

## Format pakietów listy komend

Lista komend to ciąg słów 32-bitowych w buforze AGP (albo w pamięci lokalnej). Układ czyta go sam jako bus master. Rodzaje słów poniżej potwierdza zapis list z przebiegu `D3DBENCH` (`docs/05`, „Diagnoza 3D”): wszystkie słowa rozkładają się na te pakiety, bez nieznanych.

| Słowo | Znaczenie | Pewność |
| --- | --- | --- |
| `0x7F88 iii M` | zapis rejestru: `iii` = (rejestr − 0x2000)/4, `M` = maska bajtów (0xF = całe słowo); następne słowo to wartość | wysoka |
| `0x7F9x …`, `0x7FAx …` | zapis 2 albo 3 rejestrów jednym nagłówkiem, (bity 20–21) + 1 słów danych: bity 10–19 = indeks pierwszego rejestru, bity 0–4 (i 5–9 przy trzech) = młodsze bity indeksu kolejnych w tym samym bloku 32 rejestrów (`docs/08`); np. bufor Z (adres i pitch), cel rysowania, prostokąt obcinania | wysoka |
| `0x7FB0 \| n << 10 \| iii` | seria: n kolejnych słów od rejestru 0x2000 + 4·iii (np. adres tekstury 0x2D50) | wysoka |
| `0xFF80 0000` | NOP, wypełnienie do 16 bajtów na końcu bufora | wysoka |
| `0xFF80 0000 \| v`, v z bitem 0 | komenda trójkąta (jak zapis 0x281C), po niej dane wierzchołków; bit 0x8000 = trzy nowe wierzchołki, bit 0x4000 = jeden nowy (pasek, wachlarz, drugi trójkąt czworokąta) | wysoka |
| `0xFF80 0000 \| v`, v bez bitu 0 | format wierzchołka (jak zapis 0x2818); młodszy bajt to rodzaj prymitywu | wysoka |
| `0x7FD0 …` do `0x7FD5 …` | pobieranie wierzchołków przez układ: nagłówek z formatem, dwie połówki adresu bufora wierzchołków, dwa słowa opisu układu składowych (po 4 bity na składową), parametr dodatkowy | średnia |
| `0x7FD04210` | terminator pakietu pobierania wierzchołków | średnia |

**Format wierzchołka** (z zapisu list, pewne po G1, `docs/08`): wierzchołek ma słowa x i y, a potem po jednym słowie na każdy zapalony bit 8–15 formatu: 0x8000 z, 0x4000 rhw, 0x2000 kolor, 0x1000 specular, 0x0C00 współrzędne tekstury 0 (u, v), 0x0300 tekstury 1. Trójkąt bez tekstury z z, rhw i kolorem to 1 + 3 × 5 = 16 słów, z teksturą 22 słowa.

**Jak oryginał koduje typowe operacje** (z zapisu list, pewne dla `D3DBENCH`):

- Lista trójkątów: komenda i trzy pełne wierzchołki na każdy trójkąt.
- Indeksowany czworokąt (dwa trójkąty ze wspólną krawędzią): drugi trójkąt jako komenda z jednym wierzchołkiem.
- Pasek: po pierwszym trójkącie komenda z jednym wierzchołkiem na każdy kolejny (6 słów zamiast 16).
- Clear koloru i Z: dwa wypełnienia silnikiem 2D, każde z trzema blitami 1×1 (obejście błędu, „Synchronizacja” niżej).
- Zmiana tekstury: ok. 15 zapisów rejestrów stanu (0x2C00, 0x2C04, 0x2D00, 0x2D04, 0x2D0C, 0x2D10, 0x2D30, 0x2D38, 0x2D80, 0x2D94, 0x2D98, 0x2DB0, 0x2DC8, 0x2DD4, 0x2DD8), seria z adresem tekstury do 0x2D50 i nowy format wierzchołka; z tych wartości przy zmianie między dwiema teksturami tego samego formatu zmienia się tylko adres.

**Koszt pakietów** (zmierzony `LISTTEST`, `docs/05`): układ pobiera listę w tempie 23 ns na słowo (ok. 174 MB/s z AGP); zapis rejestru kosztuje tyle co jego dwa słowa (46 ns), także dla rejestrów 3D; uruchomienie listy to ok. 7 µs narzutu.

Pakiet w ścieżce z pobieraniem wierzchołków przez układ (przy pełnym wypełnieniu) obejmuje całe wywołanie jednego typu prymitywu:

1. Nagłówek `0x7FD0` z formatem wierzchołka.
2. `0x7FD1` i `0x7FD2` z młodszą i starszą połową adresu bufora wierzchołków.
3. `0x7FD3` i `0x7FD4` z układem składowych wierzchołka (po 4 bity na składową).
4. `0x7FD5` z parametrem dodatkowym.
5. Dwa słowa `0xFF80…`: komenda prymitywu i format wierzchołka.
6. Indeksy wierzchołków, każdy w osobnym słowie 32-bit. Lista: trzy słowa na trójkąt. Pasek: trzy pierwsze indeksy, potem para (słowo komendy `0xFF80…`, indeks) na każdy kolejny wierzchołek; komenda ma na przemian bity 0x4600 i 0x7000.
7. Terminator `0x7FD04210`.

Indeksowana lista trójkątów kosztuje więc 3 słowa na trójkąt plus 9 słów na wywołanie. To rozsądny format. Wersja z nagłówkiem powtarzanym przy każdym trójkącie (12 słów) występuje tylko w trybach wypełnienia „punkty” i „siatka”. Indeksy zajmują pełne słowa, choć mają 16 bitów; czy układ przyjmie je spakowane po dwa, trzeba sprawdzić na sprzęcie.

Po zamknięciu bufora HAL dopełnia go słowami NOP do wielokrotności 16 bajtów, oznacza jako oczekujący i przechodzi do następnego. Jeśli silnik nie jest zajęty (0x2370 bit 8 = 0), od razu startuje transfer.

## Synchronizacja, reset i obejścia błędów układu

**Czekanie.** Funkcja 0xB00BE9D9 najpierw czeka, aż skończy się transfer listy komend (0x2370 bit 8), potem aż silnik 3D będzie bezczynny (0x2800 bit 0). Limity to 100 000 i 5 000 000 odczytów MMIO. Każdy odczyt przez PCI trwa wiele cykli procesora, więc drugi limit to rząd wielu sekund.

**Wykrywanie zawieszenia.** Sterownik uznaje silnik za zawieszony po przekroczeniu limitu albo gdy bity 8–20 rejestru 0x281C mają wzór 0x1FFF00. Wtedy wykonuje reset:

1. Przełącza rejestry CR3A (0x34, potem 0x30) i CR36 (0x98).
2. Pięć razy odblokowuje rejestry ukryte kluczem w 0x2FFC i wpisuje stałe do 0x2F40–0x2F50.
3. Ustawia flagi w 0x2126, zakłada listy komend od nowa i oznacza cały stan 3D do ponownego wysłania.
4. Czeka, aż 0x2800 pokaże bity 31 i 0.

Ta kolejność działa: `glide/hang.c` odzyskał nią układ w środku gry, bez restartu Windows (pewne, 23.12.2026, [43](43-plan-glide.md)). Bajt 0x2126 trzeba po resecie wpisać z powrotem.

**Obejście w Blt.** Po każdym wypełnieniu, a po kopii tylko przy istniejącym kontekście Direct3D, HAL powtarza komendę dwa razy z rozmiarem 1×1 piksela. Prawdopodobny powód: pierwszy trójkąt po operacji 2D układ wstrzymuje, dopóki silnik 2D ma coś w kolejce, ale zapisów rejestrów idących za tym trójkątem już nie (pewne, zmierzone 23.12.2026). Trójkąt rysuje się wtedy ze stanem następnych, a układ potrafi stanąć. Blity 1×1 tylko opóźniają listę i po kilku operacjach 2D nie wystarczają. Pewnym sposobem jest trójkąt poza oknem obcinania wysłany przed grupą operacji 2D i po niej, z tym samym stanem co sąsiednie, a blity 1×1 są wtedy w liście zbędne ([43](43-plan-glide.md), „Zawieszenia układu i ich przyczyna”).

**Blt i lista komend.** Poprawka wcześniejszego opisu („Blt opróżnia potok i programuje silnik przez MMIO”): w trybie listy Blt wpisuje rejestry silnika 2D do bieżącego bufora jako pakiety zapisu (pewne). Bez kontekstu D3D i z kontekstem w oknie zamyka bufor po każdym blicie, a kolejny bufor uruchamia dopiero po bezczynności układu, więc w locie jest najwyżej jeden blit i CPU czeka na poprzedni. Pełne opróżnienie potoku przed blitem robi tylko z kontekstem w oknie (bez klucza koloru) i przy kopii z pamięci systemowej. Szczegóły kodowania rejestrów: `docs/06`.

**Rejestry `EnableAGPAdjust`.** Gdy ta wartość jest w rejestrze Windows, HAL ustawia SR11 = 0x92, GR A2 = 0x13 i przełącza GR A1 między 0x93 a 0x13. Znaczenie tych bitów nie jest znane; to prawdopodobnie strojenie interfejsu AGP.

## Ustawienia w rejestrze i wyjątki dla gier

Oba moduły mają sporo przełączników. Część z nich przyda się do pomiarów jeszcze przed napisaniem nowego kodu: można nimi wyłączać pojedyncze ścieżki oryginalnego sterownika.

**HAL (`trid9910.dll`)** czyta ustawienia z trzech miejsc: podklucza `tConfig` w kluczu sterownika (to samo miejsce, które wypełnia INF), klucza `HKLM\SOFTWARE\Trident Microsystems\D3DPerformance` oraz pliku INI `BladeXP.dat` w katalogu systemowym Windows.

| Wartość | Gdzie | Działanie (wg kodu) |
| --- | --- | --- |
| `VertexBufEnable` | `tConfig` | włącza pobieranie wierzchołków przez układ; **domyślnie wyłączone**, włącza je tylko wartość 1, a INF jej nie zapisuje |
| `AGP2XMode`, `AGPTexSys`, `MCEnable` | `tConfig` | tryb AGP 2×, tekstury w AGP, kompensacja ruchu DVD; domyślnie włączone, wyłącza je wartość 0 |
| `AGPCmdBufSize`, `AGPTextureSize` | `tConfig` | rozmiar buforów listy komend i sterty tekstur AGP |
| `TextureFormatCnt` | `tConfig` | ile formatów tekstur zgłaszać: mniejsza z wartości z rejestru i domyślnej (18), nie mniej niż 10; INF ustawia 20, więc wychodzi 18 |
| `EnableAGPAdjust` | `D3DPerformance` | strojenie rejestrów SR11, GR A1, GR A2 |
| `ForceAGPTexture` | `D3DPerformance` | wymusza tekstury w AGP |
| `ZDualPort`, `TDualPort` | `D3DPerformance` | sprawdzane tylko przy jednej z flag konfiguracji G; dotyczą obszaru 16 MB za początkiem framebuffera; znaczenie niejasne |
| `OperationFlags`, `TextureFormatCnt`, `ViewPortAdjust` | `BladeXP.dat` | profil dla programu: sekcja INI to ścieżka pliku programu; pliku nie ma w pakiecie |

**Sterownik 2D (`trid9910.drv`)** czyta podklucz `tConfig` przy starcie. Większość wartości to pojedyncze bity w słowach flag G, opisane w tablicy (nazwa, słowo, maska, wartość domyślna). Wartość tekstowa „1” ustawia bit, który domyślnie jest zgaszony; w drugiej grupie domyślnie zapalony bit gasi dopiero „0”. Inna wartość albo brak wpisu zostawia ustawienie domyślne (pewne). Bity czyta też HAL, więc część z tych przełączników działa na Direct3D.

| Wartość | Bit w G | Domyślnie | INF | Do czego służy (wg kodu) |
| --- | --- | --- | --- | --- |
| `NotBiosDefRef` | +0x56 bit 12 | 0 | – | |
| `MonitorDeviceSwitching` | +0x62 bit 5 | 0 | – | |
| `PCIRetryOff` | +0x62 bit 19 | 0 | 0 | |
| `OffScreenDeviceBitmap` | +0x62 bit 10 | 0 | 1 | bitmapy GDI w pamięci karty |
| `AGPCmdListOff` | +0x56 bit 18 | 0 | 0 | HAL nie używa list komend |
| `2DAGPCmdListOn` | +0x5A bit 15 | 0 | – | lista komend dla 2D (niżej) |
| `PCICmdListOff` | +0x56 bit 17 | 0 | 0 | wyłącza obszar 256 KB z rejestrów 0x2F00–0x2F08 (niżej) |
| `AGPTextureOff`, `AGPTextureOnly`, `ForceAGP1X` | +0x5A bity 1, 2, 3 | 0 | – | |
| `ForceDVDAGP1X` | +0x56 bit 8 | 0 | – | |
| `AGPFlagEffect` | +0x5A bit 5 | 0 | – | |
| `TVBypassIsOff` | +0x5A bit 18 | 0 | – | |
| `DrvSupportSubtitle`, `InternalBusIs128`, `MonitorHas2State` | +0x5E bity 0, 2, 5 | 0 | – | `InternalBusIs128` ustawia bit 1 rejestru 0x2126 |
| `PowerSavingOn` | +0x5E bit 11 | 0 | – | |
| `EnableDualPort`, `EnableMemPatch`, `EnableS2MPatch` | +0x5E bity 3, 7, 10 | 1 | – | |
| `CubemapTexture`, `HSCBOff`, `EnableAGPDrvDefault` | +0x5E bity 12, 13, 14 | 1 | – | |

Poza tablicą: `GraphicEngineDisable` = 1 ustawia flagę obu urządzeń, przez którą całe GDI idzie do silnika DIB (dobry przełącznik do pomiaru), a obrót ekranu i ustawienia TV są czytane osobno.

**Ustawienia dla programu (ContextCreate, 0xB00BEDE0).** Przy tworzeniu kontekstu HAL bierze klasę okna z `GetForegroundWindow` i szuka jej w tablicy pod 0xB010D13C (16 B na wpis: nazwa, flagi zachowania kontekstu +0x2A4, wartość dla +0x624, bajty ustawień), potem w `BladeXP.dat` w katalogu systemowym (sekcja = klasa okna, `GetPrivateProfileInt`: `OperationFlags` nadpisuje flagi, `TextureFormatCnt`, `ViewPortAdjust`). Znaczenie bitów flag +0x2A4 z kodu: bit 0 = Lock wraca od razu, bez żadnego czekania na układ (gdy działa lista komend i kontekst jest pełnoekranowy); bit 1 = przed puszczeniem listy nie czekać na bit 2 rejestru 0x2120; bit 2 = zmiana w Blt i w blicie tekstur; bit 4 = inna stała viewportu (pewne co do miejsc w kodzie, skutki prawdopodobne). Benchmark `BenD3DIM` (najpewniej 3D WinBench) dostaje flagi 5, więc Lock bez synchronizacji, i dodatkowo bit 1; okno `Afx:400000:3` dostaje bit 2. W pewnym warunku ContextCreate przy celu rysowania szerokości 640 kasuje bity 0, 1 i 4 (prawdopodobne); profil `OperationFlags` = 1 albo 2 dla `D3DBENCH` w 640×480 nie zmienił pomiarów (`docs/05`).

**Wyjątki dla gier.** HAL rozpoznaje aplikacje po klasie okna, tytule albo nazwie pliku i wtedy zmienia zachowanie, najczęściej liczbę zgłaszanych formatów tekstur lub ustawienia viewportu:

- NHL 2000, Deus Ex (klasa okna silnika Unreal), Metal Gear Solid PC, gra The Creative Assembly;
- Need for Speed High Stakes i NFS3, gry z powłoki okien Looking Glass (prawdopodobnie silnik Dark: Thief, System Shock 2), Battlezone 2;
- Baseball 2000, Triple Play 2001, FIFA 2000, gry na silniku LithTech;
- pliki `TW2001.EXE`, `GAME.RUN`, `GAME2.RUN`;
- benchmarki: BenD3DIM, ZDBench32Frame, „DirectDraw Test Application”, przykłady z SDK (klasa „Example”).

HAL czyta też plik `\BladeXP.dat` z katalogu systemowego. To baza profili gier w formacie INI, opisana w tabeli powyżej; sterownik jej nie instaluje.

Ta lista to najpewniej lista gier, w których sterownik miał znane błędy. Warto z niej zrobić zestaw testów zgodności nowego sterownika.

## Sterownik 16-bitowy `trid9910.drv`

Wnioski z pełnej dekompilacji (555 funkcji). Adresy jak w Ghidrze: segmenty kodu 1000–1040, dane (DGROUP) 1048. Pewność: „pewne” oznacza wprost z kodu, „prawdopodobne” to interpretacja, „do sprawdzenia” wymaga Tecry albo innego modułu.

### Budowa

- Ministerownik na silniku DIB Microsoftu. Każdy eksport GDI albo programuje układ, albo oddaje pracę funkcji silnika DIB o tym samym znaczeniu. Proste eksporty (`COLORINFO`, `PIXEL`, `SCANLR` i podobne) od razu skaczą do silnika DIB (pewne).
- `BITBLT` i `EXTTEXTOUT` skaczą przez dwa wskaźniki w DGROUP (0x2D90 i 0x2D98). Domyślnie wskazują wersje z zapisem rejestrów przez MMIO (1028:0110, 1000:8100). Gdy działa lista komend 2D, sterownik podmienia je na wersje z listą (1030:0110, 1000:99A0). `OUTPUT`, `DIBTODEVICE` i `STRETCHDIBITS` mają obie wersje w sobie i wybierają je flagą G+0x56 bit 19 (pewne).
- Segment 1020 obsługuje programowy obrót ekranu (90°, 180°, 270°) przez bufor cienia (prawdopodobne).
- Importuje tylko KERNEL, DIBENG i WIN87EM. Z mini-VDD rozmawia przez API VDD, a z HAL-em przez strukturę G (pewne).

### Struktura G i stan sterownika

G to fragment segmentu danych `.drv` pod DGROUP:0x652A, długości 0x127 B, zerowany przy starcie. Punkt wejścia API VDD (+0x02) sterownik pobiera zaraz potem przez INT 2Fh, AX=1684h, BX=000Ah (pewne). Pola wspólne z HAL-em opisuje tabela w sekcji o inicjalizacji.

Stan sterownika trzymany w słowach flag, wybór (pewne z kodu, nazwy moje):

| Bit | Znaczenie |
| --- | --- |
| +0x56 bit 0 | Windows w tle (pełnoekranowy DOS): nie dotykać układu |
| +0x56 bit 10 | DOS ma pamięć VGA (zapala się też na chwilę przed bitem 0): `DrawPrimitives2` i `Blt` HAL-a zwracają sukces bez rysowania, Lock zwraca `DDERR_WASSTILLDRAWING` |
| +0x56 bit 2 | przechwycenia INT 10h i INT 2Fh są założone |
| +0x56 bit 19 | lista komend 2D gotowa i używana |
| +0x5A bit 6 | kontekst D3D przy kolejce zapisów (zapala ContextCreate HAL-a, gasi ContextDestroy przy pustej tablicy kontekstów); przy nim zmiana trybu w `.drv` gasi SR99 bit 0 i rampa gammy nie działa w hi-color (docs/09) |
| +0x5A bit 9 | obszar 256 KB z rejestrów 0x2F00–0x2F08 włączony |
| +0x5A bit 27 | działa DirectDraw (obiekt sterownika istnieje) |
| +0x5A bit 28 | gra LithTech (HAL po nazwie klasy okna, gasi razem z bitem 6) |
| +0x62 bit 4 | Windows 98 lub nowszy (wersja ≥ 4.10 z `GetVersionEx`) |
| +0x62 bit 11 | DirectDraw ma utworzony obiekt sterownika (licznik w P) |
| +0x62 bit 15 | numer kompilacji systemu ≥ 0x403; Windows 98 to spełnia. Od tego bitu zależy, czy funkcje czekania sprawdzają transfer listy komend |

### Współpraca z DirectDraw i HAL-em

Sterownik obsługuje polecenia DCI, którymi DirectDraw w Windows 98 rozmawia ze sterownikiem ekranu (escape w `CONTROL`, funkcja 1008:A5F6; pewne):

- `DDGET32BITDRIVERNAME` zwraca nazwę `TRID9910.DLL`, wejście `DriverInit` i wskaźnik 16:16 na G jako kontekst. Zaraz potem `.drv` zapamiętuje rejestr GR2A i gasi jego bit 0.
- `DDCREATEDRIVEROBJECT` buduje `DDHALINFO` (1008:DC4E) i zwraca jego adres. Warunkowa sterta 16 MiB od G+0x10D (1008:DFA8–E055) i sterta AGP o rozmiarze z P+0x547 (1008:E093–E0D5) mają osobne warunki aktywacji.
- `DestroyDriver` to 16-bitowy callback `.drv` (1008:DB62) wpisany do `DDHAL_DDCALLBACKS`.

**Wejście w tryb DirectDraw.** Utworzenie obiektu sterownika (1008:DABA, wołane też po zmianie trybu) robi kolejno (pewne):

1. zwiększa licznik użyć i ustawia G+0x62 bit 11;
2. zwalnia bufory listy komend 2D w mini-VDD i przełącza `BITBLT` z powrotem na MMIO;
3. ustawia „działa DirectDraw” (G+0x5A bit 27);
4. czeka na bezczynność układu i gasi bit 22 rejestru 0x2C04 (obszar 256 KB);
5. wypełnia `DDHALINFO` i woła funkcję z P+0x0C.

`DestroyDriver` cofa te zmiany: przywraca GR2A, gasi bit 27, włącza obszar 256 KB i listę komend 2D, jeśli była włączona w rejestrze.

**Skutek flagi „działa DirectDraw”.** Przed każdą przyspieszoną operacją GDI `.drv` czeka na koniec bieżącego transferu listy komend i na bezczynność całego układu. To samo robi `deBeginAccess` (1008:8A1A), callback, który silnik DIB woła przed każdym programowym dostępem do pamięci karty. Bez DirectDraw ten callback czeka tylko na bezczynność układu (pewne).

**Bajt „silnik zajęty” (G+0x88).** `.drv` wpisuje 0xFF na czas pętli rysowania glifów i części blitów, HAL na czas Lock, Blt i DrawPrimitives2; po pracy oba wpisują 0. Żaden z nich go nie czyta. Mini-VDD przekazuje adres bajtu do VDD Microsoftu usługą `Set_Sleep_Flag_Addr` (pewne), więc VDD nie przełącza ekranu, np. na pełnoekranowy DOS, dopóki bajt jest niezerowy (prawdopodobne, ze znaczenia usługi). Adres dostaje też każdy program, który zapyta przez prywatną escape (kod 0x6C).

**API VDD.** `.drv` woła punkt wejścia z G+0x02 z EAX = 0x83, numerem podfunkcji w ECX i argumentem w EDX (pewne). Wywołanie trafia do funkcji `REGISTER_DISPLAY_DRIVER` mini-VDD. Po ustawieniu trybu `.drv` przekazuje adresy bajtu zajętości i słów flag oraz liniowe adresy MMIO i framebuffera; podfunkcje 8, 9 i 0xC obsługują bufory listy komend 2D. Pełna tabela podfunkcji jest w sekcji o mini-VDD.

**Prywatna escape.** Kody 0x64–0x6D w `CONTROL` (1000:B294) zwracają liniowe adresy: MMIO, słów flag, G+0xDD, bajtu zajętości i struktur urządzeń. Korzystają z niej prawdopodobnie narzędzia Tridenta, nie HAL.

### Czekanie na układ

| Funkcja | Czeka, aż |
| --- | --- |
| 1000:4B9B | cały układ jest bezczynny: 0x2800 & 0xC1FF77FF = 0x80AA02FF |
| 1000:4ADF | (tylko przy G+0x5A bit 6) 0x2120 bit 2 = 1; potem skończy się transfer listy komend (0x2370 bit 8 = 0, tylko przy G+0x62 bit 15); potem jak 4B9B |
| 1000:4CD5 | sprawdza to samo co 4ADF jeden raz i zwraca wynik; używa go `MOVECURSOR` |
| 1000:4C0B | 0x2120 bit 2 = 1; przy ustawianiu trybu i powrocie z DOS-a |

Wszystkie czekają bez limitu czasu, w przeciwieństwie do HAL-a. Na czas odpytywania gaszą bit 0 rejestru GR2A, jeśli był zapalony, i potem go przywracają; po załadowaniu HAL-a bit jest zgaszony na stałe (pewne). Znaczenie bitu nieznane. Hipoteza, że steruje kolejką zapisów, odpada: kolejka działa bez niego (`ENGTEST` q).

Wzorzec bezczynności z 0x2800 jest ostrzejszy niż w HAL-u, który patrzy tylko na bity 0 i 31. Wymaga jedynek w bitach 0–7, 9, 17, 19, 21, 23 i 31 oraz zer w bitach 8, 10, 12–14, 16, 18, 20, 22, 24 i 30. `.drv` sprawdza go przed każdym programowym dostępem do pamięci karty, więc wzorzec obejmuje też silnik 2D (prawdopodobne).

### Ścieżki 2D

**MMIO (domyślna).** Sterownik wpisuje parametry do rejestrów 2D (0x2125–0x215C), a na końcu kod operacji do 0x2124 (pewne). Nie sprawdza przy tym stanu silnika ani miejsca w kolejce, czyli zakłada, że układ przyjmie albo wstrzyma zapis (prawdopodobne). Może w tym pomagać obszar 256 KB (niżej). Wzór 8×8 i dane jednobarwne (glify, bitmapy mono) idą przez okno 0x2180–0x21FF. Sterownik pisze tam najwyżej 32 słowa naraz i kolejną porcję znów od 0x2180, więc okno działa jak port danych (pewne co do zapisu).

**Lista komend 2D (domyślnie wyłączona).** Włącza ją dopiero `2DAGPCmdListOn` = 1, którego INF nie ustawia. Do tego mini-VDD musi przydzielić bufory, G+0x62 bit 15 musi być zapalony, a DirectDraw nie może działać (pewne). Pakiety mają ten sam format co w HAL-u (`0x7F88iiiM` i wartość, NOP-y do 16 B).

Sterownik ma dwa bufory po 4 MB i używa ich na zmianę (pewne):

1. Przed startem nowej listy czeka na koniec poprzedniej (4ADF).
2. Startuje listę zapisami: 0x236C = 0xF0000000, długość do 0x234C, adres do 0x2350, 0 do 0x2354, 0xB0000 do 0x2368. HAL wpisuje do 0x2368 0xA0000 albo 0xA0001.
3. Zamienia bufory.

W locie jest więc najwyżej jedna lista. `DIBTODEVICE` i `STRETCHDIBITS` czekają zaraz po starcie, więc u nich lista nic nie daje.

**Co jest przyspieszone** (prawdopodobne, ze struktury kodu; szczegóły do rozpisania):

| Eksport | Sprzętowo | Do silnika DIB |
| --- | --- | --- |
| `BITBLT` | wypełnienia kolorem i wzorem, kopie w pamięci karty, rozwijanie bitmap mono, ROP-y z tablicy skoków | cel poza pamięcią karty, translacja palety, bit BUSY w urządzeniu, Windows w tle, `GraphicEngineDisable` |
| `EXTTEXTOUT` | glify przez okno danych 0x2180 | pozostałe przypadki |
| `OUTPUT` | style 4, 5, 18, 22, 80 i 81: scanlines, linie, wielokąty, serie scanlines | pozostałe style |
| `DIBTODEVICE`, `STRETCHDIBITS` | część przypadków | reszta |
| `STRETCHBLT`, `DIBBLT`, `BITMAPBITS` | nic | wszystko, po czekaniu na układ |

`.drv` na czas własnego blitu ustawia bit BUSY (0x10) w polu flag urządzenia ekranu i sam odsyła do silnika DIB operacje na urządzeniu z tym bitem. Zgodnie z konwencją silnika DIB ten bit ustawia też DirectDraw, gdy aplikacja trzyma zablokowaną powierzchnię ekranu (prawdopodobne).

### Ustawianie trybu, DOS i rejestry ukryte

- Funkcja ustawiania trybu (1008:3066) programuje m.in.: SR11 = 0x92 (tę samą wartość daje `EnableAGPAdjust` w HAL-u), 0x2126 = 1 albo 3 przy `InternalBusIs128`, CR39, SR7A, SR7C, SR7D, SR7E i CR91 (pewne; znaczenie bitów nieznane).
- Rejestry ukryte: 0x2804 = 0x19980824, klucz w parze 0x2F70/0x2F74 (te same dwie wartości, które HAL wpisuje kolejno do 0x2FFC przed każdym zapisem), 0x2F00 = 0, 0x2F04 = 0x80000800, 0x2F08 = 0x550200. Do 0x2F40–0x2F50 trafiają te same stałe co przy resecie w HAL-u (pewne).
- **Obszar 256 KB.** Sterownik zabiera 256 KB z początku wolnej pamięci karty, wpisuje 0x2F00 = adres/16, 0x2F04 = 0x3FFF (rozmiar/16 − 1), 0x2F08 = 0x882000 i zapala bit 22 rejestru 0x2C04 (pewne). Obszar jest włączony tylko wtedy, gdy nie działa DirectDraw, a wyłącza go `PCICmdListOff` = 1. Przy każdym ustawieniu trybu (1000:4506) `.drv` wycina obszar z początku wolnej pamięci (DGROUP:0x2D55 = G+0x38, potem G+0x38 += 256 KB), a gdy miejsca brak, sam zapala `PCICmdListOff`; sterta DirectDraw zaczyna się za obszarem (na Tecrze obszar 0x180C00, pierwsza powierzchnia 0x1C0C00). Ustawienie trybu przy obiekcie DirectDraw zostawia w 0x2F04/0x2F08 wartości startowe (0x80000800, 0x550200), więc przed włączeniem trzeba je wpisać od nowa (pewne, kod i Tecra). To kolejka zapisów rejestrów (wiersz 0x2F00–0x2F08 w tabeli rejestrów; pewne z `ENGTEST` q).
- INT 10h: przed ustawieniem trybu przez BIOS (AH = 0) `.drv` przygotowuje układ (1000:2194), chyba że Windows jest w tle (pewne).
- INT 2Fh 4001h i 4002h: przejście w tło (pełnoekranowy DOS) zapala G+0x56 bit 0. Powrót ustawia tryb i stan silnika od nowa (pewne).

### Wnioski dla nowego HAL-a

1. Gdy działa DirectDraw, `.drv` przed każdym dostępem do układu czeka na koniec transferu listy i bezczynność silników. Nowy HAL może więc wracać z wywołań z listą w trakcie wykonywania, tak jak oryginał (pewne).
2. `.drv` nie wie o buforach, które HAL wstawił do kolejki, ale jeszcze nie wystartował. Nowy HAL nie może ich startować poza swoimi wywołaniami (np. z timera ani przerwania), bo zbiegnie się to z zapisem rejestrów 2D przez GDI. Runtime DirectX trzyma Win16Mutex w czasie wywołań HAL-a, które dotykają układu, więc wyścigu z GDI nie ma (pewne, pomiar 13.12.2026, `docs/06`).
3. W aplikacjach w oknie każda operacja GDI czeka na całą pracę układu, więc im dłuższa kolejka HAL-a, tym dłużej stoi GDI. W grach pełnoekranowych GDI prawie nie pracuje.
4. Nowy HAL powinien wypełniać G+0x10D tylko dla aktywnego obszaru „dual port” i ustawiać bajt G+0x88 na czas pracy z układem. Od tego bajtu zależy, czy VDD przełączy ekran (np. na DOS) w trakcie zapisu do rejestrów (sekcja o mini-VDD).
5. `2DAGPCmdListOn` nie pomoże grom, bo lista 2D jest wyłączana, gdy działa DirectDraw. Na pulpicie daje najwyżej jedną listę w locie.

## Mini-VDD `tvdd9910.vxd`

Wnioski z pełnej dekompilacji (210 funkcji). VxD jest spłaszczony przez `tools/le2flat.py` i wczytany do Ghidry pod 0xC0000000 skryptem `tools/ghidra/VxdSetup.java`, który zamienia wywołania usług VxD (INT 20h) na nazwane wywołania. Adresy poniżej są liniowe w tym obrazie. Nazwy funkcji mini-VDD pochodzą z numeracji DDK, którą powtarza m.in. otwarty projekt vmdisp9x (MIT); pozycja w tablicy to numer × 4. Zgodność z kodem sprawdziłem na funkcjach zarządzania energią i `GET_NUM_UNITS`.

### Start i tablica funkcji

Przy inicjalizacji mini-VDD (pewne):

- czyta wersję VMM, wynik CPUID(0) i identyfikator układu z SR0B (musi być 0xF3) oraz SR09 (rewizja). Rewizje 0x60–0x67 (i część 0x70–0x77) traktuje jako 0x9910, a Tecra ma 0x63; rewizje 0x80–0x87 jako 0x8820. Tylko te dwa układy mają w mini-VDD ścieżki z czekaniem na rejestr 0x2120;
- dla części starszych rewizji liczy sumę kontrolną fragmentu własnego kodu (cel nieznany);
- pobiera od VDD tablicę mini-VDD (usługa VDD `Get_Mini_Dispatch_Table`) i wpisuje do niej swoje funkcje.

| Nr | Funkcja DDK | Adres | Co robi |
| --- | --- | --- | --- |
| 0 | `REGISTER_DISPLAY_DRIVER` | 0xC0007000 | prywatne API dla `.drv` (niżej) |
| 1 | `GET_VDD_BANK` | 0xC0009000 | nierozpisane |
| 4, 5 | `PRE_HIRES_TO_VGA`, `POST_HIRES_TO_VGA` | 0xC000900A, 0xC0009378 | przejście do pełnoekranowego DOS-a i powrót (niżej) |
| 11, 12 | `ACCESS_VGA_MEMORY_MODE`, `ACCESS_LINEAR_MEMORY_MODE` | 0xC00000DD, 0xC0000145 | zapala i gasi G+0x56 bit 10 |
| 13, 14 | `ENABLE_TRAPS`, `DISABLE_TRAPS` | 0xC0009467, 0xC0009487 | nierozpisane |
| 19 | `VIRTUALIZE_SEQUENCER_OUT` | 0xC00094C9 | tylko dla układu o identyfikatorze 0xF339, nie dla XP |
| 26 | `DISPLAY_DRIVER_DISABLING` | 0xC00077D9 | wyłącza pułapki (woła nr 14) |
| 29 | `POST_CRTC_MODE_CHANGE` | 0xC000754D | nierozpisane |
| 49 | `GET_NUM_UNITS` | 0xC0007587 | zwraca 1, chyba że ustawienie w rejestrze Windows mówi inaczej |
| 52–55 | `SET`/`GET_ADAPTER_POWER_STATE(_CAPS)`, `SET`/`GET_MONITOR_POWER_STATE(_CAPS)` | 0xC000053B, 0xC00003D2, 0xC00003F0, 0xC00003EA | tylko od Windows 98 (VMM ≥ 4.10); stany D0–D3, w Windows Me także hibernacja |
| 57, 58 | `I2C_OPEN`, `I2C_ACCESS` | 0xC0003BF0, 0xC0003DBF | tylko od Windows 98 |

Mini-VDD nie ma funkcji `MAKE_HARDWARE_NOT_BUSY` (nr 15). VDD nie pyta go więc o zajętość silnika przed przełączeniem ekranu i zdaje się na bajt zajętości G+0x88 (niżej).

### Prywatne API dla `.drv`

`.drv` woła VDD z EAX = 0x83, numerem podfunkcji w ECX i argumentem w EDX. VDD przekazuje to wywołanie do funkcji nr 0 (prawdopodobne: tak działa ten mechanizm według DDK, a kodu VDD nie oglądałem). Adresy 16:16 mini-VDD zamienia na liniowe (`Map_Flat`) i zapamiętuje (pewne):

| ECX | Argument od `.drv` | Co robi mini-VDD |
| --- | --- | --- |
| 0 | liczba | zapamiętuje; od niej zależy dodatkowe wywołanie BIOS przy przejściu do VGA |
| 1 | adres G+0x88 | raz przekazuje adres do VDD usługą `Set_Sleep_Flag_Addr` |
| 2, 0x20, 0x21, 3, 0xE | adresy G+0x56, G+0x5A, G+0x5E, G+0x62, G+0x66 | zapamiętuje, potem czyta i zmienia bity (tabela niżej) |
| 0xF, 0x10 | liniowe adresy MMIO (G+0x4C) i framebuffera (G+0x20) | zapamiętuje; przez MMIO czeka na silnik i pisze rejestry VGA (pod tymi samymi offsetami co porty) |
| 8 | – | przydziela w aperturze AGP dwa bufory po 4 MB (usługi VMM `_GARTReserve` i `_GARTCommit`, tylko przy VMM > 4.02) i zwraca ich adresy liniowe i fizyczne |
| 9 | – | tworzy dla tych buforów selektory danych |
| 0xC | – | zwalnia bufory |
| 0xA | przesunięcie w EDX, adres fizyczny framebuffera w ESI | woła usługę urządzenia VxD 0x4A z typem 2 dla pamięci od przesunięcia do końca zmapowanego obszaru. To prawdopodobnie włączenie write-combining dla framebuffera przez MTRR (do sprawdzenia) |
| 0xB | – | gdy bit 0 GR5B = 0, gasi bit 4 GR33 (znaczenie nieznane) |
| 4, 5, 0xF0 | – | ładowanie i zwalnianie `thotkey.vxd` przez VXDLDR (prawdopodobne) |
| każda inna wartość | ECX = rozmiar, EDX = adres fizyczny | mapuje pamięć fizyczną, tworzy selektor LDT maszyny systemowej i zgłasza go VDD (`Register_Extra_Screen_Selector`). Zwraca adres liniowy w EDX, a selektor w EAX. Tak `.drv` dostaje selektory framebuffera, drugiego obszaru pamięci i MMIO (1008:3516, 1008:361C) |

**Bity słów flag `.drv` zmieniane przez mini-VDD** (pewne, chyba że zaznaczono):

| Bit | Kiedy | Kto reaguje |
| --- | --- | --- |
| G+0x56 bit 10 | zapalony od `ACCESS_VGA_MEMORY_MODE` do `ACCESS_LINEAR_MEMORY_MODE`, gdy VDD daje maszynie DOS dostęp do pamięci VGA | HAL: Lock zwraca `DDERR_WASSTILLDRAWING`, a funkcja czytająca 0x2120 ustawia przedtem GR06 = 5 |
| G+0x56 bit 5 | zapalany w stanie D3, gaszony w D0 | `.drv` sprawdza go w `REENABLE` |
| G+0x5E bit 9 | przy każdej zmianie stanu zasilania karty | `.drv` w `REENABLE`, `VALIDATEMODE` i przy przełączaniu wyświetlaczy (szczegóły nierozpisane) |
| G+0x5E bit 17 | przed przejściem do VGA i przy komunikacie `Begin_Message_Mode` (niebieski ekran systemu) | `.drv` przy przełączaniu wyświetlaczy (1008:9134, 1008:9FB2) |
| G+0x5E bit 15 | tylko w Windows 95, po wybudzeniu | nierozpisane |
| G+0x5A bit 16 | czyta go `SET_MONITOR_POWER_STATE` | – |
| G+0x62 bity 2, 3 | czyta je `PRE_HIRES_TO_VGA`; zapalone dokładają wywołania BIOS przy przejściu do VGA (prawdopodobnie zależne od aktywnego wyświetlacza) | – |

Dla porządku: Lock w HAL-u przy G+0x56 bit 0 (Windows w tle) zwraca `DDERR_SURFACELOST`.

### Przejście do pełnoekranowego DOS-a

`PRE_HIRES_TO_VGA` na XP robi kolejno (pewne):

1. zapala G+0x5E bit 17;
2. czeka, aż zapali się bit 2 rejestru 0x2120, najwyżej 65 535 odczytów;
3. gasi bit 1 CR59, wpisuje 0x216C = 0x04000000 i znów czeka na bit 2 rejestru 0x2120;
4. zeruje 300 KB od początku framebuffera;
5. zapamiętuje indeksy rejestrów VGA i woła BIOS.

Mini-VDD nie czeka przy tym na koniec transferu listy komend (0x2370) ani na wzorzec bezczynności 0x2800. Przed przełączeniem w środku pracy chroni więc bajt zajętości, który HAL ustawia na czas swoich wywołań. Listy wysłane wcześniej mogą jednak wciąż się wykonywać (prawdopodobne; do sprawdzenia, czy to problem w praktyce).

### Zarządzanie energią

- **Windows 98** (`SET_ADAPTER_POWER_STATE`): przy D3 zapisuje stan karty przez VBE 4F04h i zapala G+0x56 bit 5. Przy D0 odtwarza stan tą samą funkcją VBE i gasi bit. D1 i D2 zmieniają tylko bity wyjścia obrazu (pewne co do wywołań; znaczenie bitów prawdopodobne).
- **Windows 95** (VMM < 4.10) nie ma tych funkcji. Mini-VDD przechwytuje wtedy `WM_POWERBROADCAST` (`SHELL_HookSystemBroadcast`). Przed uśpieniem czeka na 0x2120 bit 2 i wpisuje 0x216C = 0x04000000. Po wybudzeniu ustawia od nowa 0x2126, 0x2C04 = 0, 0x2804 = 0x19980824, klucz 0x2F70/0x2F74, 0x2F00 = 0, 0x2F04 = 0x80000800, 0x2F08 = 0x550200, 0x2F40–0x2F50 oraz CR3A (0x34 i 0x30, dwa razy). Tecra z Windows 98 tej ścieżki nie używa. To jednak najkrótsza znana lista rejestrów, które trzeba odtworzyć, żeby silnik ruszył po utracie zasilania (prawdopodobne).

### `DeviceIoControl`

| Kod | Działanie |
| --- | --- |
| 0x8002 | bufor list komend HAL-a w AGP (niżej) |
| 0x10000002–0x10000005, 0x10000010, 0x10000020, 0x10000021 | prywatne: m.in. I2C (te same funkcje co nr 57 i 58 tablicy). HAL na uchwycie `TRID9910.vxd` woła tylko 0x8002, więc to kody dla narzędzi Tridenta (prawdopodobne) |
| 0, 0xFFFFFFFF | otwarcie i zamknięcie uchwytu |

**IOCTL 0x8002** (0xC0000CCB, pewne). Bufor wejściowy i wyjściowy to ta sama struktura pięciu dwordów:

| Offset | Pole |
| --- | --- |
| +0x00 | żądana wielkość w MB (wejście) |
| +0x04 | 1, gdy przydzielono mniej niż żądano |
| +0x08 | przydzielona wielkość w MB |
| +0x0C | adres liniowy obszaru |
| +0x10 | adres obszaru w aperturze AGP |

1. Mini-VDD zwalnia obszar z poprzedniego wywołania, jeśli był.
2. Rezerwuje w aperturze MB × 256 stron (`_GARTReserve`). Przy niepowodzeniu zmniejsza żądanie o 1 MB i próbuje dalej, aż się uda albo dojdzie do zera.
3. Zatwierdza (`_GARTCommit`) cały zarezerwowany obszar.

Rodzaj pamięci to 1, gdy CPUID(0) zwraca w EAX 1 (stare procesory), w przeciwnym razie 2. Te wartości to prawdopodobnie flagi niebuforowanej i write-combining pamięci GART, więc na Pentium III-M Tecry obszar byłby write-combining. Przy VMM < 4.03 (Windows 95 bez AGP) VxD nic nie przydziela.

### Wnioski dla nowego sterownika

1. Nowy HAL może zostawić IOCTL 0x8002 bez zmian albo żądać innego rozmiaru. VxD sam zmniejszy przydział, gdy apertura jest za mała (pewne).
2. Mini-VDD nie wie nic o listach komend HAL-a. Przed przejściem do DOS-a czeka tylko na 0x2120 bit 2 i na bajt zajętości. Nowy HAL powinien trzymać bajt G+0x88 w trakcie zapisu do rejestrów, tak jak oryginał. Do sprawdzenia na Tecrze: czy przełączenie na DOS w trakcie pracy listy coś psuje.
3. Lock przy G+0x56 bit 10 i bit 0 musi kończyć się błędem, tak jak w oryginale. Inaczej aplikacja pisałaby do pamięci karty w czasie, gdy VDD przemapował ją dla DOS-a.
4. Write-combining framebuffera ustawia mini-VDD na prośbę `.drv` (podfunkcja 0xA). Nowy HAL nie musi tego robić sam, ale warto sprawdzić na Tecrze, czy MTRR rzeczywiście jest ustawiony (prawdopodobne).

## Gdzie oryginał traci wydajność

Punkty 1–7 to wnioski z kodu, 8–10 z pomiarów. Punkty 1 i 2 sprawdziły pomiary na Tecrze (`DDTEST` i `D3DBENCH` w trybie `measure`, `docs/05`); pozostałe trzeba potwierdzić, zanim nowy sterownik zacznie coś robić inaczej. Kolejność to moja ocena wagi.

| # | Problem | Skutek | Co może zrobić nowy sterownik |
| --- | --- | --- | --- |
| 1 | **Każdy Lock opróżnia cały potok.** Lock zamyka bufor komend i czeka na koniec transferu oraz bezczynność 3D, bez względu na to, którą powierzchnię blokuje aplikacja. Zmierzone na Tecrze (`docs/05`): poza D3D Lock trwa w HAL-u ok. 15 µs nawet przy bezczynnym układzie i zwraca „nie obsłużone” (adres powierzchni wylicza DirectDraw), więc cały ten czas to czekanie (naprawione w N1). Przy D3D w pełnym ekranie Lock tekstury kosztuje 0,2–0,8 ms na klatkę, tak samo dla tekstury nieużywanej; Lock tylnego bufora 1,3 ms. Wcześniejszy pomiar „Lock tekstury 15 ms, równo 60 fps” był błędem testu: trójkąty w tej klatce rysowały się z teksturą 256×256 zmniejszoną do 10×10 px, co daje ok. 16 ms pracy układu (poprawione 13.12.2026). Czekanie na 0x2120 bit 2 w Locku nic nie kosztuje (eksperyment E2, `docs/05`). | W pełnym ekranie D3D: zapis tekstury w trakcie klatki zatrzymuje CPU do końca pracy układu, kilka procent czasu klatki. | Śledzić, które powierzchnie są używane przez wysłane bufory (licznik zakończonych buforów), i czekać tylko na nie; zysk mały, chyba że aplikacja blokuje wiele powierzchni na klatkę. |
| 2 | **Clear opróżnia potok** przed wpisaniem wypełnienia do listy komend i po nim, ale tylko w kontekście, którego cel rysowania nie ma rozmiaru ekranu, czyli w oknie (punkt 8; pewne, kod i pomiar). W pełnym ekranie `DrawPrimitives2` z samym Clear trwa 67 µs. Blt wpisuje blit do listy, ale bez kontekstu D3D albo w oknie zamyka bufor po każdym blicie i przed uruchomieniem kolejnego czeka na bezczynność; po wypełnieniu (a po kopii przy D3D) dokłada dwa blity 1×1 (`docs/06`). Zmierzone: blit 256×256 w pamięci karty czeka w HAL-u na swój koniec (wypełnienie 162 µs, kopia 497 µs w aplikacji, prawie cały ten czas w callbacku Blt). W `D3DBENCH` w oknie Blt na ekran 640×480 trwa 2,2 ms, cały w HAL-u. | Na początku każdej klatki CPU i GPU przestają pracować równolegle. | Wpisywać Clear i Blt do listy komend bez czekania; puste blity zachować, dopóki test nie pokaże, że są zbędne. |
| 3 | **Pobieranie wierzchołków przez układ jest domyślnie wyłączone**, a dla wierzchołków z pamięci aplikacji w ogóle niedostępne. Zmierzone z `VertexBufEnable` = 1 (`docs/05`): w teście vb 11,7 ms zamiast 1 ms, w fill zastój ok. 7 s. Brak przypisania tych czasów do konkretnego pakietu. | CPU kopiuje każdy wierzchołek, wołając funkcję przez wskaźnik dla każdego trójkąta. | Kopiować wierzchołki z pamięci aplikacji do własnego bufora AGP partiami i rysować z niego przez pobieranie (indeksy zamiast danych). |
| 4 | **Czekanie przez aktywne odpytywanie MMIO.** Wszystkie pętle czytają rejestry stanu bez przerwy, z limitem do 5 mln odczytów. | CPU nie robi nic użytecznego w tym czasie, a każdy odczyt przez magistralę trwa długo. | Czekać rzadziej (punkt 1), a gdzie się musi, sprawdzać licznik w pamięci zamiast rejestru, jeśli układ potrafi go zapisać. |
| 5 | **Renderowanie wieloprzebiegowe** wysyła całą geometrię ponownie dla każdego przebiegu. | W ścieżce B oznacza to podwójne kopiowanie wierzchołków. | Przy pobieraniu przez układ drugi przebieg kosztuje tylko indeksy. |
| 6 | **Brak OpenGL ICD w Windows 98.** | Gry OpenGL działają programowo albo wcale. | Osobny etap: własny ICD, np. na bazie Mesy z końcówką dla tego układu. |
| 7 | **GDI czeka na cały układ, gdy działa DirectDraw.** `.drv` domyślnie programuje 2D przez MMIO bez czekania, ale przy istniejącym obiekcie DirectDraw każdą operację GDI i każdy dostęp silnika DIB poprzedza czekanie na koniec listy komend i bezczynność silników, bez limitu czasu. Lista komend 2D jest wtedy wyłączona. | W aplikacjach w oknie GDI stoi, dopóki układ nie skończy pracy 3D. Na pulpicie bez DirectDraw 2D jest lekkie. | Nie wydłużać bez potrzeby kolejki HAL-a w trybie okienkowym; zmierzyć koszt GDI przy działającym D3D. Zmiana zachowania `.drv` wymagałaby własnego `.drv`. |
| 8 | **W oknie Clear i EndScene czekają na cały układ.** ContextCreate (0xB00BEDE0) uznaje kontekst za pełnoekranowy (pole +0x284) tylko, gdy cel rysowania ma rozmiar trybu ekranu. W pozostałych Clear (0xB00F7DE0, przed wypełnieniem i po nim) i EndScene (`D3DRENDERSTATE_SCENECAPTURE` = 0, 0xB00BDCAE) zamykają listę, puszczają wszystkie zaległe i czekają na bezczynność układu; do tego BeginScene i każde `DrawPrimitives2` wymuszają ponowne wysłanie całego stanu (bit 31 pola +0x3C, znaczenie prawdopodobne). Zmierzone (`D3DBENCH`, `docs/05`): w oknie wywołanie z EndScene trwa tyle, ile praca 2000 trójkątów (3,2 ms), a wywołania z samymi trójkątami 13 µs (pewne). | W oknie procesor i układ nigdy nie pracują równolegle: 2000 trójkątów to 8,0 ms na klatkę wobec 4,2 ms w pełnym ekranie. | Nie czekać w `DrawPrimitives2`; synchronizować dopiero przy Blt na ekran, Lock albo operacji GDI (punkt 7). Eksperyment E1 (`docs/06`, pole +0x284 = 1 w oknie): `tris` w oknie 6,7 ms zamiast 7,9 ms, `vb` 6,7 zamiast 9,7 ms, obraz bez zmian (pewne). |
| 9 | ~~Zmiana tekstury kosztuje układ ok. 16 µs.~~ Poprawione 13.12.2026 (`docs/05`, „Diagnoza 3D”): zmiana tekstury kosztuje 1,7–2,2 µs, z czego ok. 0,7 µs to ok. 15 zapisów rejestrów stanu i seria do 0x2D50 (23 ns na słowo listy). Wcześniejsze 16 µs to były trójkąty 10×10 px z całą teksturą 256×256 bez mipmap (ok. 8 µs każdy; z mipmapami 1,4 µs). Oryginał wysyła przy zmianie tylko zmienione grupy rejestrów, bez czekania (pewne). | Sceny z setkami zmian tekstury na klatkę tracą do ok. 1 ms. | Wysyłać tylko rejestry, które naprawdę się zmieniły (dziś cała grupa tekstury); zysk ok. 0,5 µs na zmianę. |
| 10 | **W pełnym ekranie kolejka ma do 4 klatek.** Flip czeka dopiero na wolne miejsce w kolejce; z vsync Lock na końcu testu czeka równo 4 odświeżenia (pewne). | To nie strata przepustowości, ale opóźnienie obrazu względem wejścia do 4 klatek (67 ms przy 60 Hz). | Ograniczyć kolejkę do 2–3 klatek, z możliwością zmiany w rejestrze. |

Co oryginał robi dobrze i warto zachować:

- W ścieżce B wysyła tylko nowe wierzchołki, gdy kolejne trójkąty dzielą krawędź.
- Odrzuca tylne ścianki przed kopiowaniem, więc nie płaci za ich transfer.
- Zmiany stanu zbiera w rejestrach cieniowych i wysyła tylko zmienione grupy.
- Przy liście komend potrafi wstawić przełączenie bufora ekranu do listy (rejestr ukryty 0x2F10 z wartością | 0x28000000), zamiast czekać na CPU.

Punkty 1–4 dotyczą tylko HAL-a Direct3D i DirectDraw. Dobra wiadomość jest taka, że można je naprawiać w nowym HAL-u, zostawiając na początek oryginalny `trid9910.drv` i mini-VDD.

## Co jeszcze do rozpracowania i metoda

**Otwarte pytania**, w kolejności potrzebnej do pierwszej wersji nowego HAL-a:

| Obszar | Gdzie w oryginale | Po co |
| --- | --- | --- |
| ~~Rejestry tekstur i kombinerów 0x2D00–0x2DD8~~ | opisane czarną skrzynką w etapie G1 (`docs/08`) | |
| ~~Bity formatu wierzchołka (ścieżka B)~~ | opisane w G1 (`docs/08`); zostaje układ składowych ścieżki C (pole kontekstu +0x4E8, tablica półbajtów +0x41C…+0x420) | format danych dla układu |
| Bity 21–22 słów `0xFF8…` i kody 0x4600/0x7000/0x3800 | emitery ścieżek B i C | pełny opis komend prymitywów |
| Przełączanie bufora ekranu | funkcja 0xB00B4BCE, rejestr ukryty 0x2F10 | flip bez czekania |
| Sterownik GART `vgartd.vxd`: jak obsługuje `_GARTReserve`/`_GARTCommit` i ile wynosi apertura (IOCTL 0x8002 w `tvdd9910.vxd` jest już opisany) | `vgartd.vxd` | własne bufory komend i wierzchołków |
| Akceleracja 2D w GDI: dokładne przypadki w `BITBLT` (tablica ROP-ów), `DIBTODEVICE`, `STRETCHDIBITS` | `trid9910.drv`, 1028:0110, 1000:5E60, 1000:510A | etap 2: szybsze 2D w Windows |
| Urządzenie VxD 0x4A (podfunkcja 0xA): czy to MTRR i write-combining framebuffera | `tvdd9910.vxd`, test na Tecrze | koszt zapisu do pamięci karty przez CPU |
| ~~Win16Mutex w czasie wywołań HAL-a~~ | rozstrzygnięte pomiarem: trzymany we wszystkich callbackach silnika (`docs/06`) | |
| GR2A bit 0, wzorzec 0x2800, rejestr 0x2804 | doświadczenia na Tecrze | pełny opis synchronizacji (obszar 256 KB rozstrzygnięty: kolejka zapisów, `ENGTEST` q) |
| `ZDualPort`, `TDualPort`, obszar FB+16 MB | inicjalizacja D3D (0xB00BCAD0) | rozkład pamięci przy 16 MB |

**Metoda.**

1. Analiza statyczna w Ghidrze, jak dotąd. Wyniki zapisuję jako opis rejestrów i zachowań, bez kopiowania kodu Tridenta.
2. Doświadczenia na Tecrze. Mały program testowy pod Windows 98 zapisze pakiety do bufora komend i odczyta wynik z framebuffera. Tak potwierdzę znaczenie bitów, których kod nie rozstrzyga.
3. Pomiar przed zmianami: kilka gier z listy wyjątków i test syntetyczny na oryginalnym sterowniku, z przełącznikami z rejestru (np. `VertexBufEnable` = 1), żeby ocenić, który problem z poprzedniej sekcji kosztuje najwięcej.

**Pierwszy etap nowego sterownika.** Nowa biblioteka `trid9910.dll` z tym samym wejściem `DriverInit` i tą samą strukturą G. Oryginały `trid9910.drv`, `tvdd9910.vxd` i `vgartd.vxd` zostają na razie bez zmian. Dzięki temu podmiana jest jednym plikiem, a powrót do oryginału polega na przywróceniu kopii. Kod piszemy od zera na podstawie opisu rejestrów; nagłówki DDI (`ddrawi.h`, `d3dhal.h`) można wziąć z projektu Wine, zamiast z DDK Microsoftu.
