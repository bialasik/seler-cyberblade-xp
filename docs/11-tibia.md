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
