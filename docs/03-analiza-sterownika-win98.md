# Analiza oficjalnego sterownika Windows 98

Dec 11, 2026 · @marcin

## Pakiet i moduły

Instalator `t820vid8.exe` (2 275 256 B, SHA-256 `5fccacbe…3bda3c`) to samorozpakowujące się archiwum WinZip z plikami skompresowanymi formatem SZDD. INF `TRID22.INF` instaluje sterownik Trident w wersji 6.50.6046-003.22 z 30.01.2001 dla `PCI\VEN_1023&DEV_9910&SUBSYS_00011179`.

**Pakiet nie zawiera OpenGL ICD.** INF nie kopiuje żadnej biblioteki ICD ani nie rejestruje klucza `OpenGLDrivers`, a w plikach sterownika nie ma śladu OpenGL. W Windows 98 z tym sterownikiem OpenGL działa więc wyłącznie programowo (implementacja Microsoftu). Pakiety dla Windows 2000/XP mają `tridicdf.dll`, ten nie.

| Plik | Format, rozmiar | Rola |
| --- | --- | --- |
| `trid9910.drv` | NE 16-bit, 170 368 B | ministerownik ekranu na silniku DIB („DIB Engine based Trident driver”); eksporty GDI (`BITBLT`, `OUTPUT`, `EXTTEXTOUT`, `STRETCHBLT`, `DIBBLT`…), przyspieszenie 2D przez rejestry 0x2124–0x2184 |
| `trid9910.dll` | PE 32-bit, 415 232 B (MSVC) | HAL DirectDraw i Direct3D (model DX7), dekoder MC/IDCT dla DVD; jedyny eksport `DriverInit` |
| `tvdd9910.vxd` | LE, 42 377 B | mini-VDD; obsługuje `DeviceIoControl` („MiniVDD\_W32\_AGPAlloc”) dla buforów AGP |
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

| Pole G | Znaczenie |
| --- | --- |
| +0x06 | rodzaj wyświetlacza (1 lub 2 zmienia konfigurację D3D) |
| +0x16 | indeks urządzenia; dane urządzeń to tablica po 0x460 B pod adresem z +0x7A |
| +0x20 | liniowy adres framebuffera (adresy powierzchni liczone jako offset od niego) |
| +0x4C | liniowy adres MMIO (BAR1); wszystkie rejestry 0x2xxx są względem niego |
| +0x56, +0x5A, +0x5E, +0x62, +0x66 | flagi konfiguracji, m.in. AGP, listy komend, tryb resetu |
| +0x72 | wskaźnik 16:16 do danych DirectDraw (P): `DDHALINFO` (0x1CC B na urządzenie) i tabele callbacków |
| +0xD9 | callback runtime’u `D3dParseUnknownCommand` |
| +0xDD…+0x10D | opis buforów listy komend dla sterownika 16-bitowego |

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

Przy starcie HAL otwiera `\\.\TRID9910.vxd` i wywołuje `DeviceIoControl(0x8002)` ze strukturą 0x14 B. Mini-VDD przydziela w pamięci AGP pierścień buforów listy komend: domyślnie 5 po 3 MB albo 4 po 2 MB, zależnie od flagi w P+0x543 lub rozmiaru zwróconego przez VxD. Sterta tekstur AGP to (RAM − bufory − 12 MB)/2, najwyżej 20 MB, o ile nie nadpisze jej wartość z rejestru (`AGPTextureSize`).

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
| Stencil, Z, W | stencil 8-bit, bufor W, mgła W, Z bias, LOD bias, antyaliasing niezależny od kolejności | `dwRasterCaps` = 0x1673BF |
| Filtrowanie | punkt, liniowe, mipmapy trójliniowe, anizotropowe | `dwTextureFilterCaps` = 0x1F03073F |
| Głębia renderowania i Z | 16 i 32 bit | `dwDeviceRenderBitDepth` = `dwDeviceZBufferBitDepth` = 0x500 |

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
| 0x2120 | stan silnika; bit 2 = zajęty (czekanie przed zapisem bufora komend) |
| 0x2124 | słowo komendy: bajt 0 = operacja (1 = BLT), bajt 1 = kod formatu pikseli, bajt 2 = flagi, bajt 3 = ROP; zapis uruchamia operację |
| 0x2128 | flagi rysowania (kierunek, klucz koloru źródła/celu; wartości 3, 4, 7 oraz bity 0x1000 i 0x10000) |
| 0x2130, 0x2134 | klucze koloru (dolna i górna granica?) |
| 0x2138 | współrzędne celu X<<16 \| Y |
| 0x213C | współrzędne źródła X<<16 \| Y |
| 0x2140 | rozmiar: szerokość<<16 \| wysokość (bez odejmowania 1) |
| 0x2150 | powierzchnia celu: bity 0–20 = offset/16, bity 22–31 = pitch/16 |
| 0x2154 | powierzchnia źródła, kodowanie jak 0x2150 |
| 0x2158, 0x215C | kolor pierwszego planu i tła |

**Listy komend (bus master)**

| Rejestr | Zawartość |
| --- | --- |
| 0x234C | długość: ((bajty/8) − 1) << 13 |
| 0x2350 | adres fizyczny bufora |
| 0x2354 | zerowany przed startem |
| 0x2368 | start: 0xA0000 (pamięć lokalna/PCI) albo 0xA0001 (AGP) |
| 0x236C | 0x10000000 przed startem (reset licznika?) |
| 0x2370 | stan; bit 8 = transfer w toku |

Układ rejestrów od 0x2300 zgadza się z opisem bus mastera w karcie katalogowej CyberBlade i1 (VT8601A).

**Silnik 3D: sterowanie i wierzchołki**

| Rejestr | Zawartość |
| --- | --- |
| 0x2800 | stan 3D; bit 0 = bezczynny, bit 31 = gotowy po resecie |
| 0x2818 | format wierzchołka (bit 0x1000 = specular, 0x4000 = perspektywa, 0x8000 = Z) |
| 0x281C | komenda prymitywu; wzór 0x1FFF00 w bitach 8–20 oznacza zawieszenie |
| 0x2820–0x2864 | port danych wierzchołków (do 18 słów) |

**Silnik 3D: stan renderowania (zapisywany z rejestrów cieniowych)**

| Rejestr | Zawartość |
| --- | --- |
| 0x2C00 | bit 8 = stencil, bit 12 = Z bias |
| 0x2C04 | włączniki: bit 0 dithering, 1 alpha blend, 2 mgła, 3 specular, 5 klucz koloru, 8 perspektywa, 11 wzór linii, 12 stipple, 15 alpha test, 19 zapis Z, 20 test Z, 27 culling? |
| 0x2C08–0x2C14 | tryb mgły, kolor mgły, początek i koniec mgły |
| 0x2C1C, 0x2C20 | Z bias |
| 0x2C24, 0x2C28 | bufor Z: adres i pitch |
| 0x2C30 | funkcje mieszania (?) |
| 0x2C34 | bity 16–23 = wartość odniesienia alfa, bity 29–31 = funkcja testu alfa |
| 0x2C50, 0x2C54 | cel renderowania: adres, pitch; bity 24–27 rejestru 0x2C54 = ROP2 |
| 0x2C60–0x2C70 | stencil: maska zapisu, maska, wartość odniesienia, operacje i funkcja (bity 25–27) |
| 0x2C80, 0x2C84 | rozmiar celu i prostokąt obcinania |
| 0x2C8C | wzór linii |
| 0x2C94 | maska zapisu kolorów (plane mask) |
| 0x2CBC, 0x2CC0 | wybór tablicy (0x20000 = tablica mgły) i port danych tablicy, 64 słowa |
| 0x2D00–0x2DD8 | jednostki teksturujące i kombinery: do odczytania (funkcja 0xB00C0CC0) |
| 0x2D28 | kolor ramki tekstury |

**Rejestry ukryte**

| Rejestr | Zawartość |
| --- | --- |
| 0x2FFC | klucz odblokowania; przed każdym zapisem do 0x2F40–0x2F50 HAL wpisuje kolejno 0x46455858 i 0x41584998 |
| 0x2F40–0x2F50 | parametry silnika 3D przywracane po resecie (stałe wartości) |

Pełne pary „offset rejestru cieniowego → rejestr” są w skrypcie `re/tools/regmap.py` w przestrzeni roboczej. Nie publikuję tu kodu ani listingów Tridenta, tylko wnioski o rejestrach sprzętu.

## Format pakietów listy komend

Lista komend to ciąg słów 32-bitowych w buforze AGP (albo w pamięci lokalnej). Układ czyta go sam jako bus master. Rozpoznałem trzy rodzaje słów sterujących.

| Słowo | Znaczenie | Pewność |
| --- | --- | --- |
| `0x7F88 iii M` | zapis rejestru: `iii` = (rejestr − 0x2000)/4, `M` = maska bajtów (0xF = całe słowo); następne słowo to wartość | wysoka |
| `0xFF80 0000` | NOP, wypełnienie do 16 bajtów na końcu bufora | wysoka |
| `0xFF80 0000 \| x` | słowo formatu wierzchołka albo komendy prymitywu, po którym idą dane wierzchołków | wysoka |
| bity 21–22 w słowach `0xFF8…` | warianty, np. `0xFFC3CC20`, `0xFFE08001`; znaczenie nieznane | niska |
| `0x7FD0 …` do `0x7FD5 …` | pobieranie wierzchołków przez układ: nagłówek z formatem, dwie połówki adresu bufora wierzchołków, dwa słowa opisu układu składowych (po 4 bity na składową), parametr dodatkowy | średnia |
| `0x7FD04210` | terminator pakietu pobierania wierzchołków | średnia |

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

Czytelny opis tej procedury pozwoli nowemu sterownikowi odzyskać układ po zawieszeniu bez restartu Windows.

**Obejście w Blt.** Gdy istnieje kontekst Direct3D, po każdym blicie 2D HAL wykonuje dwa dodatkowe blity 1×1 piksela. To typowy sposób na błąd sprzętu, gdy silniki 2D i 3D dzielą potok. Zanim nowy sterownik z tego zrezygnuje, trzeba sprawdzić na Tecrze, czy bez nich pojawiają się błędy obrazu.

**Blt opróżnia potok.** Blt najpierw zamyka bieżący bufor listy komend i czeka na koniec transferu. Dopiero potem programuje silnik 2D przez MMIO. Każdy blit w grze Direct3D (np. czyszczenie albo kopia na ekran) zatrzymuje więc równoległą pracę CPU i GPU.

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

**Sterownik 2D (`trid9910.drv`)**, wartości w kluczu sterownika: `AGPCmdListOff`, `2DAGPCmdListOn`, `AGPTextureOff`, `AGPTextureOnly`, `ForceAGP1X`, `ForceDVDAGP1X`, `AGPFlagEffect`, `InternalBusIs128`, `EnableDualPort`, `EnableMemPatch`, `EnableS2MPatch`, `CubemapTexture`, `GraphicEngineDisable`, `EnableAGPDrvDefault` oraz grupa ustawień obrotu ekranu i TV.

Dwie wartości są szczególnie ciekawe. `2DAGPCmdListOn` sugeruje, że domyślnie 2D nie korzysta z listy komend. `GraphicEngineDisable` pozwala wyłączyć akcelerację 2D i zmierzyć sam silnik DIB.

**Wyjątki dla gier.** HAL rozpoznaje aplikacje po klasie okna, tytule albo nazwie pliku i wtedy zmienia zachowanie, najczęściej liczbę zgłaszanych formatów tekstur lub ustawienia viewportu:

- NHL 2000, Deus Ex (klasa okna silnika Unreal), Metal Gear Solid PC, gra The Creative Assembly;
- Need for Speed High Stakes i NFS3, gry z powłoki okien Looking Glass (prawdopodobnie silnik Dark: Thief, System Shock 2), Battlezone 2;
- Baseball 2000, Triple Play 2001, FIFA 2000, gry na silniku LithTech;
- pliki `TW2001.EXE`, `GAME.RUN`, `GAME2.RUN`;
- benchmarki: BenD3DIM, ZDBench32Frame, „DirectDraw Test Application”, przykłady z SDK (klasa „Example”).

HAL czyta też plik `\BladeXP.dat` z katalogu systemowego. To baza profili gier w formacie INI, opisana w tabeli powyżej; sterownik jej nie instaluje.

Ta lista to najpewniej lista gier, w których sterownik miał znane błędy. Warto z niej zrobić zestaw testów zgodności nowego sterownika.

## Gdzie oryginał traci wydajność

To wnioski z kodu, nie z pomiarów. Każdy punkt trzeba potwierdzić na Tecrze, zanim nowy sterownik zacznie coś robić inaczej. Kolejność to moja ocena wagi.

| # | Problem | Skutek | Co może zrobić nowy sterownik |
| --- | --- | --- | --- |
| 1 | **Każdy Lock opróżnia cały potok.** Lock zamyka bufor komend i czeka na koniec transferu oraz bezczynność 3D, bez względu na to, którą powierzchnię blokuje aplikacja. | Zapis tekstury, bufora wierzchołków czy ekranu w trakcie klatki zatrzymuje CPU do końca pracy GPU. | Śledzić, które powierzchnie są używane przez wysłane bufory (licznik zakończonych buforów), i czekać tylko na nie. |
| 2 | **Clear opróżnia potok** przed wpisaniem wypełnienia do listy komend. Blt opróżnia go zawsze i przy aktywnym D3D dokłada dwa puste blity 1×1. | Na początku każdej klatki CPU i GPU przestają pracować równolegle. | Wpisywać Clear i Blt do listy komend bez czekania; puste blity zachować, dopóki test nie pokaże, że są zbędne. |
| 3 | **Pobieranie wierzchołków przez układ jest domyślnie wyłączone**, a dla wierzchołków z pamięci aplikacji w ogóle niedostępne. | CPU kopiuje każdy wierzchołek, wołając funkcję przez wskaźnik dla każdego trójkąta. | Kopiować wierzchołki z pamięci aplikacji do własnego bufora AGP partiami i rysować z niego przez pobieranie (indeksy zamiast danych). |
| 4 | **Czekanie przez aktywne odpytywanie MMIO.** Wszystkie pętle czytają rejestry stanu bez przerwy, z limitem do 5 mln odczytów. | CPU nie robi nic użytecznego w tym czasie, a każdy odczyt przez magistralę trwa długo. | Czekać rzadziej (punkt 1), a gdzie się musi, sprawdzać licznik w pamięci zamiast rejestru, jeśli układ potrafi go zapisać. |
| 5 | **Renderowanie wieloprzebiegowe** wysyła całą geometrię ponownie dla każdego przebiegu. | W ścieżce B oznacza to podwójne kopiowanie wierzchołków. | Przy pobieraniu przez układ drugi przebieg kosztuje tylko indeksy. |
| 6 | **Brak OpenGL ICD w Windows 98.** | Gry OpenGL działają programowo albo wcale. | Osobny etap: własny ICD, np. na bazie Mesy z końcówką dla tego układu. |
| 7 | **2D w `trid9910.drv` jeszcze nieprzebadane.** Istnienie przełącznika `2DAGPCmdListOn` sugeruje, że domyślnie 2D programuje silnik bezpośrednio przez MMIO. | Nieznany. | Najpierw pomiar i analiza segmentów kodu 2D. |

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
| Rejestry tekstur i kombinerów 0x2D00–0x2DD8 | funkcja 0xB00C0CC0 i obsługa texture stage states (0xB00C5A30) | bez nich nie ma teksturowania |
| Bity formatu wierzchołka i układ składowych | pole kontekstu +0x4E8, tablica półbajtów +0x41C…+0x420, funkcje zapisu wierzchołków z tablicy 0xB010E3BC | format danych dla układu |
| Bity 21–22 słów `0xFF8…` i kody 0x4600/0x7000/0x3800 | emitery ścieżek B i C | pełny opis komend prymitywów |
| Przełączanie bufora ekranu | funkcja 0xB00B4BCE, rejestr ukryty 0x2F10 | flip bez czekania |
| Struktura IOCTL 0x8002 i przydział AGP | `tvdd9910.vxd`, `vgartd.vxd` | własne bufory komend i wierzchołków |
| Akceleracja 2D w GDI | segmenty kodu `trid9910.drv` (Ghidra rozkłada je dotąd częściowo) | etap 2: szybsze 2D w Windows |
| `ZDualPort`, `TDualPort`, obszar FB+16 MB | inicjalizacja D3D (0xB00BCAD0) | rozkład pamięci przy 16 MB |

**Metoda.**

1. Analiza statyczna w Ghidrze, jak dotąd. Wyniki zapisuję jako opis rejestrów i zachowań, bez kopiowania kodu Tridenta.
2. Doświadczenia na Tecrze. Mały program testowy pod Windows 98 zapisze pakiety do bufora komend i odczyta wynik z framebuffera. Tak potwierdzę znaczenie bitów, których kod nie rozstrzyga.
3. Pomiar przed zmianami: kilka gier z listy wyjątków i test syntetyczny na oryginalnym sterowniku, z przełącznikami z rejestru (np. `VertexBufEnable` = 1), żeby ocenić, który problem z poprzedniej sekcji kosztuje najwięcej.

**Pierwszy etap nowego sterownika.** Nowa biblioteka `trid9910.dll` z tym samym wejściem `DriverInit` i tą samą strukturą G. Oryginały `trid9910.drv`, `tvdd9910.vxd` i `vgartd.vxd` zostają na razie bez zmian. Dzięki temu podmiana jest jednym plikiem, a powrót do oryginału polega na przywróceniu kopii. Kod piszemy od zera na podstawie opisu rejestrów; nagłówki DDI (`ddrawi.h`, `d3dhal.h`) można wziąć z projektu Wine, zamiast z DDK Microsoftu.
