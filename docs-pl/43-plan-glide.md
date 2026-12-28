# Plan: natywne Glide (gry dla Voodoo 1, 2 i 3)

24.12.2026 · etapy V0–V7 zrobione: `glide2x.dll`, `glide3x.dll` i `glide.dll` rysują na Tecrze, testy zgodności
przechodzą, działa siedem gier i pięć dem 3dfx (sekcja 9), a biblioteki instalują się ze sterownikiem i mają
stronę ustawień (sekcja 3). `glide2x.ovl` dla gier DOS-owych działa z trzema grami, prosto z Windows i w trybie MS-DOS

**Cel.** Gry wymagające karty 3dfx widzą nasz układ jako Voodoo 3 i rysują nim bezpośrednio.
Gry, które mają OpenGL albo Direct3D, wybierają je jako pierwsze.

**Wniosek.** Da się to zrobić bez warstwy OpenGL. Nasze biblioteki piszą listy komend tak samo, jak robi to
ICD, tylko bez Mesy. Rejestry 3D z [08](08-rejestry-3d.md) pokrywają
prawie cały potok Voodoo, a pomiary na Tecrze (etap V0) potwierdziły paletę, klucz koloru i bufor W
w tym samym formacie co Voodoo. Gry DOS-owe z wbudowanym Glide nie zadziałają. Warstwę API i testy bierzemy z RetroGPU (MIT), a rysowanie na naszym
układzie piszemy sami (sekcja 5).

**Decyzje użytkownika (23.12.2026):**

- w grach z OpenGL albo Direct3D Glide znika całkiem, także z menu; przywraca je przełącznik dla gry,
- katalog `glide/` może być na LGPL 2.1 (po przeglądzie bibliotek raczej nie będzie to potrzebne),
- gry DOS-owe z osobnym `glide2x.ovl` są w zakresie, jako ostatni etap.

Pewność jak w innych dokumentach: pewne / prawdopodobne / do sprawdzenia.

## 1. Jedna tożsamość dla Voodoo 1, 2 i 3

Osobne tryby „Voodoo 1”, „2” i „3” nie są potrzebne. Prawdziwy sterownik Voodoo 3 przedstawia się
w Glide 2.x jako zwykłe Voodoo (pewne, [źródła Glide od 3dfx](https://github.com/sezero/glide),
`glide2x/h3/glide/src/gpci.c`):

| Pole | Wartość w sterowniku Voodoo 3 |
| --- | --- |
| typ karty | `GR_SSTTYPE_VOODOO` (0), ten sam co Voodoo 1 |
| pamięć obrazu | 16 MB |
| jednostki tekstur (TMU) | 2, każda zgłasza 2 MB |
| nazwa w Glide 3.x | „Voodoo3 (tm)”, producent „3Dfx Interactive” |

Zgłaszamy to samo. Gra dla Voodoo 1 widzi znany typ, a gra dla Voodoo 2 dwie jednostki tekstur.

| Plik | Dla kogo | Stan |
| --- | --- | --- |
| `glide2x.dll` | większość gier z lat 1997–1999 | działa, 131 funkcji |
| `glide3x.dll` | późniejsze, np. Diablo II | działa, 94 funkcje i rozszerzenia Voodoo 3 |
| `glide.dll` | najstarsze gry windowsowe, np. Pandemonium; osobny interfejs 2.1.1, m.in. inne otwieranie ekranu i dostęp do obrazu | działa, 131 funkcji |
| `glide2x.ovl` | gry DOS-owe z Glide w osobnym pliku | etap V7 |

## 2. Co z potoku Voodoo umie nasz układ

| Funkcja Glide | U nas | Stan |
| --- | --- | --- |
| Kolor 565, bufor Z 16 bit | to samo; `ooz`/65535 daje Z z tą samą dokładnością | pewne |
| Mieszanie, test alfa, maski, okno obcinania | rejestry z [08](08-rejestry-3d.md), te same funkcje | pewne |
| Reguła wypełniania, środek piksela w (0,5; 0,5) | przesunięcie o −0,5 piksela, jak w ICD | pewne |
| Tekstury do 256×256, dwie jednostki | układ ma 2048×2048 i dwie jednostki | pewne |
| Tekstury z paletą | paleta w układzie, osobna na jednostkę, filtr po odczycie palety jak w Voodoo; zmiana w liście ok. 6,8 µs | pewne |
| Klucz koloru i zakres klucza | rejestry układu 0x2C04 bit 5, 0x2D18, 0x2D1C; dla palety alfa 0 we wpisie | pewne |
| Bufor W (4 bity wykładnika, 12 mantysy) | ten sam format w układzie, patrz niżej | pewne |
| Mgła z tablicy 64 wpisów po w | na wierzchołkach, a trójkąt jest przecinany tam, gdzie tablica zmienia nachylenie (sekcja 9) | pewne |
| Kombinery: TMU1, TMU0, kolor | dwa stopnie zamiast trzech | policzone niżej |
| Bezpośredni dostęp do obrazu (LFB) | powierzchnie DirectDraw; odczyt przez procesor wolny (ok. 0,8 µs na piksel, [07](07-opengl.md)) | pewne |
| Tryby 512×384, 320×240 i inne | 320×240, 512×384 i 640×400 `.drv` przyjmuje wprost; rozmiar, którego nie zna, rysujemy poza ekranem i rozciągamy trójkątem | pewne (rejestry); obraz na matrycy do obejrzenia |
| Gamma | rampa DAC, jak w Quake 3 ([09](09-wydajnosc-opengl-16bpp.md)) | pewne |

### Pamięć tekstur 1:1

W Glide gra sama rozkłada tekstury w pamięci TMU i podaje adresy. Możemy przydzielić w karcie blok
2 × 2 MB i traktować go jak pamięć TMU. Wtedy wczytanie tekstury to zapis pod wskazany adres, a jej
wybór to wpisanie adresu do rejestrów. Nie trzeba kopii w RAM ani zgadywania, co się zmieniło.

- **Formaty 16-bitowe** 565, 1555, 4444 i AI88 układ czyta wprost.
- **Formaty 8-bitowe** (P8, RGB332, A8, I8, AI44, YIQ422) mają najwyżej 256 wartości, więc wszystkie
  da się pokazać jako P8 z odpowiednio wypełnioną paletą. Zmiana palety to ok. 6,8 µs w liście
  (zmierzone).
- **Wyjątki.** ARGB8332, AYIQ8422 i AP88 trzeba rozwinąć do 8888 w osobnym miejscu. Najmniejsze
  mipmapy z wierszem krótszym niż 4 bajty też, bo mniejszego pitch układ nie przyjmuje (zmierzone).
- **Adresy** mają dokładność 4 bajtów, a Glide wyrównuje tekstury do 8, więc każdy adres gry pasuje.
- **Miejsce.** 1024×768 z trzema buforami koloru, Z 24 bit i 4 MB tekstur to ok. 11,5 MB z 16 MB.

### Bufor W

Zwykły bufor Z liniowy w 1/w ma w oddali dużo większy krok niż format Voodoo (obliczone, w od 1):

| Bufor | Dokładność nie gorsza niż w Voodoo do |
| --- | ---: |
| Z 16 bit | w = 16 |
| Z 24 bit | w = 4096 |

Zwykły bufor 16-bitowy nie wystarczy więc grom, które używają bufora W. Układ ma jednak własny tryb W
(0x2C28 bit 28), który zapisuje 1/w w tym samym formacie co Voodoo, tylko odwrócone: bliżej znaczy więcej
([08](08-rejestry-3d.md)). Dokładność jest więc identyczna w 16 bitach, a Z 24 bit niepotrzebne. Zostają
dwie rzeczy do przeliczenia:

- funkcja porównania jest odwrócona (mniejsze staje się większe),
- wartości czytane i pisane przez grę w LFB: z 1/w pomnożonym przez 2 zachodzi `Voodoo = 0x10000 − nasze`,
  a cały zakres 16 oktaw się mieści.

RetroGPU robi to samo na kartach Matrox: trzyma liniowe 1/w w głębszym buforze i odwraca porównanie.
Need for Speed II SE używa bufora W przez cały wyścig
([pomiar velocity9x](https://github.com/michaeldale/velocity9x/blob/main/docs/decisions/2026-10-08-nfs2se-glide-census.md)),
więc to pytanie dotyczy już pierwszej gry testowej.

### Kombinery: policzone przeszukaniem

Porównałem numerycznie wszystkie ustawienia `grColorCombine` z operacjami układu z [08](08-rejestry-3d.md).
Stałe i iloczyny ze stałą może policzyć procesor na wierzchołkach.

| Zestaw | Jeden stopień | Najwyżej dwa stopnie |
| --- | ---: | ---: |
| Jedna tekstura, 700 różnych funkcji koloru | 414 (59%) | 537 (77%) |
| Dwie tekstury, 63 typowe pary (7 funkcji TMU × 9 funkcji koloru) | – | 26 (41%) |

- **Zwykłe stany gier mieszczą się w jednym stopniu:** sama tekstura, tekstura razy kolor wierzchołka,
  stała albo alfa, dodanie koloru, mieszanie według alfy.
- **Tekstura razy mapa światła** działa ze wszystkimi sprawdzonymi funkcjami koloru poza jedną
  (mieszanie według alfy tekstury).
- **Suma albo mieszanie dwóch tekstur** mieści się tylko bez dalszego mnożenia. Reszta wymaga dwóch
  przebiegów.
- Ze 163 braków dla jednej tekstury 144 to jedna funkcja, `f·(other − local) + alfa local`.

Liczby dotyczą samego koloru. Alfa korzysta z tych samych rejestrów, więc część przypadków może odpaść.
Przy dwóch stopniach przeszukałem tylko część wariantów, więc „nie” znaczy „nie znaleziono”.

### Wydajność

Granica wypełniania z pomiarów `GLBENCH` ([38](38-druga-jednostka-tekstur.md)), z testem i zapisem Z,
przy trzech warstwach na ekran:

| Rozdzielczość | Jedna tekstura (12,1 ns/px) | Dwie tekstury (14,9 ns/px) |
| --- | ---: | ---: |
| 640×480 | 90 fps | 73 fps |
| 800×600 | 57 fps | 47 fps |
| 1024×768 | 35 fps | 28 fps |

To ok. 83 i 67 Mpix/s. Katalogowo Voodoo 1 ma 50, Voodoo 2 90, a Voodoo 3 2000 143 Mpix/s, więc gry dla
Voodoo 1 i 2 w 640×480 powinny działać dobrze, ale poziomu Voodoo 3 w wysokich rozdzielczościach nie
będzie. Koszt CPU powinien być niższy niż w OpenGL, bo gra podaje gotowe trójkąty (prawdopodobne).

## 3. Pierwszeństwo OpenGL i Direct3D

Gry wykrywają Glide zwykle po tym, że daje się załadować `glide2x.dll`. Jeśli biblioteka leży w systemie,
wiele z nich samo wybierze Glide. Biblioteka musi więc sama decydować, komu się pokazać:

| Kolejność | Warunek | Decyzja |
| --- | --- | --- |
| 1 | wybór dla tej gry na stronie „Glide” (`[games]` w `GLIDE.INI`) | według wyboru |
| 2 | ustawienie „All games” albo „No games” (`rules=0`, `rules=2`) | widoczne albo ukryte |
| 3 | program DOS | widoczne (nie ma innego wyboru) |
| 4 | program importuje Glide na stałe | widoczne (bez niego się nie uruchomi) |
| 5 | w nazwie programu jest `3dfx`, `glide` albo `voodoo` | widoczne (osobny program dla tych kart, np. `Carma2_3Dfx.exe`) |
| 6 | gra ładuje Glide w trakcie pracy, a w jej plikach jest Direct3D albo OpenGL | ukryte |
| 7 | gra ładuje Glide w trakcie pracy i nic innego nie ma | widoczne |

- **Import na stałe** odróżnia od ładowania w trakcie pracy parametr `DllMain`.
- **Ukryte** znaczy, że `LoadLibrary` się nie udaje, jak na komputerze bez karty 3dfx. Odmowa w `DllMain`
  działa w Windows 98 bez żadnego okna, z błędem 1114 zamiast 1157 (sprawdzone na Tecrze).
- **Wykrywanie Direct3D i OpenGL** to jednorazowe przeszukanie plików EXE i DLL w katalogu gry i jego
  podkatalogach (identyfikatory interfejsów Direct3D, nazwa `opengl32`). Pomija sterowniki 3dfx i pliki
  DirectX leżące obok gry. Wynik trafia do INI. Może się mylić, stąd wpis ręczny.
- **Identyfikator Direct3D liczy się tylko wtedy, gdy kod się do niego odwołuje.** Stara biblioteka `dxguid.lib`
  wkłada do programu wszystkie identyfikatory, także gdy nie ma w nim Direct3D (tak jest np. w `Pandy.exe` z
  Pandemonium i w `sw.dll` z Half-Life).
- **Skutek uboczny:** w grze z oboma silnikami Glide znika także z menu. Przykład to Diablo II, gdzie
  Glide bywa lepszym wyborem. Przywraca je przełącznik dla tej gry.
- **Luka:** gra importująca Glide na stałe i mająca też Direct3D sama wybiera domyślny silnik.
- **MiniGL od 3dfx.** Half-Life i Quake 2 mają własny sterownik `3dfxgl.dll`, który rysuje przez Glide.
  Demo Half-Life wybiera go domyślnie, gdy tylko `glide2x.dll` się ładuje
  ([velocity9x](https://github.com/michaeldale/velocity9x/blob/main/docs/issues/2026-12-05-glide2-minigl-and-descent3-refused.md)).
  Bez reguły 6 widoczne Glide mogłoby zabrać takie gry naszemu OpenGL. Demo Opposing Force, uruchomione
  bez wskazania sterownika, brało u nas OpenGL także przy widocznym Glide (sprawdzone).
- **Gry z własnym `opengl32.dll` od 3dfx** (np. GLQuake) ładują Glide przez import, więc zostają przy Glide (prawdopodobne).

**Stan (23.12.2026).** Reguły działają w bibliotece (`glide/rules.c`, `glide/apiscan.h`) poza DOS-em (V7).
`glide/tests/rules.sh` uruchamia program testowy z katalogów gier na Tecrze: wynik zgodny z oczekiwaniem we
wszystkich 20 przypadkach, także dla `glide3x.dll` i `glide.dll`:

| Przypadek | Wynik | Pierwsze przeszukanie |
| --- | --- | ---: |
| Opposing Force Demo | ukryte | 3,7 MB, 91–157 ms |
| Half-Life: Uplink | ukryte | 0,8 MB, 18–50 ms |
| Quake 2 Demo, Quake 3 Demo | ukryte | poniżej 50 ms |
| Carmageddon 2 Demo | ukryte | 3,6 MB, 176 ms |
| program z `3dfx` w nazwie w katalogu Carmageddon 2 | widoczne | bez przeszukania |
| katalog bez Direct3D i OpenGL | widoczne | 3 ms |
| import na stałe z katalogu Opposing Force | widoczne | bez przeszukania |
| wpis `[games]` z nazwą programu albo pełną ścieżką | według wpisu, także przy `rules=0` i `rules=2` | bez przeszukania |
| `rules=0`, `rules=2` | widoczne, ukryte | – |

```ini
[glide]
rules=1          ; dla gier bez wpisu niżej: 1 według plików gry, 0 widoczne, 2 ukryte
[games]
diablo.exe=1     ; 1 widoczne, 0 ukryte; pełna ścieżka ma pierwszeństwo przed nazwą
[auto]           ; wyniki dla rules=1 z powodem; usunięcie wiersza powtarza przeszukanie
```

To samo ustawia strona „Glide” we właściwościach ekranu ([29](29-parametry-sterownika.md), sekcja 6).

**Gdzie leżą biblioteki.** Wiele gier ma własne `glide2x.dll` od 3dfx, a Windows szuka najpierw w katalogu
programu. Instalatory gier potrafią też nadpisać plik w katalogu systemowym. Omija to klucz `KnownDLLs`: dla
wpisanej w nim biblioteki Windows 98 zaczyna od katalogu systemowego i bierze plik podany w kluczu
([Microsoft 151646](https://ftp.zx.net.nz/pub/Patches/ftp.microsoft.com/MISC/KB/en-us/151/646.HTM)). Działa od
razu, bez restartu, dla importu i dla `LoadLibrary`. Sprawdzone na Tecrze (`tools/tecra/dlltest/glt.c`):

| Wartość wpisu `GLIDE2X` | Skutek |
| --- | --- |
| `GLIDE2X.DLL` | plik z `SYSTEM`, który instalator gry może podmienić |
| inna nazwa pliku | ładuje się, ale gra pytająca potem o moduł `glide2x.dll` go nie znajduje |
| **`SELER\GLIDE2X.DLL`** | plik z `SYSTEM\SELER`, widoczny pod właściwą nazwą |
| pełna ścieżka | błąd, bo Windows dokleja ją do katalogu systemowego |

Wybrany jest trzeci wariant, tak samo dla `GLIDE3X` i `GLIDE`. Klucz nie działa przy ładowaniu z pełną ścieżką i z nazwą bez `.DLL`, więc druga
kopia leży w samym `SYSTEM`. Ma numer wersji 2.99, wyższy niż biblioteki 3dfx (w demie Need for Speed II SE 2.4),
żeby instalatory porównujące wersje jej nie ruszały. Z drugiej kopii korzysta np. Carmageddon 2: gdy leży tam
biblioteka 3dfx, gra kończy się komunikatem „Voodoo Rush expected, none detected”. Strona „Glide” wykrywa taką
podmianę i pokazuje przycisk „Repair library”, który przywraca naszą.

**Instalator.** `SETUP.EXE` kładzie obie kopie każdej z trzech bibliotek i wpisy w rejestrze, a obcą bibliotekę
z `SYSTEM` odkłada w `SELER` z rozszerzeniem `.OLD`. `SETUP.EXE /u` usuwa nasze pliki i wpisy, a odłożone biblioteki
przywraca. Ręcznie:
`glide/glide.reg` i `glide/unglide.reg`.

**Próby na Tecrze po instalacji (23.12.2026):**

| Próba | Wynik |
| --- | --- |
| Need for Speed II SE z bibliotekami 3dfx 2.4 obok programu i w `SYSTEM` | nasza biblioteka, 40,4 fps jak wcześniej |
| Uprising bez biblioteki w swoim katalogu, import na stałe | nasza biblioteka, misja się rysuje |
| Half-Life: Uplink, Quake 2 Demo, Opposing Force Demo | nasz OpenGL; Quake 2 52,9 fps, całe `blast2` 32 fps |
| Opposing Force zmuszony wierszem poleceń do sterownika 3dfx (`-gldrv 3dfxgl.dll`) | Glide jest ukryte, więc gra zgłasza, że tryb nie jest obsługiwany; w zakładce można jej Glide pokazać |
| obca biblioteka w `SYSTEM` po naszej instalacji | „Repair library” ją zastępuje, Carmageddon 2 działa (32,0 fps) |
| instalacja przy obcej bibliotece tylko do odczytu w `SYSTEM` | nasza na miejscu, obca odłożona |
| odinstalowanie i ponowna instalacja bez restartu, z otwartym oknem właściwości ekranu | stan rejestru, plików i zadań na restart poprawny |
| odinstalowanie, gdy gra podmieniła bibliotekę w `SYSTEM` | jej plik zostaje, nasze znikają |
| czysta instalacja i restart Windows | komplet plików, 15 z 15 przypadków reguł zgodnych |

## 4. Czego nie będzie

- **Gry DOS-owe z Glide wbudowanym w program.** Sięgają wprost do rejestrów Voodoo 1. Według
  [forum VOGONS](https://www.vogons.org/viewtopic.php?p=824853) nie działają też na prawdziwym Voodoo 3.
  Część ma łatki na wersję z `glide2x.ovl`, np. Tomb Raider.
- **Bufor alfa celu** przy kolorze 565: układ nie ma gdzie go zapisać. Mało gier go używa (do sprawdzenia).
- **Filtr obrazu 22 bit** Voodoo 3 i łączenie kart (SLI).

## 5. Co bierzemy z gotowych projektów

Przegląd z 23.12.2026 objął ponad 20 projektów, z licencjami sprawdzonymi w repozytoriach. Rysowanie na
CyberBlade XP piszemy sami, bo żaden z nich nie obsługuje układów Tridenta.

**Główne źródło to [RetroGPU](https://github.com/ranulphus/RetroGPU) (MIT).** To natywne Glide 2.x dla
DOS-u na kartach Matrox, a więc dokładnie to, czego chcemy, tylko dla innego układu. Według autora
napisane od zera, bez kodu 3dfx. Obsługa karty jest oddzielona od reszty tabelą funkcji (`glide/src/backend/backend.h`), więc
dopisujemy własne zaplecze dla CyberBlade XP.

| Część RetroGPU | Do czego u nas |
| --- | --- |
| opis interfejsu Glide 2.x: 131 funkcji, stałe, struktury | nagłówki i lista eksportów |
| stan Glide, mgła, LFB, konwersje tekstur, `.3df`, funkcje `gu*` | podstawa `glide/`; 17 plików, 3815 linii |
| 27 testów zgodności i 50 obrazów z prawdziwego Glide na emulowanym Voodoo | kryteria etapów V2–V4 |
| zapis wywołań gry do pliku i odtwarzanie | porównanie klatek z gier między 86Box a Tecrą |
| moduł `GLIDE2X.OVL` i opis jego ładowania przez DOS/4GW | podstawa etapu V7 |

Tych 17 plików kompiluje się bez zmian naszym MinGW dla Win32 (sprawdzone; nie linkowane i nie
uruchamiane). Braki, które uzupełniamy sami: druga jednostka tekstur, Glide 3.x, część windowsowa i pamięć
tekstur 1:1. Projekt jest młody: gry odbiorcze to na razie GTA i Screamer Rally, a sprawdzenie na
prawdziwych kartach Matrox autor oznacza jako niedokończone.

**Pozostałe przydatne projekty:**

| Projekt | Licencja | Użycie |
| --- | --- | --- |
| [Mesa 7.8.2](https://www.mesa3d.org/), sterownik `tdfx` (mamy w `work/ext/`) | MIT | stałe i deklaracje Glide 3.x; tłumaczenie stanów OpenGL na kombinery Voodoo, czyli odwrotność naszego |
| [voodoo-osd](https://github.com/j0rd4nc0d3s/voodoo-osd) | MIT | licznik fps, zapis czasów klatek i zrzuty dla Glide 2.x i 3.x w Windows 98; narzędzie do pomiarów |
| [Retrometer 9x](https://github.com/jayyanz/retrometer9x) | domena publiczna | wykrywanie silnika gry po importach i nazwach w plikach EXE i DLL, działa w Windows 98; podstawa reguły 6 z sekcji 3. Trzeba dodać podkatalogi i odróżnianie Direct3D od samego DirectDraw |
| [MAME](https://github.com/mamedev/mame), emulacja Voodoo | BSD | wzorzec działania potoku przy sporach o piksel |
| [velocity9x](https://github.com/michaeldale/velocity9x) | GPL 3 | tylko do czytania: sterownik Windows 98 z Glide dla kart spoza 3dfx, z pomiarami prawdziwych gier |
| [glide-ng](https://github.com/eugenenuke/glide-ng) | GPL 3 | tylko do czytania: katalog 76 gier z wersją Glide, trybami i pułapkami |
| [Glidulator](https://github.com/ElTentakel/Glidulator) | GPL 2 | tylko do czytania: `glide2x.ovl` na prawdziwym sprzęcie, lista sprawdzonych gier i darmowych dem |
| [gl2d9](https://github.com/PlayNeth/gl2d9) | MIT, część na licencji 3dfx | tylko do czytania: pamięć TMU bajt po bajcie i Glide 3.x. Kod idzie śladem źródeł 3dfx, więc pochodzenie jest mniej czyste |
| [dgVoodoo 1.x](https://github.com/dege-diosg/dgVoodoo) | LGPL 2.1 | rezerwa dla DOS-u: `glide2x.ovl` i VxD dla Windows 98 |
| [OpenGLide](https://github.com/voyageur/openglide) i jego odmiany ([openglide9x](https://github.com/JHRobotics/openglide9x), [crazii](https://github.com/crazii/openglide)) | LGPL 2.1 | rezerwa; to, co mieliśmy z niego wziąć, jest w RetroGPU na MIT |
| [Glide od 3dfx](https://github.com/sezero/glide) | własna licencja 3dfx | testy `test00`–`test32`, tylko lokalnie; wzorzec zachowania |
| [qemu-3dfx](https://github.com/kjliew/qemu-3dfx) | GPL 2 | tylko do czytania |

- **Licencja.** Z RetroGPU cały projekt zostaje na MIT, z notą autora przy przejętych plikach. LGPL 2.1
  dla `glide/` jest rezerwą, gdybyśmy jednak wzięli coś z OpenGLide albo dgVoodoo.
- **Kodu GPL nie kopiujemy.** Czytamy pomiary i opisy zachowania gier.
- **Znak towarowy.** Licencja 3dfx zabrania używania nazwy GLIDE bez zgody. Nazwy plików i napisy
  zwracane grom są konieczne dla zgodności, ale nie nazywamy tak produktu i nie używamy logo.
- **Podręczniki 3dfx** rozstrzygają wątpliwości co do interfejsu
  ([2.4](https://bitsavers.mirrorservice.org/components/3dfx/Glide_Reference_Manual_2.4_199707.pdf),
  [3.0](https://bitsavers.mirrorservice.org/components/3dfx/Glide_Reference_Manual_3.0_199806.pdf)).

**Czego nauczyły innych prawdziwe gry** (pomiary velocity9x):

- **Pamięć tekstur musi działać jak bajty, nie jak lista tekstur.** Carmageddon II wczytuje kilka tekstur
  pod ten sam adres i potem czyta je w innym formacie. Nasza pamięć 1:1 załatwia to sama.
- **Rozmiary tekstur trzeba liczyć dokładnie jak 3dfx.** Gra układa tekstury jedna za drugą według
  zwróconej liczby. Zero zamiast rozmiaru zepsuło w Carmageddon II całe menu.
- **Menu Diablo II** używa wyłącznie tekstur z paletą, a NFS II SE bufora W, mgły z tablicy, klucza
  koloru i linii. Pytania etapu V0 dotyczą więc prawdziwych gier.
- **Gry potrafią wyjść bez zamknięcia okna Glide,** więc tryb ekranu musi wrócić także wtedy.

## 6. Budowa

```text
gra ── glide.dll / glide2x.dll / glide3x.dll ──┐
                                               ├── wspólna warstwa układu ── listy komend ── CyberBlade XP
gra ── opengl32 ── tridgl.dll ─────────────────┘   (listy, właściciel silnika, bufory, Flip)
```

- **Warstwa układu** to `gl/hw.c` i `gl/crt9x.c`, kompilowane w `glide/` bez żadnej zmiany. Kilka wywołań
  do kodu ICD zastępuje `glide/chipglue.c`. Osobny katalog `chip/` okazał się zbędny, a ICD pozostał
  nietknięty.
- **`glide/` (nowy):** API 2.x z RetroGPU (stan, LFB, mgła, konwersje, `gu*`) oraz nasze części: zaplecze
  CyberBlade XP, tłumaczenie kombinerów na dwa stopnie, pamięć TMU 1:1, wejścia 3.x (`glide3.c`) i 2.1.1
  (`glide1.c`).
- **HAL bez zmian.** Protokół `owner` i bufory list wystarczą. Listy ma jeden proces naraz, tak jak dziś.
- **Stan nietłumaczalny** trafia do logu z pełnym opisem, jak licznik swrast w ICD. Dzięki temu nowa gra
  od razu pokazuje, czego brakuje.

## 7. Etapy

| Etap | Zakres | Kryterium |
| --- | --- | --- |
| **V0** Rozpoznanie (zrobione 23.12.2026) | Tecra: paleta P8 (dwa banki, filtr po odczycie palety), tryb W, tablica mgły, wyrównanie adresu tekstury, `KnownDLLs`, odmowa w `DllMain` | odpowiedź na każde pytanie z sekcji 2 i 3 |
| **V1** Wspólna warstwa (zrobione 23.12.2026) | `gl/hw.c` użyte bez zmian w `glide/` | ICD bez zmian, więc nie ma czego porównywać |
| **V2** Podstawa Glide 2.x (zrobione 23.12.2026) | start, okno, Clear, Swap, trójkąty, linie, Z, mieszanie, LFB | testy RetroGPU t01–t06, t08, t09, t14, t15, t18, t21 zgodne ze wzorcem |
| **V3** Tekstury i kombinery (zrobione 23.12.2026) | pamięć 1:1, palety, mipmapy, dwie jednostki | testy t10–t13, t19, t20, t24–t27; druga jednostka własnym testem t30 |
| **V4** Pierwsze gry (zrobione 23.12.2026) | bufor W, mgła, klucz koloru, gamma, rozdzielczości skalowane; drugi przebieg, jeśli gra go potrzebuje | testy t07, t16, t17, t22; trzy gry od menu do rozgrywki |
| **V5** Wybór silnika (zrobione 23.12.2026) | reguły z sekcji 3, zakładka, instalator | dema Half-Life i Quake 2 zostają przy naszym OpenGL, gra tylko z Glide działa bez ustawień |
| **V6** Glide 3.x i `glide.dll` (zrobione 23.12.2026) | tablice wierzchołków, konteksty, rozszerzenia Voodoo 3 | testy 3.x i jedna gra |
| **V7** DOS (24.12.2026) | `glide2x.ovl`: ta sama biblioteka z warstwą dla DOS-u | jedna gra DOS i czysty powrót do Windows |

- **Od V5 biblioteka jest w systemie,** więc skrypty testów wgrywają nową wersję do `SYSTEM\SELER`
  (`glide/tests/deploy.sh`), a kopia w katalogu gry nic nie zmienia.
- **Obrazy wzorcowe:** 50 gotowych z RetroGPU (emulowane Voodoo 1) i własne z maszyny „p2 400” w 86Box,
  która ma emulowane Voodoo 3 2000. 86Box służy tylko do porównań obrazu, a wszystko inne sprawdzamy na
  Tecrze. Testy RetroGPU są programami DOS-owymi, więc trzeba je przenieść do
  Win32.
- **V7 programuje układ wprost z DOS-u.** Druga droga, przekazywanie wywołań do Windows jak w dgVoodoo, okazała się
  niepotrzebna: układ rysuje bez sterownika Windows, a Windows wraca po grze bez restartu (sekcja 9).

**Kandydaci na gry testowe** (według [VOGONS](https://www.vogons.org/viewtopic.php?p=1124305), do
sprawdzenia): Need for Speed II SE, F-16 Multirole Fighter i MiG-29 Fulcrum jako gry tylko z Glide. Do
sprawdzenia reguł pierwszeństwa Diablo II i gra na silniku Unreal.

## 8. Ryzyka

| Ryzyko | Skutek | Co robimy |
| --- | --- | --- |
| Dwie różne palety naraz | po nich paletę trzeba ładować od nowa dla jednej tekstury | zaplecze pamięta stan banków ([08](08-rejestry-3d.md)) |
| Rzadkie stany kombinerów | drugi przebieg, wolniej, miejscami przybliżenie | log stanów z prawdziwych gier decyduje o kolejności |
| Błędy w przejętym kodzie RetroGPU | złe obrazy w grach spoza jego testów | testy zgodności na Tecrze i odtwarzanie zapisów z prawdziwych gier |
| Zmiana w `gl/hw.c` dla ICD psuje Glide albo odwrotnie | regresja w drugiej bibliotece | po zmianie `gl/hw.c` uruchomić też `glide/tests/run.sh` |
| Reguły wyboru mylą się dla jakiejś gry | zły silnik domyślny | przełącznik dla gry w zakładce |

## 9. Wyniki (24.12.2026)

Biblioteki powstają w `glide/` (`make -C glide` daje `glide2x.dll`, `glide3x.dll` i `glide.dll` w `build/`).

### Gry i dema

Wszystko w 640×480 (poza Surf) z ustawieniami domyślnymi i czekaniem na odświeżanie ekranu (60 Hz), jeśli program go chce.
fps to średnia z samej gry albo sceny, bez wczytywania.

| Program | Skąd Glide | fps | Klatka porównana z modelem Voodoo |
| --- | --- | ---: | --- |
| Need for Speed II SE Demo | tylko 3dfx | 39 | 0,04% innych pikseli |
| Carmageddon 2 Demo | osobny program `Carma2_3Dfx.exe` | 32 | 2,45%, tylko napisy i mapa, które gra pisze wprost do bufora |
| Uprising Demo | tylko 3dfx | 55–60 | zgodna poza kokpitem, który gra pisze wprost do bufora |
| Opposing Force Demo, `blast2` | `3dfxgl.dll` gry | 55 (klatki 100–500), 35 (całość) | 0,02% |
| Pandemonium Demo | tylko 3dfx, `glide.dll` | 42 | 0,04% |
| Slave Zero Demo | `glide3x.dll`, po włączeniu Glide dla tej gry | 69 | 0,06% |
| Diablo II Demo | `glide3x.dll`, po włączeniu Glide dla tej gry | 25, tyle samo przez DirectDraw | 0,01% |
| Donut (demo 3dfx) | wypukłości na dwóch TMU | 52 | 0,21% |
| Valley of Ra (demo 3dfx) | dwie tekstury, cienie | 36 | 2,4%, prawie samo logo 3dfx, które rysuje biblioteka |
| Wizard's Tower (demo 3dfx) | przezroczystość, mgła | 33 | 2,4%, logo jak wyżej |
| Kitty Hawk (demo 3dfx) | `glide3x.dll`, ok. 4200 trójkątów na klatkę | 22 | bez różnic |
| Surf (demo 3dfx), 1024×768 | osobne programy dla 2.x i 3.x | 46 w obu | 0,01% (wersja 3.x) |

- **Od menu do rozgrywki** przeszły Uprising (Single Player → Play Demo → Training 1; Quickstart w demie nic nie
  robi) i Carmageddon 2. Need for Speed II SE zaczyna od razu od wyścigu, a Opposing Force odtwarza nagranie.
- **Diablo II i Slave Zero** mają też Direct3D, więc Glide widzą dopiero po włączeniu (niżej).
- **Dema 3dfx** pochodzą z archiwum <https://3dfx.retropc.se/artwork.html>. Są przygotowane pod gammę 1,7 jak
  w Voodoo 1, a my zaczynamy od 1,3 jak Voodoo 3, więc wydają się ciemne. Jaśniej jest z `gamma=170`.
- **F-16 Multirole Fighter Demo** jest pobrany, ale nierozpakowany (stary format InstallShield).
- **Szwy na niebie** w Valley of Ra są w teksturze demo, tak samo wygląda model.

### Diablo II i Slave Zero: gry na Glide 3.x

Obie sprawdzone od menu do rozgrywki: w Diablo II obóz, wyjście na Blood Moor i walka, z mapą, deszczem i opcją
„Perspective”, w Slave Zero film, pierwszy poziom i strzelanie. Obraz jest poprawny, a układ ani razu nie wymagał
resetu.

Domyślnie Diablo II rysuje przez DirectDraw, a Slave Zero przez Direct3D, bo reguły z sekcji 3 ukrywają przed nimi
Glide. Po włączeniu gry na stronie „Glide” potrzebny jest jeszcze jeden krok, bo obie same pamiętają, którego
silnika używać:

| Gra | Programy do włączenia na stronie „Glide” | Potem |
| --- | --- | --- |
| Diablo II Demo | `Diablo II.exe` | uruchamiać z parametrem `-3dfx` |
| Slave Zero Demo | `EnumVidModes.exe` i `SlaveZero.exe` | raz uruchomić `EnumVidModes.exe`, który na nowo spisze tryby; gra sama wybierze Glide |

- **Diablo II: 25 fps to granica gry.** Przez DirectDraw jest tyle samo. Klatka ma ok. 7300 trójkątów. Test obrazu z dema (`D2VidTst.exe`)
  pokazuje „3dfx Glide”, ale jego wybór nic nie zmienia: demo zapisuje go w kluczu rejestru
  `Diablo II Shareware`, a gra czyta klucz `Diablo II`.
- **Slave Zero przez Direct3D**, czyli bez włączania Glide, też rysuje poprawnie, ale wolniej się wczytuje: od startu
  do pierwszej sceny mija ok. 34 s, a przez Glide 13 s. Na oryginalnym sterowniku (tryb `orig`) trwa to tyle samo.
  Główny wątek spędza ten czas w `DDRAW.DLL`, w zarządzaniu pamięcią karty (88% próbek).

### Glide 3.x i `glide.dll`

Trzy biblioteki mają wspólny rdzeń: stan, tekstury, kombinery i listy komend. Różnią się wejściem:

| Biblioteka | Co jest inne niż w 2.x | Plik |
| --- | --- | --- |
| `glide3x.dll` | układ pól wierzchołka ustala gra, są tablice wierzchołków, współrzędne przycinania i zapytania `grGet` | `glide/glide3.c` |
| `glide.dll` | inne otwieranie ekranu, przełączanie na obraz karty graficznej i stały wskaźnik do obrazu zamiast blokady | `glide/glide1.c` |

- **Wierzchołki 3.x** są przepisywane do układu z 2.x, więc dalej idą sprawdzoną drogą. Dzielenie przez w i
  przeliczenie na widok robi biblioteka, jak w sterowniku 3dfx.
- **Rozszerzenia** dla gier są takie jak w sterowniku Voodoo 3: zakres klucza koloru, klucz koloru w teksturze,
  powtarzanie z odbiciem, paleta 6666 i współrzędna mgły. Nie zgłaszamy `SURFACE` i `COMMAND_TRANSPORT`, które
  służą sterownikowi OpenGL od 3dfx (prawdopodobne).
- **Klucz koloru w teksturze** usuwa teksele z podanego zakresu przed filtrowaniem. Układ tego nie umie, więc taka
  tekstura dostaje kopię 8888 z wyzerowanymi tekselami.
- **Lista rozdzielczości** zawiera tylko tryby, które mieszczą się w 16 MB razem z pamięcią tekstur.
- **Stały wskaźnik do obrazu** gra bierze raz i pisze pod niego, kiedy chce. Wskazuje więc bufor w RAM wypełniony
  wzorkiem, a `grLfbEnd` przenosi na kartę piksele, które się od niego różnią. Piksel równy wzorkowi ginie, dlatego
  wzorek to jaskrawe fiolety, rzadkie w obrazach gier.

### Gry DOS-owe: `glide2x.ovl` (V7)

Stan z 24.12.2026: biblioteka rysuje na Tecrze w trybie MS-DOS. Obie gry testowe przechodzą od ekranu tytułowego
przez misję do wyjścia, a obrazy testów są takie same jak w Windows.

**Jak używać.** Skopiować `GLIDE2X.OVL` do katalogu gry w miejsce jej własnego pliku i uruchomić grę jak każdą inną, z
Windows. Do v0.2.8 włącznie trzeba było przejść do trybu MS-DOS; nadal można. Gry przywożą bibliotekę dla prawdziwej
karty Voodoo, która naszego układu nie zna. Ustawienia i log są te same co w Windows
(`GLIDE.INI`, `GLIDE.LOG`), ale reguły z sekcji 3 nie działają: kto podmienił plik, ten już wybrał.

**Budowa.** `glide/dos/` kompiluje te same pliki co `glide2x.dll`, a wymienia tylko to, co zależy od Windows:

| Plik | Zamiast | Co robi |
| --- | --- | --- |
| `hw.c` | `gl/hw.c` | szuka karty na PCI, włącza silnik, uruchamia listy komend ze zwykłej pamięci |
| `win.c` | `glide/win.c` | ustawia tryb VESA przez BIOS karty, dzieli jej pamięć, po grze oddaje poprzedni tryb z treścią |
| `w32.c`, `glue.c` | Win32 i biblioteka C | te same nazwy funkcji na DPMI i INT 21h |
| `vm.c` | – | okno DOS pod Windows: adresy fizyczne, bufory list i PCI (niżej) |
| `start.c`, `entry.S` | `DllMain` | start przy pierwszym wywołaniu; zamyka Glide, gdy gra wyjdzie bez `grSstWinClose` |

DLL z MinGW zamienia na moduł LE dla DOS/4GW `tools/pe2le.py`.

**Układ bez Windows (pewne, sprawdzone na Tecrze):**

- **Rejestry.** MMIO włącza odczyt SR0B, SR0E = 0x80, SR11 = 0x92 i CR39 bit 0. Porty VGA zwracają odtąd 0xFF, a te
  same rejestry są pod BAR1 + 0x3C4, 0x3CE i 0x3D4. Przed wywołaniem BIOS-u karty MMIO trzeba wyłączyć.
- **Silnik** włącza CR36 = 0x80. Przedtem wszystkie rejestry od 0x2100 w górę, także rejestry stanu, zwracają
  FFFFFFFF. Bezczynny silnik pokazuje w 0x2800 wartość 84AA8AFF, a po pracy 3D A4AA8AFF.
- **Listy komend** układ czyta wprost ze zwykłej pamięci, bez apertury AGP i GART-u (0x2368 = 0xA0001). Omija przy tym
  pamięć podręczną procesora: lista zapisana zwykłymi rozkazami nie wykonywała się, dopóki nie wypchnął jej `WBINVD`.
  Biblioteka czyści więc pamięć podręczną raz, a potem kopiuje listy zapisami `movntps`, które ją omijają.
- **Procesor bez SSE** (Pentium II, Celeron do 533 MHz) nie ma `movntps`. Biblioteka sprawdza to raz, przy starcie, i
  wtedy po każdej liście wykonuje `WBINVD` (niżej).
- **Reset silnika przy starcie** (od 28.12.2026). Po uruchomieniu komputera silnik 3D ma przypadkowy stan, którego nie
  ustawia żaden znany rejestr. W trybie Z trójkąty o zmiennej głębi rysowały wtedy same krawędzie i zapisywały głębię
  0, dopóki układu nie przestawił jakiś program 3D w Windows (co dokładnie, nie wiadomo). Zerowanie rejestrów i pełny zestaw wartości Direct3D nic
  nie dawały, pomógł reset z `gl/hang.c` (CR3A i CR36). Osobno trzeba wyzerować 0x2C1C i 0x2C20: układ dodaje je do Z
  mimo zgaszonego bitu 12 w 0x2C00. Tryb W działał i przedtem.
  Pewne: zaraz po włączeniu Tecry poprzednia biblioteka myliła w t06 22–30% pikseli i nie przechodziła t43, a nowa
  zgadza się ze wzorcem co do piksela. Zwykły restart błędu nie przywraca, trzeba wyłączyć zasilanie. Czy OpenGL i
  Glide w Windows są na to odporne jako pierwszy program 3D po włączeniu, nie sprawdzono.
- **Rysowanie.** Prostokąt 2D, trójkąt z Z i teksturą oraz przełączenie bufora przez 0x216C działają jak w Windows.
- **Wiersz obrazu.** BIOS karty przyjmuje w trybach VESA długość wiersza 2048 bajtów (funkcja 4F06), czyli taką jak w
  Voodoo. Biblioteka jej używa, bo gry DOS-owe nie zawsze pytają o nią przy blokadzie obrazu.
- **Zapis łączony (write combining).** Po wyjściu z Windows zostają jego ustawienia: MTRR3 obejmuje całą pamięć karty
  (FC000000, 16 MB). Jak jest po starcie komputera prosto do DOS-u, nie sprawdzone.
- **Powrót.** Po skończonej liście 0x2368 = 0, 0x216C = 0x04000000, MMIO wyłączone i tryb tekstowy z BIOS-u. Biblioteka
  gasi też tablicę gammy (SR99 bit 0), której BIOS karty nie rusza: gra rysująca potem menu w 16 bpp przez VESA miałaby
  złe barwy.
- **Powrót do Windows** działa, także po długiej sesji testów i gier. Nie udał się raz, za pierwszym razem: ekran został
  czarny, choć sieć Windows odpowiadała. Powtórzona ta sama sesja i wszystkie następne powroty się udały. Winna była
  najpewniej klawiatura rozstrojona klawiszami z sieci, a nie biblioteka ([05](05-testy-na-tecrze.md)).

**Czego wymaga DOS/4GW (pewne):** nazw `_GRSSTWINOPEN@28` wielkimi literami, jednego płaskiego obiektu, zerowania `.bss`
we własnym zakresie i wyłączenia wyjątków koprocesora, które Watcom zostawia włączone. W trybie MS-DOS biblioteka
potrzebuje też pierścienia 0 bez stronicowania (bez EMM386) i co najmniej Pentium II, a pod Windows procesora z SSE.

**W oknie DOS pod Windows 98 (28.12.2026).** Gra zajmuje cały ekran i rysuje układem tak samo jak w trybie MS-DOS.
Program działa wtedy w pierścieniu 3, w pamięci stronicowanej, więc kilka rzeczy załatwia inaczej (pewne, sprawdzone
na Tecrze):

- **Kto rządzi kartą.** Tryb VESA ustawiony przez grę daje jej cały ekran, a sterownik Windows wyłącza przy tym swoje
  MMIO. Biblioteka czeka, aż rejestry zamilkną (FFFFFFFF), i dopiero wtedy włącza silnik. Gdy po 2 s nadal odpowiadają,
  nie rusza karty.
- **Adresy fizyczne list** podaje VDS (INT 4Bh, funkcja 8105h), ta sama usługa, z której korzystają sterowniki dźwięku.
  Pamięć jest pocięta na strony po 4 KB. Biblioteka przypina 2 MB i wybiera z nich strony, które fizycznie leżą obok
  siebie: na dwa bufory list wychodziło dotąd od 44 do 128 KB na każdy.
- **Pamięć podręczna.** `WBINVD` działa tylko w pierścieniu 0. Przed pierwszą listą biblioteka wypycha więc bufory przez
  dwukrotne zapisanie większego obszaru, a potem kopiuje listy przez `movntps`. Bez SSE nie ma jak tego zrobić, dlatego
  na Pentium II pod Windows gra dostaje „brak karty” i zostaje tryb MS-DOS.
- **Oddanie karty.** Rejestry, które ustawia też sterownik Windows, wracają do dawnych wartości przed wyłączeniem MMIO.
  Resztę odtwarza sterownik, gdy ekran wraca do pulpitu.

| Próba pod Windows | Wynik |
| --- | --- |
| testy t01–t22, t24–t27, t30–t39, t41–t43 | zgodne ze wzorcami poza celową różnicą `t22_d`; 30 obrazów z t01–t16 co do bajtu jak w trybie MS-DOS |
| losowe podmiany tekstur (t40), 14–25 s | układ ani razu nie stanął |
| trójkąty po 4 piksele, bez tekstury | 985 tys./s (tryb MS-DOS: 999) |
| trójkąty po 16 pikseli z teksturą | 469 tys./s (475) |
| trójkąty po 64 piksele z teksturą | 85,3 tys./s (85,9) |
| po 64 piksele z teksturą i mieszaniem | 53,0 tys./s (53,4) |
| Grand Theft Auto, demo 3dfx z 1997 roku | menu, miasto, jazda i wyjście; 512×384 na ekranie 640×480, 22–23 fps |
| Extreme Assault | menu, misja i wyjście; 27,5 fps |
| Archimedean Dynasty | działa (sprawdził użytkownik, bez pomiaru) |
| Direct3D i OpenGL po grze DOS-owej | `EMPTYTST`: zero różnych pikseli; Quake 3 62,6 fps, przedtem 62,8 |

W GTA układ prawie nigdy nie kazał na siebie czekać (raz na 15,7 tys. list), więc to nie on wyznacza te 22–23 klatki. Co je
wyznacza i ile gra ma w trybie MS-DOS, nie sprawdzono.

**Alt+Tab z gry DOS-owej nie działa.** Windows 98 nie przełącza programów DOS-owych w trybach VESA. Mały program
testowy bez Glide zachowuje się tak samo: Windows pokazuje komunikat, że aplikacja graficzna nie może działać
w oknie, i zostawia ją na ekranie. Alt+Tab, Ctrl+Esc i Alt+Enter wciśnięte w trakcie t40 niczego nie zepsuły. Ctrl+Alt+Del nie sprawdzono.
Powiadomień o zabraniu ekranu (INT 2Fh, 4001h i 4002h) Windows w trakcie rysowania nie wysłał ani razu, więc biblioteka
ich nie obsługuje.

Po próbach z tym komunikatem Tecra raz zawisła, gdy kilka takich okien zostało zamkniętych naraz z Maca. Glide wtedy
nie działało, a przyczyny nie ustalono.

**Pentium II (28.12.2026).** Na Pentium III nic się nie zmieniło, bo listy kopiuje ten sam kod. `sse=0` w `GLIDE.INI`
wymusza drogę dla Pentium II także na nowszym procesorze i tak ją zmierzono (Pentium III 847 MHz, trójkąty z testu t23):

| Próba | `movntps` | `WBINVD` |
| --- | --- | --- |
| przepisanie listy 18 KB | 29 µs | 152 µs |
| trójkąty po 4 piksele, bez tekstury | 999 tys./s | 647 tys./s |
| trójkąty po 16 pikseli z teksturą | 475 tys./s | 350 tys./s |
| trójkąty po 64 piksele z teksturą | 85,9 tys./s | 85,3 tys./s |
| po 64 piksele z teksturą i mieszaniem | 53,4 tys./s | 53,2 tys./s |
| Archimedean Dynasty, średnia klatka | 6,6 ms | 8,1 ms |
| Extreme Assault, start i pierwsza misja | 25,2 fps | 24,8 fps |

Prawie cały koszt `WBINVD` to ponowne wczytywanie danych do pamięci podręcznej. Wyłączenie jej na czas kopiowania
(CR0 bit 30) było trzy razy wolniejsze (471 µs). Obrazy testów t01–t22, t24–t27, t30–t39 i t41–t43 są w obu trybach identyczne,
a t40 przez minutę nie zatrzymał układu. W emulatorze biblioteka działa też na procesorze bez SSE (`emu.py start
pentium2`). Na prawdziwym Pentium II nikt jej nie uruchomił.

**Wyniki na Tecrze** (tryb MS-DOS, 640×480, `glide/dos/run.sh`):

| Próba | Wynik |
| --- | --- |
| testy t01–t22, t24–t27, t30–t39 | zgodne ze wzorcami poza celową różnicą `t22_d`; z 83 obrazów 81 co do bitu jak z biblioteki dla Windows, dwa z t18 różnią się o 1 i 4 piksele (wzorek blokady, niżej) |
| nowe testy t41–t43 (niżej) | zero różnych pikseli |
| losowe podmiany tekstur (t40), dwie minuty | 185 tys. podmian, układ ani razu nie stanął |
| Extreme Assault, demo | tytuł, menu, odprawa, misja, wyjście przez menu; 30 fps, tyle narzuca sama gra |
| Archimedean Dynasty, demo z łatką 3dfx | menu, odprawa, walka, wyjście z kodem 0; 120–137 fps; może stanąć sama (niżej) |
| zamknięcie gry w trakcie misji (`dos.py kill`) | wraca tryb tekstowy, następny program działa |

**Archimedean Dynasty staje czasem na ciemnym ekranie** między menu a misją (na Tecrze zdarzyło się to dwa razy).
Czeka wtedy bez końca na potwierdzenie z klawiatury, które na tym laptopie potrafi zginąć. Biblioteka nie ma na to
wpływu, bo gra w tej chwili z niej nie korzysta. Pomaga naciśnięcie Num Lock ([05](05-testy-na-tecrze.md)).

**Czego nauczyły gry DOS-owe.** Trzymają się nawyków, które na Voodoo działają, choć podręcznik Glide ich nie obiecuje.
Poprawki są we wspólnych plikach, więc dotyczą też Windows.

- **Odczyt głębi w trakcie klatki.** Extreme Assault pyta tak kilkanaście razy na klatkę, czy światło jest zasłonięte,
  i za każdym razem czyta parę pikseli. Bufor W trzymamy odwrócony, więc blokada kopiowała go całego procesorem: 54 ms,
  razem 1 fps w kokpicie. Teraz przepisuje go układ jedną kopią z negacją do osobnego bufora, który służy, dopóki
  głębia się nie zmieni (t41). Wynik jest o 1 mniejszy od dokładnego kodu.
- **Blokada trzymana przez wiele klatek.** Ta sama gra bierze wskaźnik do tylnego bufora raz i pisze przez niego menu,
  ramki i przyrządy, nigdy go nie oddając. Ekrany 2D były przez to czarne. Teraz to, co gra wpisała, idzie na kartę
  przy każdej zamianie buforów i przed pierwszym trójkątem klatki, a adres zostaje ważny, także gdy gra pisze już po
  odblokowaniu (t42). Blokada do odczytu nie kończy blokady do zapisu.
- **Adres w pamięci karty** gra DOS-owa dostaje dopiero po trzech blokadach oddanych przed zamianą buforów. Wcześniej
  pisze do bufora pośredniego, bo tylko on zachowuje kolejność z trójkątami, gdy blokada trwa dłużej.
- **Zmiana trybu głębi z Z na W w trakcie klatki.** Voodoo porównuje same kody, więc przepisujemy wtedy bufor w miejscu
  (t43, ok. 2 ms). Archimedean Dynasty robi to raz na starcie, a z gier dla Windows żadna.

Wzorek w buforze pośrednim to teraz same jaskrawe fiolety. Piksel gry równy wzorkowi ginie, a losowe kolory trafiały się
w każdym pełnoekranowym obrazie po kilka razy.

**Profil.** `make -C glide/dos prof` buduje bibliotekę, która liczy wywołania i czas każdej funkcji Glide, a
`glide/dos/prof.py` czyta te liczniki z Maca w trakcie gry.

**Emulator** (`tools/tecra/dos/emu.py`, `make -C glide/dos fake`) ma w miejscu układu atrapę, która przyjmuje listy, ale
ich nie rysuje. Służy do sprawdzania ładowania, menu i wyjścia, zanim program trafi na Tecrę. Sprawdzone tam także:

| Próba | Wynik |
| --- | --- |
| gra kończy się z otwartym oknem Glide | tryb tekstowy i jego treść wracają |
| brak układu | biblioteka zgłasza brak karty, gra kończy się sama |
| układ staje w trakcie rysowania | po 1 s reset silnika i rysowanie idzie dalej |
| układ staje, a reset nie pomaga | po trzech próbach biblioteka przestaje czekać; obrazu nie ma, ale program kończy się normalnie |

**Niesprawdzone:** tryb MS-DOS na samej Tecrze po dodaniu obsługi okna DOS (w emulatorze t01, t03 i t13 przechodzą na
Pentium III i na Pentium II), start komputera prosto do DOS-u (bez Windows przedtem), prawdziwy Pentium II i reset silnika po
prawdziwym zawieszeniu w DOS-ie (na bezczynnym układzie działa). Klatkę kończy tu procesor, który czeka na układ, więc nie liczy w tym czasie następnej.

Program testowy uruchamia wolny extender [DOS/32A](https://github.com/amindlost/dos32a), bo zwykły `DOS4GW.EXE` odmawia
programom spoza kompilatora Watcom. Nie ma go w repozytorium.

### Testy zgodności

`glide/tests/run.sh [-p] NAZWA tNN...` uruchamia testy RetroGPU i własne w jednym procesie i porównuje
obrazy. Wyniki trafiają do `work/results/glide/NAZWA/`. Test t23 to pomiar czasu dla DOS-u i w Windows nie działa.

| Zakres | Wynik na Tecrze |
| --- | --- |
| 50 obrazów z emulowanego Voodoo 1 (t01–t22, t24–t27) | 49 zgodnych; `t22_d` różni się celowo (niżej) |
| dwie jednostki tekstur (t30, wzorzec liczony ze wzorów podręcznika) | 16 kombinerów w 3 widokach, wszystkie zgodne |
| filtr trójliniowy z poziomami w dwóch TMU (t31) | płynne przejścia, ocena na oko |
| rozciąganie 512×384, 320×240 i 640×400 do 640×480 (t32) | cały obraz, ramki na brzegach |
| czyszczenie tła pod kokpitem (t33): bufor W, bufor Z i `oow` = 65536 | zgodne z rysowaniem zwykłą drogą (najwyżej 2 piksele różnicy) |
| śmieci w nieużywanych polach wierzchołka (t34) | ten sam obraz co z zerami |
| dwie tekstury i kolor, czyli trzeci stopień (t35) | zgodne ze wzorami |
| test alfa na filtrowanej teksturze (t36) | 22 warunki × 10 formatów i filtrów, wszystkie zgodne |
| dwa bufory gry przy trzech w karcie (t37) | po 90 losowych klatkach oba bufory co do bitu jak w modelu |
| podmiana tekstury tuż przed użyciem (t38) | 415 podmian do 128 KB, bez błędu |
| skrajne współrzędne wierzchołków: NaN, nieskończoność, 0, 10³⁰ (t39) | 792 próby, układ ani razu nie stanął |
| losowe podmiany tekstur, palet i pikseli (t40), pięć przebiegów po 100 s | 2,07 mln podmian, układ ani razu nie stanął |
| odczyt bufora głębi przez blokadę po każdej zmianie głębi (t41) | jak `grLfbReadRegion`, najwyżej o 1 |
| blokada do zapisu trzymana przez zamiany buforów, z trójkątami pomiędzy, i zapis po odblokowaniu (t42) | co do piksela to, co wpisała gra |
| zmiana trybu głębi Z i W na zapełnionym buforze (t43) | porównania i kody jak na Voodoo |
| sceny t01–t22, t24–t27, t30–t36 przez `glide3x.dll`, osobno we współrzędnych okna i przycinania | po 59 obrazów, zgodne poza celową różnicą `t22_d` |
| te same sceny przez `glide.dll` | 59 obrazów, tak samo |
| własne testy 3.x (t50–t58): tablice i odrzucanie ścian, każde rozszerzenie, współrzędne przycinania, zapytania, zapis stanu | wszystkie zgodne |
| własne testy 2.1.1 (t60–t64): stały wskaźnik do zapisu i odczytu, obejście potoku, przełączanie obrazu | wszystkie zgodne |
| programy testowe 3dfx (zestawy diagnostyczne Glide 2.x i 3.x) | z 33 wspólnych scen 24 są identyczne, a jedna różni się w 0,02% pikseli; w 8 co innego rysują same programy (niżej); test 36 otwiera wszystkie 60 kombinacji trybu i buforów |
| awaria gry i wyjście bez zamknięcia okna (x01, x02) | następne testy działają bez restartu |

**Świadome odstępstwa od Voodoo 1:**

- gamma początkowa 1,3 jak w sterowniku Voodoo 3, a nie 1,7 (`t22_d`),
- mgła ze współrzędnej Z działa jak w sterowniku Voodoo 3; Voodoo 1 jej nie liczy (dolna część `t17_0`),
- krawędzie trójkątów w `t04`: różnica w 0,08% pikseli, wszystkie najwyżej 1/16 piksela od krawędzi.

**Programy testowe 3dfx** pochodzą z tego samego [archiwum](https://3dfx.retropc.se/) co dema i nie ma ich w
repozytorium. `glide/tests/sdk.sh` uruchamia je na Tecrze, a `sdkcmp.py` porównuje obrazy z obu wersji Glide.
W ośmiu parach różnią się same programy: testy 09, 19, 26 i 31 mają inne napisy, 32 pokazuje inną scenę, 24 w wersji
2.x zaokrągla współrzędne do 1/16 piksela, 28 zaczyna wielokąt od innego wierzchołka, a 30 w wersji 3.x czyta
składowe koloru z niewłaściwego miejsca wierzchołka.

**Klatka z prawdziwej gry.** Opcja `trace=N` zapisuje klatkę N (stan, trójkąty, tekstury) do
`C:\TRIDTEST\GLTRACE.BIN`, a `glide/tests/voodoo.py` rysuje ją na Macu według wzorów Voodoo i porównuje z naszym
zrzutem. Widać wtedy, czy obraz jest zły, czy gra tak wygląda. Para plików powstaje z `trace=N shot=N+1`. Model
nie zna pikseli pisanych wprost do bufora.

### Czego nauczyły testy (wszystko pewne)

- **Kolejność w Glide.** Po otwarciu okna tekstury są obcinane (`CLAMP`), a współrzędne działają dopiero po
  `grTexCombine`.
- **Mgła z tablicy** jest odcinkami liniowa względem 1/w, a 1/w jest liniowe na ekranie. Trójkąt przecięty na
  granicach odcinków ma więc mgłę jak na Voodoo. Granice są wspólne dla wszystkich trójkątów, dlatego
  sąsiednie nie rozchodzą się na krawędzi.
- **Powtarzanie tekstury.** Od 2048 powtórzeń (512 jeszcze działa) układ gubi współrzędne. Od 16 powtórzeń
  odejmujemy całe wielokrotności.
- **Iloczyn dwóch wartości z wierzchołków** (np. kolor razy alfa) musi policzyć układ, bo na wierzchołkach
  wychodzi liniowy.
- **Tryby `*_COMPARE_TO_BIAS`** porównują z buforem stałą, a zapisują prawdziwą głębię piksela. Gry czyszczą
  tak tło pod narysowanym wcześniej kokpitem. Układ ma jedną wartość do obu celów, więc rysujemy dwa razy:
  kolor ze stałą głębią bez zapisu, potem samą głębię. W drugim kroku bufor głębi jest też teksturą 565,
  a klucz koloru chroni piksele kokpitu.
- **Licznik 1/w** w Voodoo ma 16 bitów części całkowitej. `oow` = 65536 zawija się do zera, czyli do
  najdalszej głębi, i tak właśnie czyści tło Uprising. Bez zawijania tło zasłaniało cały świat.
- **Filtr układu zaniża alfę** o 1–2 z 255 ([08](08-rejestry-3d.md)). Test „alfa równa 255” odrzucał przez to
  prawie całe drzewa w Uprising. Próg jest teraz przesunięty o tę stratę.

### Trzy stopnie Voodoo na dwóch stopniach układu

Suma, różnica i mieszanie dwóch tekstur razy kolor wierzchołka wymagają trzech działań, a układ ma dwa.
Gdy pozwala na to mieszanie, kolor domnaża drugie przejście po tych samych trójkątach (`g2_cb_post` w
`glide/cb.c`). Tak działa mapowanie wypukłości w demie Donut. Pozostałe przypadki rysujemy w przybliżeniu i
zapisujemy w logu; w sprawdzonych grach żaden nie wystąpił. Pomijane są `grTexDetailControl` (używa go
Carmageddon 2) i wygładzanie krawędzi.

### Szybkość

**Trzeci bufor.** Z dwoma buforami klatka dłuższa niż odświeżenie ekranu czeka na następne, więc 24 ms
robi się 33 ms. Gra, która prosi o dwa bufory, dostaje teraz trzy, jeśli starcza pamięci karty (`bufs=2` to
wyłącza). Dalej widzi dwa: po zamianie w tylnym leży jej poprzednia klatka, skopiowana przez układ, chyba że
gra najpierw czyści cały ekran.

| Gra | dwa bufory | trzy bufory |
| --- | ---: | ---: |
| Need for Speed II SE | 28,6 | 40,4 |
| Opposing Force, `blast2`, klatki 100–500 | 39,4 | 53,8 (55,2 po usunięciu zawieszeń, niżej) |
| Valley of Ra | 30 | 36 |
| Carmageddon 2 | 28,1 | 32,1 |

Kopię robi silnik 3D, w 640×480 w ok. 1,9 ms.

**Krok listy.** Uruchomienie listy kosztuje procesor ok. 10 µs. Carmageddon 2 uruchamiał ich ok. 380 na klatkę i
miał 21,6 fps. Krok rośnie teraz od 1 do 16 KB, gdy układ stoi, i wraca do 1 KB, gdy pracuje: ok. 30 list na
klatkę i 28,1 fps z dwoma buforami.

**Zapas na stan.** Był większy niż krok listy, więc lista startowała przy pracującym układzie i procesor na
niego czekał, w Opposing Force ok. 44 razy na klatkę. Po poprawce 40,1 fps zamiast 30,0.

### Zawieszenia układu i ich przyczyna

Po naprawie świata Uprising zatrzymywał układ w pierwszych klatkach misji, a z nim cały system. Pierwsza poprawka
(nowa lista przed każdą kopią tekstury) pomogła tej grze, ale całe `blast2` w Opposing Force stanęło w klatce 1102.
Zapisy obu zatrzymanych list (`glide/hang.c`, `glide/tests/hangdec.py`) dały się odtwarzać w pętli i skracać
słowo po słowie (`glide/replay.c`, `glide/tests/replay.sh`).

**Przyczyna pierwsza: trójkąt po operacjach 2D (pewna).** Pierwszy trójkąt po operacji 2D (kopii albo
wypełnieniu) układ wstrzymuje, dopóki silnik 2D ma coś w kolejce. Zapisów rejestrów, które idą za tym trójkątem,
już nie wstrzymuje. Trójkąt rysuje się więc ze stanem przeznaczonym dla następnych. Zwykle wychodzi z tego zły
obraz, a przy włączeniu drugiej jednostki tekstur (0x2D00 bit 7) układ staje.

| Lista | Bez ochrony | Trójkąt poza ekranem po kopiach |
| --- | ---: | ---: |
| Uprising: 19 kopii tekstur między trójkątami | 11 zawieszeń na 45 | 0 na 2000 |
| Opposing Force: 12 kopii, potem przepisanie klatki | 21 zawieszeń na 21 | 0 na 4000 |
| losowe podmiany tekstur przez 20 s (t40) | 5 zawieszeń | 0 |
| 12 małych kopii i jeden trójkąt (`rsyn`) | zły obraz 60 na 60 | 0 na 100 |

- **Liczy się liczba operacji, nie ich rozmiar.** Jedna zajmuje układowi ok. 1,5 µs, a w kolejce czekają najwyżej
  dwie. Po jednej kopii błędu nie było, po dwóch zdarza się (2 na 60), po dwunastu jest zawsze. Gdy układ ma jeszcze
  zaległe trójkąty, na które kopia czeka, wystarcza jedna (test OpenGL, [07](07-opengl.md)).
- **Sama przerwa też pomaga:** 64 puste słowa listy usuwają zawieszenia, ale nie wszystkie błędy obrazu, a 128
  usuwa oba.
- **Kolejność w drugą stronę jest zachowana.** Kopia i wypełnienie czekają na wcześniejsze trójkąty z tej
  samej listy, więc obraz jest dobry. Układ potrafi przy tym jednak stanąć (niżej).

**Przyczyna druga: operacja 2D prosto za trójkątem (pewna).** Test t40 puszczony na minutę i dłużej stawał jeszcze
raz na ok. 240 tysięcy podmian. Zapisana lista odtwarzana w pętli nie stawała ani razu, dopóki procesor nie pisał w
tym czasie do pamięci karty, tak jak przy wkładaniu nowych tekstur do bufora pośredniego. Układ stoi wtedy na drugiej
kopii z grupy, a 3D czeka na 2D. Po skróceniu listy do krytycznego miejsca:

| Między ostatnim trójkątem a pierwszą kopią (procesor pisze do pamięci karty) | Zawieszenia |
| --- | ---: |
| nic | 25 na 5600 list |
| 8–128 pustych słów | 44 na 4900 |
| pusta kopia 1×1 | 5 na 1960 |
| koniec listy | 0 na 980 |
| trójkąt poza ekranem | 0 na 433 100 |

- Potrzebne są wszystkie trzy składniki. Same trójkąty, same kopie i same wypełnienia nie stają (po 3620 list), a
  procesor piszący do pamięci AGP zamiast do karty też nic nie psuje (0 na 2,2 mln grup kopii).
- PCI retry karty ([33](33-plan-d3d.md)) nie ma znaczenia: układ staje przy włączonym i wyłączonym.

**Poprawka.** Każda grupa operacji 2D dostaje z obu stron trójkąt za prawą krawędzią okna obcinania: przed nią ze
stanem ostatniego trójkąta (`room_2d` w `glide/cb.c`), po niej ze stanem następnego (`settle`). Nic nie rysuje,
zajmuje do 34 słów i nie zależy od czasu. Z tą poprawką t40 przeszedł pięć przebiegów po 100 s, razem 2,07 mln
podmian, i układ ani razu nie stanął. Szybkość gier się nie zmieniła.

Kopie trafiają teraz do bieżącej listy, bez jej kończenia, i bez dwóch pustych kopii 1×1, które dopisuje oryginalny
sterownik. Całe `blast2` potrzebuje 17 list na klatkę zamiast 212 w pierwszej wersji i ma 35,0 fps zamiast 23,9.

**Reset po zawieszeniu.** Gdy lista nie skończy się w sekundę, biblioteka zapisuje ją do
`C:\TRIDTEST\GLHANG.BIN` i resetuje silnik (kolejność w [03](03-analiza-sterownika-win98.md)). Reset nie bierze
Win16Mutex: w Opposing Force czekał na nią bez końca, bo trzymał ją Windows, który sam czekał na ten układ.
W teście t40 bez poprawki reset zadziałał 5 razy na 5 i obraz na końcu był poprawny. Reset idzie dwa razy z przerwą
2 ms: po jednym resztka starej listy zatrzymywała układ jeszcze raz (11 razy na 15), po dwóch ani razu na 44.

Sam wątek gry też może wtedy stać: jego operacja GDI albo wywołanie USER czeka razem z Windows. Pilnuje więc osobny
wątek (`g2_watch` w `glide/hang.c`), który resetuje układ po 2 s. Używa tylko wywołań, które nie potrzebują
Win16Mutex (sprawdzone na Tecrze). W próbie wątek gry rysował przez GDI przy zatrzymanym układzie: 14 zawieszeń,
14 udanych resetów, system działał dalej.

**ICD OpenGL miał te same dwie przyczyny (pewne, 24.12.2026)** i jeszcze jedną: po kopii do tekstury, której rejestry się
nie zmieniły, układ czytał starą treść z pamięci podręcznej. W Glide tego nie było, bo biblioteka po podmianie zawsze
zapisuje rejestry od nowa (`g2_cb_tex_changed`). Poprawka w ICD jest opcją `sync2d`, domyślnie włączoną; dowody, gry i
pomiary w [07](07-opengl.md), sekcja „Podmiany tekstur w trakcie klatki: `sync2d`”.

### Opcje

`C:\TRIDTEST\GLIDE.INI`, sekcja `[glide]`:

| Opcja | Domyślnie | Znaczenie |
| --- | ---: | --- |
| `log` | 0 | log w `C:\TRIDTEST\GLIDE.LOG`, a gdy ten plik jest zajęty, w `GLIDE3.LOG` |
| `dither` | 0 | rozpraszanie według gry |
| `vsync` | 1 | czekanie na odświeżanie według gry; 0 wyłącza |
| `bufs` | 3 | trzeci bufor także dla gry, która chce dwóch; 2 wyłącza |
| `gamma` | 130 | początkowa gamma razy 100; bez wpisu liczą się też zmienne sterownika 3dfx: `SST_GAMMA`, `SST_RGAMMA`, `SST_GGAMMA`, `SST_BGAMMA` |
| `lazyfinish` | 1 | procesor nie czeka na układ przy zamianie buforów |
| `listmax` | 16 | największy krok listy w KB |
| `scale` | 0 | 1: tryby mniejsze niż 640×480 zawsze rozciągane |
| `tmus` | 2 | zgłaszana liczba jednostek tekstur |
| `rules` | 1 | kto widzi Glide: 1 według plików gry, 0 wszyscy, 2 nikt (sekcja 3) |
| `shot` | 0 | diagnostyka: co N-ta klatka do pliku |
| `stop`, `from` | 0, 100 | diagnostyka: koniec gry po klatce `stop`, w logu fps od klatki `from` |
| `trace` | 0 | diagnostyka: klatka N do `GLTRACE.BIN` dla `voodoo.py` |
| `sse` | 1 | tylko gry DOS-owe: 0 kopiuje listy komend jak na procesorze bez SSE (wolniej, do prób; pod Windows gra dostaje wtedy „brak karty”) |
| `windows` | 1 | tylko gry DOS-owe: 0 wyłącza pracę w oknie DOS pod Windows, zostaje tryb MS-DOS |
| `replay`, `rmode`, `rscan`, `rsyn` i inne | 0 | diagnostyka: odtwarzanie i skracanie zapisanej listy, opis w `glide/replay.c` (`tests/replay.sh`) |

### Sterowanie grą z Maca

`glide/tests/game.sh` uruchamia dowolną grę z naszą biblioteką, a kroki w `STEER` prowadzą ją przez menu (opis w
`glide/tests/steer.c`). Gry czytają klawiaturę przez DirectInput, który w Windows 98 nie widzi `keybd_event`.
Klawisze naciska więc własny mały VxD (`glide/tests/keyinj.s`) usługą `VKD_Force_Keys`. Zrzuty pochodzą z
bufora widocznego na ekranie, a gra na ten czas staje. W Uprising klawisze ruszają pojazdem; mysz w grze zostaje
do sprawdzenia ręcznie.

`STEER` zamyka program po ostatnim kroku, więc nadaje się do pomiarów. Instalatory i wszystko, co może o coś
zapytać, prowadzi `tools/tecra/desk.py` ([05](05-testy-na-tecrze.md)): pokazuje okna z treścią i ekran, a program
działa dalej.

### Co zostaje

- V7: próba po starcie komputera prosto do DOS-u.
- `grTexDetailControl` (tekstura szczegółów) dla Carmageddon 2 i Kitty Hawk.
- F-16 Multirole Fighter Demo jako kolejna gra tylko z Glide.
