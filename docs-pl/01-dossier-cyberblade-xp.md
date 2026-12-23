# Trident CyberBlade XP – dossier do pisania sterownika

Dec 11, 2026 · @marcin

## Najważniejsze wnioski

W Tecrze 8200 siedzi układ PCI 1023:9910 rev 63 (subsystem 1179:0001) z 16 MB zewnętrznej SDRAM na AGP 4x. To mobilna odmiana rdzenia Blade XP: dwa potoki pikseli, 3D klasy DirectX 6/7 i 2D zgodne z ideą starszych TGUI.

- **Dokumentacji rejestrów XP nie ma publicznie.** Wiedza o 2D pochodzi z kodu XFree86/X.org (Alan Hourihane, 2003) i z linuksowego `tridentfb`. O rejestrach 3D nie ma nic.
- **Pod Linuksem/X11 XP nie ma dziś żadnej akceleracji 2D.** Kod XAA dla XP przestał działać po usunięciu XAA z serwera X 1.13 (2012), a EXA dla XP nigdy nie powstało. To najtańszy i najpewniejszy zysk.
- **`tridentfb` przyspiesza dla XP tylko wypełnianie i kopiowanie.** Tekst w konsoli rysuje CPU, bo brakuje color-expand.
- **3D istnieje wyłącznie w sterownikach Windows Trident/Toshiba (2000–2001).** Sterownik Mesa `trident` nigdy nie działał i usunięto go w Mesa 7.7. Własne 3D oznacza reverse engineering sterownika Windows.
- **Sufitem jest przepustowość pamięci.** Szerokość szyny w Tecrze trzeba sprawdzić: Toshiba pisze o „64-bit”, katalogi o 128 bitach. Realny zysk w 3D da raczej mniej synchronizacji i DMA niż cuda w rasteryzacji.
- **Punkt odniesienia:** 3420 pkt w 3DMark99 na Tecrze 8200, a Half-Life „nie bardzo działał” (pomiar z artykułu na Habr).

Docelowy system: Windows 98. Plan prac jest w osobnej karcie: Plan: Windows 98

## Identyfikacja układu

Twój egzemplarz to `PCI\VEN_1023&DEV_9910&SUBSYS_00011179&REV_63`. Ten sam identyfikator 0x9910 noszą też desktopowe Blade XP, Blade T16 i Blade T64, więc źródła różnie go nazywają.

| PCI ID | pci.ids | Linux `tridentfb` | X.org `trident` | Uwagi |
| --- | --- | --- | --- | --- |
| 1023:9910 | CyberBlade/XP | CyberBladeXPm8 | BLADEXP → „CyberBladeXP”, gdy subsystem vendor ≠ 0x1023 | Twój układ (rev 63) |
| 1023:9930 | CyberBlade/XPm | CyberBladeXPm16 | brak | wariant mobilny, mało danych |
| 1023:9960 | CyberBlade XP2 | brak | brak | potwierdzony w INF Toshiby dla XP2 |
| 1023:8820 | CyberBlade XPAi1 | CyberBladeXPAi1 | CYBERBLADEXPAI1 | wersja zintegrowana, także [VBIOS Satellite A20/A25 z M1672](18-xp2-i-viewport-6077.md) |
| 1023:2100 | CyberBlade XP4m32 | brak | CYBERBLADEXP4 (EXA) | inna generacja (XP4, DX8) |
| 1023:2200 | XGI Volari XP5 | brak | XP5 (EXA) | następca XP4 |

Jak sterownik X.org rozróżnia warianty 0x9910 (`trident_driver.c`):

1. Subsystem vendor ≠ 0x1023 → „CyberBladeXP”, flaga `IsCyber` (u Ciebie vendor 0x1179, Toshiba).
2. Subsystem vendor = 0x1023 i bit 0 SR5D = 0 → „BladeXP”.
3. W przeciwnym razie CR1F i CRC1 rozstrzygają między „BladeT64” a „BladeT16”.

Rozbieżności w nazwach, które warto znać:

- Toshiba pisze po prostu „Trident XP”, a INF Windows „Trident Video Accelerator CyberBlade-XP (Toshiba)”.
- `tridentfb` nazywa 0x9910 „XPm8”, ale `iscyber()` zwraca dla niego 0. Wykrywanie panelu LCD działa więc tylko z parametrem `fp=1`.
- vgamuseum podaje dla CyberBlade XP kod „9900”. Desktopowe Blade XP miały oznaczenie 9980, później zastąpione przez Blade T64 (9970).

Pamięć wykrywa rejestr CR1F (SPR): wartość 0x0C oznacza 16 MB. Kody 0x02/0x06/0x08/0x0A/0x0C są specyficzne dla XP, a 0x0E odsyła do CRC1 (20–32 MB).

## Konfiguracja w Toshiba Tecra 8200

Tecra 8200 (2001) łączy chipset Intel 815EM z osobnym układem Trident na AGP 4x i 16 MB własnej pamięci SDRAM. Zintegrowana grafika 815EM nie jest używana.

| Element | Wartość | Źródło |
| --- | --- | --- |
| CPU | Mobile Pentium III 750/850/900 MHz lub 1 GHz, SpeedStep, FSB 100 MHz | [spec sheet TAIS](https://macdat.net/files/pdf/toshiba/specsheets/tecra_8200.pdf) |
| Chipset | Intel 815EM | spec sheet TAIS |
| Grafika | „Trident XP”, 64-bit graphics accelerator z silnikiem BitBLT | spec sheet TAIS |
| Pamięć wideo | 16 MB zewnętrznej SDRAM | spec sheet TAIS |
| Szyna | AGP 4x, 66 MHz | spec sheet TAIS |
| Panel | 14,1" TFT, XGA (1024×768) lub SXGA+ (1400×1050), do 16M kolorów | spec sheet TAIS |
| Monitor zewnętrzny | do 1024×768@85 Hz w 16M kolorów; 1280×1024@85, 1400×1050@60 i 1600×1200@75 tylko w 64K kolorów | spec sheet TAIS |
| TV-out | NTSC/PAL, gniazdo RCA | spec sheet TAIS |
| DVD | dekodowanie programowe (InterVideo WinDVD) | spec sheet TAIS |
| System fabryczny | Windows 98SE, NT 4.0 lub 2000 | spec sheet TAIS |

Uwagi praktyczne:

- Toshiba podaje „64-bit graphics accelerator”, a katalogi (vgamuseum) przypisują CyberBlade XP szynę 128-bit. Dla wydajności to kluczowa różnica, więc trzeba ją zweryfikować na płycie.
- BIOS-u nie da się otworzyć przy starcie. Skalowanie obrazu na panelu zmienia się narzędziem `TSETUP.EXE` i restartem ([Habr](https://habr.com/en/articles/683438)).
- Skalowanie trybów innych niż natywny jest słabe, z dublowaniem linii. Autor artykułu na Habr zaleca DOS bez skalowania.
- Dla panelu SXGA+ sterownik X.org ma opcję `Display1400`. `tridentfb` rozpoznaje z GR52 tylko panele do 1280×1024.

## Specyfikacja i architektura

Dla osobnego mobilnego XP mamy [broszurę Tridenta z listopada 2001](12-tnl.md) (`cyberbladexp.pdf`, s. 1–2). Dotyczy rodziny układów. Nie podaje rewizji ani konfiguracji konkretnej Tecry. Poniższe wartości katalogowe dla XP pochodzą z tej broszury, o ile nie podano innego źródła.

| Parametr | CyberBlade XP (mobilny) | Blade XP (desktop) | Blade T64 (desktop) |
| --- | --- | --- | --- |
| Proces | 180 nm, 1,8 mln bramek | 0,25 µm ([Tom's Hardware, 2001](https://www.tomshardware.com/reviews/computex-2001-exclusive,335-4.html)) | 0,18 µm, 1,8 mln bramek ([broszura](https://vgamuseum.info/images/doc/trident/bladet64_specs.pdf)) |
| Zegar rdzenia | do 166 MHz, w Tecrze niezmierzony | 166 MHz (Tom's, [iXBT](https://www.ixbt.com/video/0701i-video-bladexp.html)) | 143 MHz (Tom's); broszura: do 166 MHz |
| Szyna pamięci | 64 lub 128 bitów, do 166 MHz | 128-bit | 64-bit, do 166 MHz |
| Pamięć | do 32 MB, w Tecrze 16 MB SDRAM | 16 lub 32 MB SDRAM; iXBT: 32 MB, 6 ns, 166 MHz | do 32 MB SDRAM/SGRAM |
| Potoki / teksturowanie | 2 niezależne potoki 128-bit, do 4 tekstur na takt według producenta | brak danych | 2 niezależne potoki 128-bit |
| Fill rate | 332 Mpix/s, 1328 mln dostępów do tekseli/s | 333 Mpix/s (iXBT) | 332 Mpix/s, 1328 Mtex/s |
| API | interfejs sprzętowy DX7, programowy DX8, OpenGL ICD 1.0/1.2 | brak OpenGL w VI 2001 (Tom's) | sprzętowy interfejs DX7, OpenGL ICD 1.0/1.2 |
| RAMDAC | 270 MHz, `tridentfb` przyjmuje 350 MHz | 300 MHz (Tom's) | 230 MHz |
| T&L | Trident deklaruje adaptacyjny podział z CPU, badane HAL-e 9910 nie wystawiają HW T&L ([docs/12](12-tnl.md)) | brak danych | „adaptacyjny podział T&L z CPU” |
| Wideo | MPEG-2/DVD, konwersja YUV, skalowanie | MC (Tom's) | MC/IDCT, DXVA, YUV planar |

Broszura T64 obiecuje też Z/W 16/24/32-bit, 8-bitowy stencil, filtrowanie trójliniowe i anizotropowe, kompresję tekstur oraz cube mapping. To marketing jednego członka rodziny, nie pomiar CyberBlade XP.

### Gdzie jest sufit sprzętowy

Przy SDRAM SDR o szerokości 64 bitów i zegarze 100 MHz pasmo wynosi 800 MB/s, przy 128 bitach 1,6 GB/s. To szacunek: zegar pamięci w Tecrze jest nieznany, a X.org sugeruje dla tej rodziny wartości 60–132 MHz (CR28).

Odświeżanie panelu zjada część pasma: około 94 MB/s dla 1024×768, 16 bpp, 60 Hz i około 353 MB/s dla 1400×1050, 32 bpp, 60 Hz. Piksel 16-bit z odczytem i zapisem Z kosztuje około 6 bajtów bez tekstur.

W wariancie 64-bit daje to rząd 100–120 Mpix/s, czyli wyraźnie mniej niż katalogowe 332 Mpix/s. Wniosek: tryb 16 bpp, mniejsza rozdzielczość i oszczędne użycie Z dają więcej niż cokolwiek po stronie rasteryzacji.

### Wydajność zmierzona przez innych

- Tecra 8200: 3420 pkt w 3DMark99. To około 3× ATI Rage Mobility M i około 1/3 mniej niż Intel Extreme Graphics z ThinkPada R31 ([Habr](https://habr.com/en/articles/683438)).
- HP Pavilion z CyberBlade XP: niewiele aplikacji widziało układ jako urządzenie 3D, wyjątkiem był Quake III ([forum AnandTech](https://forums.anandtech.com/threads/trident-xp4.873448/)).
- Desktopowy Blade XP: iXBT oczekiwał poziomu Riva TNT2 Pro i odnotował błędy obrazu w 3DMark2001 oraz brak 32-bitowego koloru w Serious Sam.

## Programowanie: apertury, odblokowanie i rejestry rozszerzone

Układ ma dwie apertury PCI i klasyczny plik rejestrów VGA z rozszerzeniami Tridenta, dostępny także przez MMIO. Wszystko poniżej pochodzi z kodu `tridentfb` i X.org, nie z dokumentacji producenta.

- **BAR0:** liniowy framebuffer (X.org maskuje adres `& 0xFFFFFFF0`).
- **BAR1:** MMIO (maska `& 0xFFFFC000`). X.org mapuje dla układów 3D 128 KB (0x20000).
- **Rejestry VGA w MMIO:** pod tymi samymi offsetami co porty I/O (0x3C4, 0x3CE, 0x3D4…), gdy włączone jest MMIO.

Sekwencja odblokowania z `tridentfb` (`enable_mmio`):

1. Odczyt SR0B przełącza sekwencer w „new mode”.
2. SR0E (NewMode1) = 0x80 zdejmuje ochronę zapisu.
3. SR11 (Protection) = 0x92.
4. CR39 (PCIReg) |= 0x01 włącza MMIO; bity 1–2 włączają burst odczytu i zapisu.

Zegar pikseli (VCLK) ustawia PLL o wzorze f = 14,31818 MHz × (N+8) / ((M+2) × 2^K). W układach z „new clock code” SR18 = N (8 bitów), a SR19 = M (6 bitów) | K << 6.

| Rejestr | Nazwa w kodzie | Znaczenie dla XP |
| --- | --- | --- |
| SR09 | RevisionID | rewizja układu |
| SR0B / SR0D / SR0E | OldOrNew / NewMode2 / NewMode1 | tryb rozszerzony, odblokowanie |
| SR11 | Protection | 0x92 = zapis dozwolony |
| SR16 / SR17 | MCLKLow / MCLKHigh | PLL pamięci, ale tylko dla układów bez SGRAM |
| SR18 / SR19 | ClockLow / ClockHigh | PLL zegara pikseli |
| SR5D bit 0 | — | rozróżnienie BladeXP i T16/T64 |
| SR7A, SR7D | — | zerowane przy overlay dla układów od BladeXP |
| CR1F | SPR | rozmiar pamięci (0x0C = 16 MB) |
| CR1E bit 5, CR27 bity 0–2 | CRTCModuleTest, CRTHiOrd | wyższe bity adresu początku obrazu |
| CR21 bit 5 | LinearAddReg | włączenie liniowego framebuffera |
| CR23 bit 7 | New32 | 32 bpp „packed” dla XP (razem z CR38 \| 0x20) |
| CR28 bity 0–2 | — | wybór MCLK dla układów „SGRAM”: 60/78/90/120/66/83/100/132 MHz |
| CR29 bity 4–5 | AddColReg | bity 8–9 pitcha (CR13 to bity 0–7) |
| CR2A bit 6 | InterfaceSel | ustawiany przy każdym trybie |
| CR2F bit 4 | Performance | `tridentfb` ustawia go dla wszystkich oprócz XP |
| CR36 | GraphEngReg | 0x80 włącza silnik graficzny |
| CR37 | I2C | DDC: SDA\_IN bit 0, SCL\_OUT bit 1, SDA\_OUT bit 3, SCL\_IN bit 6 |
| CR38 | PixelBusReg | 0x00 / 0x05 / 0x29 / 0x09 dla 8/16/24/32 bpp |
| CR3A | DRAMControl | bit 4 oraz bit 5 dla układów Cyber |
| CR40–CR50 | Cursor\* | sprzętowy kursor |
| CR56 / CR57 | PreEndControl / PreEndFetch | pobieranie danych do FIFO wyświetlania |
| GR33 bit 4 | FPConfig | panel LCD aktywny |
| GR31 | CyberEnhance | liczba linii panelu |
| GR52 / GR53 | VertStretch / HorStretch | rozciąganie (bit 0), centrowanie (bit 7), rozmiar panelu (GR52 bity 4–5) |
| GR5A / GR5C | BiosNewMode1/2 | tryb BIOS dla układów od BladeXP |
| GR5D | BiosReg | X.org wpisuje 8 dla BladeXP, `tridentfb` 0 – rozbieżność do sprawdzenia |

CR28 to najciekawszy rejestr z punktu widzenia wydajności, bo wybiera zegar pamięci. Kod X.org tylko go czyta. Zmiana na wyższy zegar to podkręcanie: ryzyko niestabilności i grzania w laptopie.

## Silnik 2D

Silnik 2D XP programuje się przez MMIO od 0x2100, w układzie zbliżonym do TGUI 9440/96xx, ale z własnymi dziwactwami. Różni się też od silnika Blade3D/CyberBlade i1 (rejestry 0x2100–0x210C, 0x2144). Kod XP napisał Alan Hourihane (nota copyright z 2003 r.). Strona man XFree86 4.2.1 podawała jeszcze, że seria XP nie jest przyspieszana, bo specyfikacji nie ujawniono.

| Offset | Szer. | Nazwa w kodzie | Użycie dla XP |
| --- | --- | --- | --- |
| 0x2120 | 8 | GER\_STATUS / STATUS | bit 7 = zajęty; zapis 0x00 resetuje silnik po timeoucie |
| 0x2124 | 8 | GER\_COMMAND / OLDCMD | 0x01 = BitBLT; 0x04 (Bresenham) tylko w wyłączonym kodzie |
| 0x2125 | 8 | BLADE\_XP\_GER\_OPERMODE | bpp w bitach 0–1, kod pitcha w bitach 2–3, bit 6 ustawiany przez sterowniki (znaczenie nieznane) |
| 0x2126 | 8 | — | wpisywane 3 przy inicjalizacji, znaczenie nieznane |
| 0x2127 | 8 | GER\_FMIX | ROP3 |
| 0x2128 | 32 | GER\_DRAWFLAG / DRAWFL | flagi operacji, patrz niżej |
| 0x2134 | 32 | — | kolor klucza przezroczystości przy kopiowaniu |
| 0x2138 | 32 | DEST\_XY / OLDDST | **X w górnych 16 bitach, Y w dolnych** (odwrotnie niż TGUI) |
| 0x213C | 32 | SRC\_XY / OLDSRC | jak wyżej |
| 0x2140 | 32 | DIM\_XY / OLDDIM | (szer. << 16) \| wys., **bez „–1”** (TGUI używa w–1, h–1) |
| 0x2150, 0x2154 | 32 | — | prawdopodobnie stride źródła i celu: pitch << (18 + log2 bajtów/piksel) |
| 0x2158 | 32 | — | kolor pierwszoplanowy (fill, wzór) |
| 0x215C | 32 | — | kolor tła wzoru mono |
| 0x2180, 0x2184 | 32 | — | wzór mono 8×8 (2 DWORD-y) |

Flagi DRAWFLAG używane dla XP: 0x4000 (SOLIDFILL), 0x0004 (SCR2SCR), 0x0200 (XNEG), 0x0100 (YNEG), 0x0020 (PATMONO), 0x1000 (przezroczyste tło wzoru), 3 << 16 (przezroczystość według klucza) i 7 << 18 (przy wzorze).

`tridentfb` liczy kod pitcha w 0x2125 z wyrażenia `pitch << (bpp >> 3)` (pitch w pikselach): 512 lub 8192 → 0x00, 1024 → 0x04, 2048 → 0x08, 4096 → 0x0C. Bity 0–1 to 0/1/2/3 dla 8/16/32/24 bpp; dokładna semantyka jest niepewna. Przy włączonej akceleracji X.org dopuszczał dla XP tylko pitch 1024, 2048, 4096 lub 8192 pikseli. Przy panelu 1400×1050 oznacza to pitch 2048 pikseli i spory zapas niewidocznej pamięci.

### Co robią istniejące sterowniki

| Operacja | X.org XAA (`xp_xaa.c`) | `tridentfb` |
| --- | --- | --- |
| Wypełnianie prostokąta | tak | tak |
| Linie poziome i pionowe | tak (jako fill) | nie |
| Kopiowanie ekran→ekran | tak; kod klucza przezroczystości istnieje, ale flaga NO\_TRANSPARENCY go wyłącza | tak |
| Wzór mono 8×8 | tak | nie |
| Linie Bresenhama, przerywane | kod jest, wyłączony („TO DO for the XP”) | nie |
| Color-expand CPU→ekran (tekst) | kod jest, wyłączony („Needs fixing”) | nie |
| Synchronizacja | po **każdej** operacji | przed każdą operacją |

Dwie obserwacje z kodu, które warto sprawdzić na sprzęcie:

- Wyłączony color-expand pisze pod `(CARD32 *)IOBase + 0x2160`. Arytmetyka wskaźników daje bajtowy offset 0x8580, a nie 0x2160. To może być powód „Needs fixing”. Blade3D używa portu danych pod MMIO + 0x10000.
- `tridentfb` zapisuje ROP 32-bitowo pod nieparzysty adres 0x2127 i po komendzie ponownie wpisuje 0x2125. Na x86 działa, ale świadczy o pracy metodą prób.

Na liście xorg w 2005 r. ktoś próbował uruchomić ten kod na XP4. Efektem był brak obrazu, twarde zawieszenie i timeouty blittera ([wątek](https://lists.freedesktop.org/archives/xorg/2005-May/007780.html)). Przy własnym kodzie zaplanuj zdalny dostęp (SSH, port szeregowy) i twardy reset silnika.

## Silnik 3D

O rejestrach 3D CyberBlade XP nie ma żadnych publicznych informacji. Jedyny kod 3D powstał w sterownikach Windows, a open-source’owa próba nigdy nie ruszyła.

### Stan open source

- Alan Hourihane zaczął sterownik DRI „dla niektórych układów Trident”. Część Mesa trafiła do Mesa CVS, a DRM i DDX leżały na gałęzi `trident-0-0-2` w DRI CVS ([wiki DRI](https://wiki.freedesktop.org/dri/Trident/)). Strona nie mówi, który układ był celem.
- Opis commita w Mesa: „Still nowhere close to usable, the DDX isn't DRI-aware and there's no DRM” ([commit](https://gitlab.freedesktop.org/Sterophonick/mesa/-/commit/46a35b2284211e2c068c4c37f8bd3aced240e47a)). Pliki: `trident_context.c`, `trident_state.c`, `trident_vb.c`, `trident_dd.c`, `trident_tris.c`.
- Mesa 7.7 (2009) usunęła sterowniki s3v i trident, „bo nigdy nie działały” ([changelog Debiana](https://github.com/EMGD-Community/mesa/blob/master/debian/changelog)). Kod jest w historii Mesa (≤ 7.6, `src/mesa/drivers/dri/trident`) i warto go przejrzeć jako zalążek. Jego zawartości nie przeanalizowano w tym opracowaniu.

### Najbliższa udokumentowana krewna: CyberBlade i1

Pełną dokumentację 2D, 3D, overlay i MC/IDCT ma CyberBlade i1, zintegrowany w VIA Apollo PLE133 (VT8601A) ([datasheet](https://www.parkytowers.me.uk/thin/wyse/9450xe/vt8601.pdf), [vgamuseum](https://www.vgamuseum.info/index.php/cpu/item/703-via-ple133-vt8601-trident-blade3d)). To generacja Blade3D, więc traktuj ją jako wskazówkę co do struktury, nie mapę rejestrów XP.

| Offset (GEbase = MMIO + 0x2100) | Rejestr (CyberBlade i1) |
| --- | --- |
| 0x00–0x0C | Parameter Source 1/2, Destination 1/2 |
| 0x20 / 0x24 | status silnika / sterowanie |
| 0x30 / 0x3C | atrybut i typ prymitywu (setup engine) |
| 0x40–0xFF | obszar ładowania sekwencyjnego |
| 0x44 / 0x48 / 0x4C / 0x50 | komenda rysowania / ROP / funkcja Z / funkcja tekstury |
| 0x54 / 0x58 | okna obcinania 0 i 1 |
| 0x60–0x78 | kolory, klucz koloru, wzór |
| 0x7C / 0x80 | alfa / funkcja alfa |
| 0xA0 / 0xA8 / 0xAC | sterowanie teksturą / paleta / granice |
| 0xB0–0xBF | jednostka sterowania listą komend |
| 0xB8–0xC4 / 0xC8–0xD4 | stride i baza buforów celu 0–3 / źródła 0–3 |
| 0xD8 | baza bufora Z |
| 0xDC–0xFC | bazy poziomów mipmap 0–8 |
| MMIO + 0x10000–0x1FFFF | port danych |

Cechy silnika i1 z datasheetu: wierzchołki w IEEE float32, mipmapy 0–8, Z wewnętrznie 25.8, osiem funkcji porównania Z. Setup engine wymaga wielokątów monotonicznych w Y i ma limity rozmiaru trójkąta. Istnieją też rejestry bus-mastera i listy komend AGP (I/O 0x2210 oraz 0x2300–0x23B0, m.in. start i rozmiar listy komend pod 0x2340/0x2344).

Fakt, że 2D XP używa układu w stylu TGUI zamiast rejestrów i1, sugeruje, że silnik XP jest przebudowany. Mapę 3D trzeba więc odtworzyć ze sterownika Windows.

### Co sprawdzić w Windows przed reverse engineeringiem

- Capabilities Direct3D obejmują HW T&L, liczbę tekstur na przebieg, formaty tekstur i Z oraz filtrowanie. O rozbieżności między broszurą XP a HAL-em piszemy w [dokumencie 12](12-tnl.md).
- Rozszerzenia i wersję OpenGL z ICD (`glGetString`).

## Wideo: overlay i DVD

Otwarte sterowniki używają tylko nakładki z upakowanym YUV. Sprzętowe MC/IDCT i planarny YUV, obiecywane w broszurach, nie są nigdzie poza Windows wykorzystane.

- **Xv w X.org:** formaty YUY2/UYVY natywnie. YV12/I420 konwertuje CPU (`xf86XVCopyYUV12ToPacked`) przed kopią do pamięci wideo.
- **Flagi dla 0x9910:** `VID_ZOOM_INV`, `VID_OFF_SHIFT_4` i podwójny bufor linii dla szerokich źródeł. Kolor kluczujący idzie do rejestrów sekwencera przez `VIDEOOUT`.
- **Sprzęt według producentów:** Toshiba wymienia konwersję YUV, skalowanie, DirectVideo i DirectMPEG ([podręcznik Satellite Pro 4600](https://music.manualsonline.com/manuals/mfg/toshiba/pro_4600_series.html?p=225)). Broszura T64 dodaje MC/IDCT, DXVA i akcelerację YUV planar.
- **Fabryczne DVD w Tecrze:** dekoder programowy WinDVD, czyli MC/IDCT prawdopodobnie i tak nie było używane.

Potencjalny zysk: overlay YV12 bez konwersji na CPU i odciążenie dekodowania przez MC. Oba wymagają odtworzenia rejestrów z Windows.

## Istniejące sterowniki

Pełne 2D, 3D i wideo ma tylko sterownik Windows Trident/Toshiba z lat 2000–2001. Linux ma szczątkowe 2D w konsoli, a X11 dziś żadnego.

| Sterownik | Platforma | 2D | 3D | Stan |
| --- | --- | --- | --- | --- |
| Toshiba `t820vid8.exe` | Windows 98SE | pełne | Direct3D; Toshiba podaje też OpenGL, ale pakiet nie zawiera OpenGL ICD (sprawdzone w plikach i INF, zob. zakładka „Analiza sterownika Win98”) | wersja i data nieustalone |
| Toshiba `t820vid2.exe` (v5.8125.22 wg [bloga użytkownika](http://blog.kr8.de/wiki-computerlonzo/)) | Windows 2000 | pełne | Direct3D, OpenGL ICD | 2001 |
| Toshiba `t820vidx.exe`, v6.4022-003.22 ICD, 5.11.2001 ([DriverGuide](https://www.driverguide.com/driver/detail.php?driverid=1720585)) | Windows XP | pełne | Direct3D, OpenGL ICD | najnowszy dla Tecry 8200 i Satellite Pro 4600 |
| Trident Blade-XP v5.8146 ICD, v6.4022-021 ICD | Windows 98/2000/XP | pełne | jw. | desktopowe; na laptopie ryzyko z obsługą panelu i TV |
| `tridentfb` | Linux fbdev | fill i copy | brak | w mainline, brak color-expand dla XP |
| `xf86-video-trident`, XAA `xp_xaa.c` | X11 | fill, copy, wzór 8×8 | brak | martwe od X server 1.13 (2012); usunięte ze źródeł 19.05.2024 |
| `xf86-video-trident`, EXA | X11 | brak dla XP (tylko Blade i XP4/XP5) | brak | — |
| Mesa `trident_dri` | Linux DRI | — | nigdy nie działał | usunięty w Mesa 7.7 |

X server 1.13 usunął XAA w 2012 r. ([log commitów](https://cgit.freedesktop.org/~aplattner/xserver/log/hw/xfree86/xaa?showmsg=1)). Na współczesnym X11 XP działa więc na shadowfb i całe 2D liczy CPU.

### Pliki sterownika Windows (cele reverse engineeringu)

Role plików wynikają z nazw i typów; żadne źródło ich nie opisuje.

| System | Plik | Prawdopodobna rola |
| --- | --- | --- |
| Windows 98 | `trid9910.drv` | 16-bitowy sterownik ekranu |
| Windows 98 | `trid9910.dll` | 32-bitowy HAL DirectDraw/Direct3D |
| Windows 98 | `tvdd9910.vxd` | mini-VDD |
| Windows 98 | `tguimm.vxd`, `thotkey.vxd` | multimedia/overlay, klawisze funkcyjne |
| Windows 2000/XP | `tridxpm.sys` | miniport |
| Windows 2000/XP | `tridxp.dll` | sterownik ekranu z DirectDraw/Direct3D |
| oba | `tridicdf.dll` | OpenGL ICD |

Źródła list plików: [pakiet Win9x](https://www.driverguide.com/driver/detail.php?driverid=117477) i [pakiet Blade-XP v5.8146](https://www.driverguide.com/driver/detail.php?driverid=248085). Paczki z serwisów ze sterownikami weryfikuj przed użyciem: to kopie, nie dystrybucja Toshiby.

## Gdzie szukać wydajności: plan prac

Największy zysk przy najmniejszym ryzyku daje 2D pod Linuksem, bo tam punkt wyjścia to zero akceleracji. 3D to projekt reverse engineeringu na miesiące, a pod Windows realny zapas jest najmniejszy.

1. **Pomiar bazowy, zanim cokolwiek napiszesz.**
   - Zrzut rejestrów: SR09, SR5D, CR1F, CR28, GR33, GR52 oraz BAR-y z `lspci -vvv`.
   - Benchmarki: `x11perf -copywinwin500 -rect500` pod X; 3DMark99/2000 i timedemo Quake III pod Windows.
   - Szerokość szyny pamięci: policz kości SDRAM na płycie albo zmierz przepustowość zapisu do framebuffera.
2. **EXA dla XP w `xf86-video-trident`/XLibre.** Przenieś `Solid` i `Copy` z `xp_xaa.c` 1.4.0 i z `tridentfb`. Synchronizuj w `WaitMarker`, a nie po każdej operacji. Pilnuj pitcha z listy X.org (1024/2048/4096/8192 pikseli) i odwróconej kolejności X/Y. Wzór 8×8 to dodatek na później.
3. **Color-expand dla tekstu.** Sprawdź, czy XP ma port danych pod MMIO + 0x10000 jak Blade3D, czy pod 0x2160. Potem dodaj `image_blit` do `tridentfb` i `UploadToScreen` do EXA.
4. **Kolejka komend i DMA.** Sprawdź, czy XP ma odpowiedniki rejestrów listy komend z i1 (I/O 0x2300–0x23B0). Działające DMA przez AGP 815EM obniży koszt CPU wszystkich operacji. *Stan 12.12.2026:* są oba mechanizmy z i1. Listy komend przez bus master leżą od 0x2300, a kolejka zapisów w pamięci karty pod 0x2F00–0x2F08 z włącznikiem 0x2C04 bit 22; pod Win98 kolejka działa i skraca blit w HAL-u do ok. 1 µs (`docs/03`, `docs/05`).
5. **Reverse engineering 3D.**
   - Analiza statyczna `trid9910.dll` i `tridxp.dll` w Ghidrze: szukaj zapisów pod MMIO + 0x21xx i powiązań z wywołaniami DDI Direct3D.
   - Analiza dynamiczna pod Windows 98: pułapka na stronach MMIO (jak `mmiotrace` w Linuksie) albo przechwytywanie buforów komend przez DLL-proxy HAL-a.
   - Małe programy testowe (jeden trójkąt, jedna tekstura, jeden tryb Z), żeby przypisać bity do funkcji.
   - Docelowo DRM/KMS plus prosty sterownik Mesa (OpenGL 1.x) albo własne, proste API 3D dla DOS.
6. **Windows bez pisania sterownika.** Najnowszy sterownik Toshiby dla danego systemu, sterownik AGP Intela dla 815EM, gry w 16 bpp i 640×480 lub 800×600 bez skalowania. Zysk mały, ale natychmiastowy.

### Ryzyka

- Brak dokumentacji: każdy bit trzeba potwierdzać eksperymentem, a błędy kończą się zawieszeniem silnika lub całego laptopa.
- Panel, TV-out i tryby BIOS zależą od ustawień Toshiby (GR5A/GR5C/GR5D, `TSETUP.EXE`). Przy programowaniu trybów łatwo stracić obraz na LCD.
- Podkręcanie pamięci przez CR28 jest kuszące, ale w laptopie z 2001 r. grozi niestabilnością i przegrzaniem.

## Otwarte pytania

Te odpowiedzi zmieniają plan, a większość da się zmierzyć na Twoim egzemplarzu w godzinę.

- [ ] Docelowy system: wybrany Windows 98 (11.12.2026), plan w karcie „Plan: Windows 98”.
- [x] Szerokość szyny pamięci: 64 bity, bez drugiego portu ([40](40-potoki-i-szyna.md)).
- [x] Zegar pamięci i zegar rdzenia: oba 133 MHz ([40](40-potoki-i-szyna.md)).
- [ ] Panel XGA czy SXGA+ (GR52 bity 4–5, naklejka na matrycy)?
- [x] Capabilities Direct3D, w tym test T&L przez `TNLCAPS` ([docs/12](12-tnl.md)) i formaty ([docs/03](03-analiza-sterownika-win98.md)).
- [x] Czy XP ma kolejkę komend lub DMA (odpowiedniki I/O 0x2300–0x23B0 z i1)? Tak: listy komend przez bus master od 0x2300 jak w i1, a kolejka zapisów w pamięci karty z i1 (0x23B0/0x23B4) w XP siedzi pod 0x2F00–0x2F08 z bitem 22 rejestru 0x2C04 (`docs/03`, `docs/05`, 12.12.2026).
- [ ] Znaczenie 0x2125 bit 6, 0x2126 oraz 0x2150/0x2154.
- [ ] Gdzie jest port danych dla color-expand: 0x2160, 0x8580 czy 0x10000?
- [x] Porównać wersję VBIOS w RAM Tecry (C000:0000) z [obrazem z aktualizacji systemowej 1.60](17-tnl-sterownik-i-vbios.md). Tecra ma VBIOS 1.60; 1.70 różni się tylko biegunowością synchronizacji w jednym trybie CRT, bez wpływu na wydajność (20.12.2026).

## Źródła

Kod źródłowy (przeczytany, stan z grudnia 2026):

- Linux: [drivers/video/fbdev/tridentfb.c](https://github.com/torvalds/linux/blob/master/drivers/video/fbdev/tridentfb.c) i [include/video/trident.h](https://github.com/torvalds/linux/blob/master/include/video/trident.h)
- X.org: [xf86-video-trident](https://gitlab.freedesktop.org/xorg/driver/xf86-video-trident), czytany z mirrora [XLibre](https://github.com/X11Libre/xf86-video-trident): `trident_driver.c`, `trident_regs.h`, `trident_pll.c`, `trident_dac.c`, `trident_video.c`
- Usunięty kod XAA dla XP: [xp\_xaa.c w wydaniu 1.4.0](https://github.com/X11Libre/xf86-video-trident/blob/xf86-video-trident-1.4.0/src/xp_xaa.c) (commit usuwający: 4e39222, 19.05.2024)
- Identyfikatory PCI: [pci.ids](https://github.com/pciutils/pciids/blob/master/pci.ids)

Dokumenty producentów:

- [Toshiba Tecra 8200 – spec sheet TAIS, rev. 2, 07/2001](https://macdat.net/files/pdf/toshiba/specsheets/tecra_8200.pdf)
- [Trident Blade T64 – product brief, 11/2001](https://vgamuseum.info/images/doc/trident/bladet64_specs.pdf)
- [VIA Apollo PLE133 VT8601A – datasheet (CyberBlade i1)](https://www.parkytowers.me.uk/thin/wyse/9450xe/vt8601.pdf)
- [Toshiba Satellite Pro 4600 – specyfikacja grafiki z podręcznika](https://music.manualsonline.com/manuals/mfg/toshiba/pro_4600_series.html?p=225)

Identyfikacja egzemplarza i sterowniki:

- [ubuntuusers.de – lspci Tecry 8200 (rev 63)](https://forum.ubuntuusers.de/topic/xorg-conf-datei-fehlt/)
- [DriverIdentifier – skan Tecry 8200 (SUBSYS\_00011179&REV\_63)](https://www.driveridentifier.com/scan/toshiba-tecra-8200-driver/desktop/3DFF1FB747E94A0BA41B754F3A4AFA63)
- [DriverGuide – t820vidx.exe, v6.4022-003.22 ICD](https://www.driverguide.com/driver/detail.php?driverid=1720585)
- [DriverGuide – pakiet Win9x (TRID22.INF)](https://www.driverguide.com/driver/detail.php?driverid=117477)
- [DriverGuide – Blade-XP v5.8146 ICD](https://www.driverguide.com/driver/detail.php?driverid=248085)
- [blog.kr8.de – konfiguracja Tecry 8200](http://blog.kr8.de/wiki-computerlonzo/)
- [linupedia.org – xorg.conf dla Tecry 8200](https://linupedia.org/opensuse/Xorg_conf_Toshiba_Tecra_8200_mit_Trident_CyberBlade/XP_Onboardgrafikchip_unter_openSUSE_10_2)

Historia oprogramowania:

- [Strona man XFree86 4.2.1 – „XP series are NOT hardware accelerated”](https://man.netbsd.org/NetBSD-1.6.1/trident.4)
- [xserver: usunięcie XAA, 10.07.2012](https://cgit.freedesktop.org/~aplattner/xserver/log/hw/xfree86/xaa?showmsg=1)
- [Lista xorg, maj 2005: próby akceleracji XP4](https://lists.freedesktop.org/archives/xorg/2005-May/007780.html)
- [Wiki DRI: Trident](https://wiki.freedesktop.org/dri/Trident/)
- [Mesa: commit sterownika trident](https://gitlab.freedesktop.org/Sterophonick/mesa/-/commit/46a35b2284211e2c068c4c37f8bd3aced240e47a)
- [Debian: changelog Mesa 7.7 (usunięcie trident)](https://github.com/EMGD-Community/mesa/blob/master/debian/changelog)

Recenzje i pomiary:

- [Habr – Toshiba Tecra 8200 (3DMark99, DOS, TSETUP)](https://habr.com/en/articles/683438)
- [vgamuseum – CyberBlade XP](https://www.vgamuseum.info/index.php/cpu/item/977-trident-cyberblade-xp)
- [Tom's Hardware – Computex 2001: Blade XP](https://www.tomshardware.com/reviews/computex-2001-exclusive,335-4.html)
- [iXBT – Trident Blade XP 32MB, 07/2001](https://www.ixbt.com/video/0701i-video-bladexp.html)
- [VOGONS – dyskusja o T&L](https://www.vogons.org/viewtopic.php?p=850383)
- [Forum AnandTech – CyberBlade XP w HP Pavilion](https://forums.anandtech.com/threads/trident-xp4.873448/)
