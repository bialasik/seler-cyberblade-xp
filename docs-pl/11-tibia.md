# Tibia 7.72 na Tecrze (13.12.2026)

Klient z `C:\Program Files\Tibia` ma w `Tibia.cfg` ustawienie `Engine = 1` dla
OpenGL. Poprzednio było `Engine = 0`. Zmianę pliku należy robić przy zamkniętej grze.

## Dlaczego klient odrzucał OpenGL

W logu ICD widać udane utworzenie kontekstu okna, potem
`DrvGetProcAddress(wglGetExtensionsStringARB) = 00000000`. Klient sprawdza
`WGL_ARB_pbuffer` i `WGL_ARB_pixel_format` zarówno przy teście silnika, jak
i podczas inicjalizacji. Wymaga jednobuforowego formatu z co najmniej 24 bitami
RGB i 8 bitami alfa, z obsługą OpenGL przez ICD. Sam format pulpitu RGB565
nie spełnia tych wymagań.

## Pierwsze uruchomienie

`gl/pbuffer.c` udostępnia zapytanie o rozszerzenia WGL, wybór i odczyt formatów
oraz bufor poza ekranem. Ukryte okno z własnym DC pozwala przejść przez
systemowy opengl32.dll. Właściwy bufor RGBA8 bez Z tworzy Mesa w RAM.
`gl/swctx.c` pomija dla niego prezentację i sprzętowe rysowanie. Kontekst
okna nadal może korzystać z układu. Atrybut `WGL_FULL_ACCELERATION_ARB`
oznacza tu obsługę przez ICD. Rasteryzacja do RGBA8 jest programowa.

Test na pulpicie 16 bpp z `Engine = 1` i domyślnymi opcjami renderowania
potwierdził dwa udane `DrvShareLists` (próba i start), bufor 640×480,
okno 600×450 oraz powtarzające się przełączenia kontekstów po pojawieniu się
menu. Pierwsze przełączenie z bufora do okna zajęło ok. 50 s. W późniejszej
próbce kolejne powroty do okna dzieliło ok. 0,61 s. To czas między wpisami
`DrvSetContext`, bez pomiaru FPS w grze. Nie testowano logowania ani rozgrywki.

## Wydajność menu

W pierwszej wersji profil ICD pokazał średnio 632 ms na klatkę (149 klatek,
ok. 1,58 FPS). Z odstępów między przełączeniami kontekstów ok. 580 ms
przypadało na pbuffer. Tibia przechowuje obraz w teksturze RGBA8 o wymiarach
1024×512. Odtwarza ją w buforze 640×480, rysuje kolejne fragmenty, a potem
wywołuje `glCopyTexSubImage2D`. Już przy starcie robi to około 300 razy.

- `gl/swctx.c` przechwytuje w TNL prostokąty 1:1 z białym kolorem wierzchołków
  i teksturą ARGB8888. Dla całkowitych współrzędnych próbki trafiają w środki
  tekseli również przy GL_LINEAR. Kod ogranicza zapis do bufora, uwzględnia
  test alfa GREATER 0 i zamienia kanały R/B. Inne stany trafiają do swrast.
- `gl/hwtex.c` kopiuje RGBA8 do tekstury bez obrazu pośredniego. Gdy nic się
  nie zmieniło, pomija ponowne ładowanie poziomu do karty.
- Po pełnej kopii od początku bufora do początku poziomu 0 sterownik pamięta
  jedną parę bufor–tekstura. Dopóki ich piksele są zgodne, może pominąć
  odtworzenie 1:1 pod tymi samymi współrzędnymi i kolejną pełną kopię.
  Zapis do tekstury, zmiana piksela bufora, zapis przez swrast lub udostępnienie
  wskaźnika do piksela unieważniają tę informację. Obowiązuje założenie jednego
  wątku rysującego, jak w LRU tekstur.

Wynik na Tecrze dla okna 600×450 przy 16 bpp i limicie ustawionym na maksimum
to **21,67 FPS** na liczniku w Options → Graphics → Advanced z wybranym OpenGL.
W profilu całego przejścia przez menu 228 klatek zajęło średnio 46,55 ms
na klatkę. Spośród 69 633 prostokątów pominięto 223 odtworzenia identycznego
obrazu. Start trwał około 10 s. Logi i zrzut lokalnie w `work/tibia/`
(`closed.log`, `test5.log`, `d.bmp`). Wynik dotyczy menu, bez logowania.

Test `GLBENCH.EXE C:\TRIDTEST\GLPB.TXT w` przeszedł na Tecrze (kod 0).
Sprawdza tworzenie pbufferu, kanały i test alfa, obcinanie do wymiarów bufora,
zmianę tekstury po kopii, wyczyszczenie bufora i odczyt współdzielonej
tekstury z kontekstu okna.

## Tibia 7.6 na pulpicie, DirectDraw (21.12.2026)

Klient z `TIBIA\Tibia76\tibia76` używa DirectDraw. Na pulpicie 1024×768×16
przy limicie 201 FPS tło menu 640×480 jest zmniejszane do 600×450.
W śladzie HAL między drugą blokadą powierzchni a pierwszym Unlock mijało
około 221 ms. Zmiana okna na 640×480 usunęła obie blokady.

| Okno | Przed | Po | Próbka po |
| --- | ---: | ---: | ---: |
| 600×450 | 4,33 FPS | 40,65 FPS | 244 / 6,003 s |
| 640×480 | 66,50 FPS | 66,08 FPS | 397 / 6,008 s |

Szacunek z liczby GetBltStatus (raz na cykl menu, w śladzie 476 SetColorKey
na cykl). Zrzuty obu okien identyczne bajt po bajcie z odpowiednimi wzorcami.
Bez logowania do gry. Pliki lokalne w `work/t76` (base, s640, final, final640).

W trybie new z blt=1 `hal/newhal.c` opakowuje Blt emulacji DirectDraw
(HEL) przy CreateSurface. Do HAL pod Win16Mutex kieruje tylko nieprzycięty
SRCCOPY z WAIT między różnymi powierzchniami lokalnymi 16 bpp przy redukcji
16:15 na obu osiach do 450 tys. pikseli. Zgłoszenie BLTSTRETCH powodowało
E_NOTIMPL przy innych skalach. Pozostawienie oryginalnych możliwości
i przekazanie pozostałych operacji do HEL przywróciło m.in. 599×449.

Próbka x pochodzi z x + floor((x + 7) / 15), analogicznie y. Daje to
41 × 31 kopii 1:1 dla tła. Przy jednym kontekście D3D w oknie tego procesu
grupujemy kopie przez pole +0x284 jak w E1, przywracając je po każdej
operacji i pozostawiając ostatnią kopię ze zwykłą synchronizacją. Wersja
próbna bez grupowania dała 24,2 FPS, z globalnym e1=1 49,7 FPS. Ustawienie
E1 pozostało domyślnie wyłączone (docs/06). DDTEST 12 i 13 sprawdzają
piksele, marginesy i ścieżkę HEL z kluczem źródła. Oba bez błędów.

## DirectDraw w dowolnych proporcjach (21.12.2026)

Po v0.1.3 HAL przyspiesza powiększanie, zmniejszanie i różne kierunki
skalowania osi bez sprawdzania nazwy programu. Warunki pozostały takie
jak wyżej dla SRCCOPY w 16 bpp, bez ograniczenia do skali 16:15 i 450 tys.
pikseli. Klucze koloru, przycinanie i kopie w obrębie jednej powierzchni
pozostają w emulacji przy skalowaniu.

Dla niewielu prostokątów silnik 2D kopiuje je od razu na miejsce. Przy
większej liczbie najpierw skaluje kolumny. Przy powiększaniu wysokości
przenosi wiersze od dołu, a przy zmniejszaniu po każdym pasie dosuwa je
do góry. Obszar roboczy mieści się w prostokącie celu. DDTEST 14–25
porównuje wynik i marginesy z emulacją HEL wymuszoną przez klucz koloru,
którego nie ma we wzorze. Wszystkie próby bez różnic.

Menu Tibii 7.6, pulpit 1024×768×16, ok. 2,8 s na rozmiar, pomiar z
GetBltStatus. Osiem zrzutów identycznych z wzorcami, bez logowania.
Lokalne próbki w `work/t76` (pre, wide3).

| Okno | FPS v0.1.3 | FPS po zmianie |
| --- | ---: | ---: |
| 708×502 | 3,56 | 46,05 |
| 800×600 | 3,91 | 35,71 |
| 987×703 | 3,57 | 24,56 |
| 831×450 | 3,92 | 32,58 |
| 600×570 | 3,56 | 50,36 |
| 600×450 | 40,55 | 52,07 |
| 640×480 | 65,62 | 65,93 |
| 1012×737 | 3,55 | 23,38 |

## Tibia 7.6 w grze: kontekst D3D i kolejka (22.12.2026)

**Uruchamianie.** `tools/tecra/tibia/t76run.sh` steruje programem `T76GO.EXE`
(`tools/tecra/bench/t76go.c`) na Tecrze. Polecenie `start NAZWA` uruchamia serwer YurOTS,
jeśli nie działa, i czeka na port 7171. Potem startuje klienta, wpisuje adres
192.168.1.82 w pamięć procesu, loguje konto 111111/tibia, wybiera pierwszą postać
i robi zrzuty menu i gry. Adres trafia do czterech wpisów listy serwerów
logowania pod 0x5EFBC0, zamiast przez IP changer. Pozostałe polecenia:
- `measure NAZWA [S]`: FPS z licznika klienta (double pod 0x5F6DE8) i liczniki HAL-a,
  rozpisane przez `t76stats.py`;
- `menu NAZWA [S]`: to samo w menu, bez logowania;
- `stop`: zamyka klienta, w oknie Warning klika Exit;
- `stopserver`: zamyka klienta i serwer.

Przed zmianą pamięci program sprawdza bajty kodu klienta. Wyniki zapisuje
w `work/results/t76/`.

**Diagnoza.** W grze Tibia tworzy jeden kontekst D3D w oknie (światło, jedno
`DrawPrimitives2` na klatkę), a przy kontekście każdy Blt szedł do oryginału. W oknie
oryginał po każdym Blt zamyka listę i czeka na bezczynność układu. Na klatkę przypadało
ok. 1400 sprite'ów 32×32 z kluczem, przed każdym SetColorKey. Do tego jedno skalowanie
480×352 → 788×577, kopia 1020×717 na ekran z `IsClipped` (jeden prostokąt) i dwa Lock.

**Zmiany w `hal/newhal.c`** (okno zmaksymalizowane 1020×717, pulpit 1024×768×16):

| Krok | Gra (FPS) | Menu (FPS) |
| --- | ---: | ---: |
| HAL wyjściowy (commit 6baf89a) | 15,75 | 22,97 |
| pole +0x284 = 1 tylko na czas Blt poza ekranem | 19,62 | |
| win2d: Blt przez MMIO i kolejkę przy kontekście w oknie | 25,95 | |
| Unlock bez czekania na nasze operacje | 26,30 | |
| Blt przycinany i GetBltStatus naszym kodem | 26,41 | 30,23 |

- **win2d** (`[new] win2d=1`, domyślnie, czytane przy pierwszym kontekście). Warunki:
  dokładnie jeden kontekst D3D, w oknie i w tym procesie, grupa `queue` włączona, pierścień
  list oryginału pusty. Wtedy Blt idzie przez MMIO i kolejkę w pamięci karty jak bez D3D.
  Po każdej kopii i wypełnieniu dochodzą dwa powtórzenia 1×1, jak u oryginału przy D3D.
  Każdy callback oryginału najpierw kończy nasze operacje i wyłącza kolejkę (`orig_handoff`).
  Gdy pierścień oryginału nie jest pusty, Blt robi oryginał, który przy tym opróżnia listy.
  Pewne z kodu i testu, kolejność 2D → 3D sprawdza W2DTEST.
- **SetColorKey i Unlock** zwykłych powierzchni idą do oryginału bez czekania. Według kodu
  oryginał dotyka wtedy tylko metadanych, a układu nie (pewne). Unlock spadł z 617 µs do 0,4 µs.
- **Blt z `IsClipped`.** Oryginał nie czyta pól przycinania i rysuje `rDest`. My rysujemy
  każdy prostokąt listy w granicach `rDest` osobno, bez skalowania. Kilka prostokątów
  obsługujemy tylko z `DDBLT_WAIT` i gdy źródło nie jest celem. GetBltStatus przy win2d
  odpowiada sam, gdy pierścień oryginału jest pusty: 1,9 µs zamiast 457 µs.

**Odrzucone: powtórzenia 1×1 tylko przy oddaniu układu oryginałowi.** W2DTEST przeszedł bez
różnic, ale Tecra zawiesiła się całkowicie przy starcie Tibii i wymagała twardego restartu.
Prawdopodobna przyczyna: GDI rysuje przez `.drv` bez oddania układu przez HAL, a `.drv`
czeka na wzorzec bezczynności 0x2800, który bez powtórzeń może nie nadejść (do sprawdzenia,
wymaga zawieszeń). Powtórzenia zostają po każdej operacji.

**Klatka po zmianach** (38 ms, zapis zdarzeń `TRIDEV_T_BLT`, `tecractl.py trace`):

| Etap | Czas |
| --- | ---: |
| skalowanie 480×352 → 788×577, ok. 535 kopii 2D | 13,7 ms |
| kopia na ekran 1020×717 | ok. 4,8 ms |
| ok. 1400 sprite'ów, układ ok. 8,4 µs na kopię 32×32 (`ENGTEST` q) | ok. 11,8 ms |
| `DrawPrimitives2` (światło) | 2,35 ms |

Układ pracuje więc ok. 32,6 ms z 38 ms klatki. Kopia na ekran przestała czekać, ale czekanie
przeszło na limit kolejki. `g_q_cost` zeruje się dopiero przy bezczynności, więc co ok. 10 ms
pracy układu procesor czeka na pełne opróżnienie. Rejestru postępu kolejki nie znamy: przy
bezczynności strona 0x2F00 ma niezerowe tylko 0x2F04, 0x2F08 i 0x2F40–0x2F50 (`MMIOSCAN`).
Nawet pełne nakładanie pracy procesora i układu dałoby najwyżej ok. 30 FPS.

**Następny krok: skalowanie silnikiem 3D (do zbadania).** Najdroższe w skalowaniu są wąskie
kolumny: ok. 309 kopii po 2–3 piksele szerokości na 352 wiersze. Gniazda tekstur mają własny
pitch (0x2D80–0x2D94, `docs/08`). Powierzchnia gry (pitch 960) może więc być teksturą
512×512 bez kopiowania. Skalowanie byłoby wtedy jednym prostokątem z próbkowaniem
najbliższym. Tibia dalej woła zwykły Blt DirectDraw, a silnik 3D działa tylko wewnątrz
callbacku. Otwarte pytania:
- czy oryginał przy kontekście w oknie wysyła cały swój stan przy następnym
  `DrawPrimitives2`;
- jak oddzielić pracę 2D i 3D (oryginał robi to powtórzeniami 1×1);
- zgodność próbkowania z HEL.

**Test.** `W2DTEST.EXE wynik [klatki]` odtwarza wzorzec Tibii: kontekst D3D na powierzchni
480×352, sprite'y z kluczem, sceny D3D w środku serii, skalowanie i kopię do okna częściowo
zasłoniętego małym oknem (4 prostokąty przycinania). Porównuje grę, skalowanie i okno
z obrazem liczonym na CPU oraz sprawdza, że zasłona się nie zmieniła. Na końcowym HAL-u
0 różnic w 6 klatkach.
