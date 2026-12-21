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
