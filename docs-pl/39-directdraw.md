# DirectDraw na CyberBlade XP 9910 — plan i wyniki

21.12.2026, punkt wyjścia v0.1.4. Celem jest usunięcie odczytów VRAM
przez procesor, następnie uniknięcie czekania CPU na już przyspieszane
operacje. [Pomiary łącza](33-plan-d3d.md) dały zaledwie 5–6 MB/s przy
odczycie. [Tibia](11-tibia.md) pokazuje różnicę między HEL i kopią 2D
dla tego samego obrazu. Koszt jednej klatki obejmuje także wywołania
DirectDraw, budowanie list i synchronizację.

## Którędy przechodzi praca

* 16-bitowy sterownik ekranu .drv wypełnia DDHALINFO po DriverInit.
  Windows 98 wybiera ścieżkę sprzętową HAL lub emulację HEL. Samo
  zgłoszenie BLTSTRETCH odbiera emulacji także nieobsługiwane przypadki.
  Własny kod w hal/newhal.c działa na poziomie callbacków DirectDraw.
  Systemowy sterownik ekranu i jego operacje GDI opisuje [03](03-analiza-sterownika-win98.md).
* W trybie new bez D3D zwykłe kopie i wypełnienia RGB16, w tym kopie
  z kluczem, wykorzystują MMIO i kolejkę w VRAM. GetBltStatus i Lock
  śledzą zajęte powierzchnie. Flip zmienia początek obrazu. Przy aktywnym
  D3D oryginał obsługuje blity sprzętowo przez swoje listy. Zastąpienie
  go równoległym MMIO naruszyłoby kolejność. OpenGL oddaje silnik przez
  new_yield_icd. ICD ma też własne kopie w gl/hw.c i prezentację w gl/surf.c.
* HEL obsługuje skalowanie, z którego HAL od v0.1.4 przejmuje SRCCOPY
  z WAIT pomiędzy dwiema lokalnymi powierzchniami 16 bpp. Warunkiem jest
  niezależność pikseli. W algorytmie dwufazowym docelowy prostokąt jest
  jednocześnie obszarem roboczym. Klucz lub ROP zależny od starego celu
  wymaga innego algorytmu, inaczej zniszczymy tło.
* Przejście do oryginału nie dowodzi emulacji. Dotyczy też części ROP,
  głębi, AGP, innych formatów i operacji przy D3D. Na sprzętową pracę
  wskazuje komenda silnika i wynik odczytu. Sama liczba Blt nie wystarcza.

## Kolejność implementacji

| Priorytet | Zadanie | Kryterium |
|---|---|---|
| 1 | Skalowanie sprite’ów z pojedynczym kluczem źródła lub celu. Kopiować każdy fragment bezpośrednio, ograniczyć liczbę poleceń | Identyczne piksele i marginesy, pomiar z końcowym Lock, zachowanie emulacji dla zakresów |
| 2 | Kopie, wypełnienia i skalowanie w 8 i 32 bpp. Ustalić kod formatu na rzeczywistym trybie ekranu, blokować konwersje | Wzór, niejednolite bajty koloru, klucz, powrót do 16 bpp |
| 3 | ROP zależne od źródła i celu bez pędzla. Wykorzystać bajt ROP silnika, w tym dla operacji kierowanych do HEL | Porównać AND, OR, XOR i negację z obliczeniem CPU, także przy powtarzanych kopiach |
| 4 | Zmierzyć kolejkę przy SetColorKey, Lock, przejściu do D3D i GDI. Usuwać wyłącznie zbędne oczekiwania | DDTEST, FLIPTEST, D3DBENCH i kontrola obrazu |
| 5 | Osobno zbadać przycinanie z zachowaniem fazy próbkowania, kopie z RAM i AGP, skalowanie dużych sprite’ów przez bufor pomocniczy oraz teksturowany prostokąt 3D | Nie pisać poza widoczne regiony, nie czytać VRAM przez CPU, porównać z kosztem synchronizacji i pamięci |

Testy sprzętowe na Tecrze. Wynik wydajności podajemy dla ukończonej
operacji. DDTEST musi mieć niezależny wzorzec po przejęciu klucza przez
HAL. Nie zmieniamy zegarów, wymuszenia vsync ani ustawień globalnych E1.

## Zmiany w HAL-u

1. **Format i polecenia.** DDACCEL uruchomiony najpierw z HAL-em v0.1.4
   potwierdził bajty formatu 0, 1 i 2 w rejestrze 0x2124 dla 8, 16 i 32 bpp.
   `display_format` i `surf_reg` dopuszczają lokalne powierzchnie w formacie
   pulpitu z tymi samymi maskami RGB lub indeksowane 8 bpp. W kolejce koszt
   pikseli 32 bpp liczony jest podwójnie. Rejestry klucza zawierają cztery
   kopie indeksu, dwa słowa 16-bitowe lub jeden DWORD.
2. **Operacje logiczne.** W CreateSurface uzupełniamy dwRops dla pamięci
   lokalnej. Zapytanie GetCaps przed utworzeniem powierzchni może jeszcze
   zwrócić starą listę. Nowe ROP3 działają między źródłem a celem bez
   pędzla. SRCINVERT, SRCAND, SRCPAINT, NOTSRCCOPY, MERGEPAINT, SRCERASE
   i NOTSRCERASE odpowiadają bajtom 66, 88, EE, 33, BB, 44 i 11 hex.
   Pierwszy test na v0.1.4 dla czterech pierwszych operacji zwracał
   DDERR_NORASTEROPHW. Trzy pozostałe sprawdzono przed dodaniem ich bitów.
3. **Kolejka.** SetColorKey zwykłego blitu w 2D nie opróżnia kolejki.
   Każde polecenie ma już swój klucz. D3D, nakładki i nietypowe powierzchnie
   zachowują poprzednią synchronizację. W ramach jednego skalowania po
   zaprogramowaniu silnika i sprawdzeniu kolejki wysyłamy dla kolejnych
   kopii tylko obie pozycje, rozmiar i komendę. Zmiana źródła lub osiągnięcie
   Q_MAX_COST wymusza ponowne ustawienie rejestrów. Stan serii nie przechodzi
   między wywołaniami Blt.
4. **Skalowanie.** Można skalować rozłączne obszary jednej powierzchni.
   Klucz źródła wymaga zachowania zawartości celu. Małe grupy kopiujemy
   wprost. Przy ponad 2048 prostokątach i zmianie obu osi próbujemy
   przydzielić przez DDHAL32_VidMemAlloc lokalny bufor o szerokości celu
   i wysokości źródła, ze skokiem zaokrąglonym do 16 B. Najpierw silnik
   skaluje kolumny bez klucza, potem wiersze z kluczem. Koszt w poleceniach
   zmienia się z iloczynu liczby odcinków na ich sumę. Przy 32×32 → 128×128
   to 9409 i 194 kopie. Czekamy na ukończenie przed DDHAL32_VidMemFree.
   Przy przekroczeniu limitu czasu nie zwalniamy potencjalnie używanego bloku
   do odtworzenia sterty. Przy braku przydziału lub kontekście D3D nadal
   możliwe są bezpośrednie kopie. Gdy ich liczba jest nieproporcjonalnie duża
   względem liczby próbek, operacja pozostaje w HEL.

### Metoda i granice

Na Tecrze uruchomić `DDACCEL.EXE C:\TRIDTEST\ACCEL.TXT` i
`DDTEST.EXE C:\TRIDTEST\DDTEST.TXT`. Pierwszy program przełącza tryby
640×480×8/16/32. Mierzy grupy 101 kopii albo 11 skalowań z końcowym Lock
i sprawdza wzór obliczony na CPU. Dla SetColorKey osobny pomiar 201 par
z Blt oraz zmiana klucza w środku serii. Drugi program porównuje skalowanie
w VRAM bez WAIT (HEL) i z WAIT. Powierzchnie systemowe w Win98 dały inne
próbkowanie, więc nie są wzorcem dla powierzchni lokalnych. W testach klucza
porównywane jest także tło i obszar poza celem. Oba programy sprawdzają
piksele po zakończeniu pomiaru czasu.

Win98 zwraca DDERR_NOSTRETCHHW dla skalowania z kluczem celu (SKIP).
Zwykły klucz celu działa. Nie zgłaszamy globalnie BLTSTRETCH, bo pozostałe
operacje utraciłyby emulację. Nadal poza przyspieszeniem skalowania są
zakresy kluczy, zmiana formatu, nakładki, połączenie obu kluczy, przecięcia
źródła z celem, IsClipped i wywołania bez WAIT. Brak pomiaru dla 24 bpp.
Nie zmieniano sterownika .drv, GDI, ICD, BIOS-u ani zegarów.

## Wyniki na Tecrze

DDACCEL, µs na operację, 128×96 → 120×90. Przed zmianami HAL v0.1.4.
Wyniki są pojedynczymi seriami, bez estymacji rozrzutu.

| Format | Bez klucza przed | Po | Klucz źródła przed | Po |
|---|---:|---:|---:|---:|
| 8 bpp | 8716 | 77 | 9859 | 79 |
| 16 bpp | 118 | 115 | 9743 | 117 |
| 32 bpp | 8989 | 184 | 9900 | 197 |

SetColorKey w trakcie kopiowania zajmował 44/83/166 µs w wersji po
dodaniu formatów, a po usunięciu czekania 5/4/5 µs. Cała para z Blt
spadła z 53/92/176 do 43/82/165 µs. To różnica między czasem CPU
a pracą karty. Klucz ustawiony na powierzchni i powiększenie 32×24
do 128×96 dały odpowiednio 804/829/933 µs. W obsługiwanych przypadkach
DDACCEL odnotował 0 błędnych pikseli.

**Dlaczego dwie metody sprzętowe.** Na kopii 64×64 → 128×128 z kluczem
pierwsza implementacja zajęła 6152 µs wobec 3680 µs HEL. Po ograniczeniu
liczby zapisów rejestrów było 1649 µs. Z buforem uzyskano 1088 µs.
Dla 160×160 → 192×192 bezpośrednio było 732 µs, a przez bufor 1464 µs.
Te pomiary uzasadniają wybór algorytmu. Próg 2048 jest przybliżony.

DDTEST w 16 bpp, pięć powtórzeń z kluczem, czas średni z końcowym Lock.

| Wymiary | HEL (µs) | HAL (µs) |
|---|---:|---:|
| 32×32 → 48×48 | 888 | 131 |
| 64×64 → 128×128 | 3795 | 1081 |
| 96×96 → 192×192 | 8403 | 1579 |
| 160×160 → 192×192 | 21409 | 697 |
| 160×160 → 240×238 | 21833 | 2027 |
| 200×200 → 100×100 | 7719 | 1947 |
| 32×32 → 128×128 | 1160 | 997 |

DDTEST bez błędów, w tym 80×64 → 120×96 w jednej powierzchni. GetCaps
zwróciło 14 431 232 B wolnej pamięci przed i po 256 operacjach z buforem.
FLIPTEST 245789 bez błędów obrazu, klatka ze sprite’ami z kluczem
1511 µs. GDISTRES równolegle z D3DBENCH w oknie (ws, wyłączony zapis
plików BMP) zweryfikował 91 152 piksele. Każda z 20 scen dała 0 różnic
między ekranem i buforem. Wyniki lokalne w `work/dd39` (base, v1more,
key, key3, key5, final, finalD/F/G/T).

Menu Tibii 7.6 po zmianie miało 45,84 FPS w oknie 708×502
(w v0.1.4 było 46,05). Wszystkie osiem obrazów odpowiada wzorcom
z [11](11-tibia.md). Wyniki pochodzą z menu bez logowania. Zyski
DDACCEL dotyczą innych operacji niż te, które dominują w tym menu.
