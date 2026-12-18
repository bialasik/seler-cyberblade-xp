# OpenGL na CyberBlade XP. Co skróci ciężką klatkę i co opłaca się robić w Mesie

16.12.2026 · Tecra 8200, 9910 rev. 63h, Windows 98 SE. Analiza statyczna
źródeł, listingów i wcześniej zapisanych danych. Bez nowych uruchomień
sterownika, symulacji ani pomiarów. Uzupełnienie [architektury całego
sterownika](13-architektura-i-wydajnosc.md) i [wyników G5](09-wydajnosc-opengl-16bpp.md).

**Zostawiłbym Mesę 7.8.2 i zmienił dwa miejsca w ICD.** Przed TNL warto
wykorzystać ponownie pozycje wierzchołków. Po TNL warto rozpoznawać, kiedy
duża część ekranu na pewno nie wymaga pracy. Pierwsze pomaga przy wielu
modelach, małych partiach i kolejnych przebiegach materiału. Drugie ma
większą szansę skrócić skoki do 80–96 ms. Oba rozwiązania mogą działać bez
znajomości nazw gry, tekstur i numerów klatek.

| Cel | Pierwsza inwestycja | Czego obecnie brakuje do decyzji o włączeniu |
|---|---|---|
| Najwolniejsze klatki w 1024×768 | Duże warstwy z mieszaniem. Pozostawić oryginalne wierzchołki i ograniczyć rasteryzację prostokątami | Koszt dodatkowych pakietów, zgodność próbek na brzegach i rzeczywisty zasięg filtracji |
| Średnia w 1024×768 | Tło na wartości Clear, praca pomiędzy przebiegami EQUAL, lokalność odczytów świata | Pole po obecnym sortowaniu i obcinaniu, koszt odczytu Z w konkretnym stanie |
| Dużo geometrii, niskie rozdzielczości | Pamięć pozycji w ramach jednej blokady CVA, rzadsza walidacja materiału | Liczba trafień przed TNL, czas aktywnej pracy CPU, zgodność obcinania |
| Gry 2D i programy w oknie | Wersjonowanie zasobów, mniej przejść VRAM → CPU, krótkie partie bez oczekiwania | Rozkład przyczyn przejść do swrast, Lock i synchronizacji |

## 1. Ile czasu naprawdę trzeba odzyskać

Quake III Arena Demo 1.11, `demo001`, 1024×768, RGB565/Z16, pełny ekran,
`dither=0`, `r_picmip 1`, mapy światła, światła i cząstki. Rozdzielam
dwa punkty wyjścia, bo [glFinish](https://learn.microsoft.com/en-us/windows/win32/opengl/glfinish)
wymaga zakończenia wcześniejszych operacji. `hwtri_finish` w trybie
`lazyfinish=1` tego nie zapewnia.

| Wcześniejszy przebieg | ms na klatkę lub odstęp | Brak do 35 fps (28,57 ms) |
|---|---:|---:|
| Zwykłe Finish, bez Flipa, 23,4 fps | ok. 42,74 | 14,17 |
| Zwykłe Finish, Flip, 23,8 fps | ok. 42,02 | 13,45 |
| `goal35-exit`, Flip i lazyfinish | 36,70 | 8,13 |
| `q35-front`, dodatkowo frontsort | 35,86 | 7,29 |
| `q35-aclip`, dodatkowo alphaclip | 35,48 | 6,91 |

Pierwsze dwa wiersze są przeliczeniem zaokrąglonych FPS z wcześniejszej
serii. Dalej używam dokładnych sum 1345 odstępów. To różne wersje ICD.
`frontsort` i `alphaclip` są eksperymentalne. W porównaniu próbek gry
z włączonym i wyłączonym obcinaniem alfa było 147 różnic, w tym 82 poza
lewym górnym obszarem. Test obrazów GLBENCH z nie uruchomił obcinania alfa.
**28,2 fps nie jest potwierdzonym wynikiem z pełną zgodnością.**

W ostatnim przebiegu potrzeba skrócić 47,725 s do 38,429 s. Nawet gdyby
każdy z 68 najdłuższych odstępów skrócić do 28,57 ms, odzyskalibyśmy
2,76 s z potrzebnych 9,30 s. Sześć najdłuższych to zaledwie 0,41 s
możliwego zysku przy takim założeniu. Dlatego warto oddzielnie oceniać
czas najgorszych scen i czas całego dema.

### Nowy przekrój istniejących danych

Podział według pola trójkątów z mieszaniem i współczynnikiem celu innym
niż ONE. Wielokrotne pokrycie liczy się wielokrotnie. Pole pochodzi sprzed
testów Z i alfa oraz optymalizacji `sq_tri`. Kolumna świata to pole grupy
z dwiema teksturami bez mieszania. Czasy są średnimi w ms.

| Pole mieszania [Mpix] | Odstępy | Świat [Mpix] | goal35-exit | q35-front | q35-aclip | ≥50 ms w aclip |
|---|---:|---:|---:|---:|---:|---:|
| poniżej 0,5 | 737 | 1,387 | 30,40 | 29,40 | 29,35 | 1 |
| 0,5 do <1 | 220 | 1,358 | 34,96 | 34,24 | 33,96 | 3 |
| 1 do <2 | 235 | 1,374 | 43,99 | 43,40 | 42,56 | 40 |
| 2 do <4 | 120 | 1,466 | 53,44 | 52,73 | 51,40 | 72 |
| co najmniej 4 | 31 | 1,432 | 79,89 | 79,28 | 77,87 | 31 |

**Wszystkie 151 odstępów od 2 Mpix wzwyż** mają w pierwszej dwójce
warstw obiekt 1229 lub 1233 z parą SRC_ALPHA / ONE_MINUS_SRC_ALPHA.
Suma tylko widocznych w tej dwójce wpisów obu obiektów stanowi **co
najmniej 82,45%** pola badanej kategorii w tych odstępach, 86,69% w grupie
od 4 Mpix i 51,76% w całym zestawieniu. To dolne granice udziału w polu,
nie w czasie. Log przechowuje tylko dwie największe warstwy mieszane.
Nie wynika z niego nazwa efektu. Wysokie wartości pasują do bliskich,
nakładających się sprite’ów.

W sześciu klatkach opisanych w [09](09-wydajnosc-opengl-16bpp.md)
wyłączenie dynamicznego światła zmieniło 96,11 na 95,88 ms. W szerszej
grupie 68 wolnych odstępów było to 70,94 → 64,38 ms. Światła pomagają
wyjaśnić część spadków. Największy skok utrzymuje się także bez nich.

**Jak czytać liczby.** W `work/results/q3/` użyłem ostatnich 1345 rekordów
`cover` z `q35-persp.tridgl` i ostatnich 1345 wartości `times` z każdego
pliku czasu. Dla i = 0…1342 łączę pole z odstępem i+2 według [09](09-wydajnosc-opengl-16bpp.md).
Surowy numer `cover` wynosi i+33, numer `frame` w osobnym śladzie geometrii
i+34. Pole grupy to kolumna 8 licząc od numeru `cover` jako 0. Wpisy
tekstur zaczynają się w 9 i 17, pole jest o 6 dalej, para mieszania
`03020303`. Suma `dropped` wynosi 0. Przy przesunięciach 0, 1, 2 średnia
dla 151 ciężkich scen w aclip wynosi 55,50 / 56,24 / 56,84 ms. Zależność
jest wyraźna mimo niepewności dopasowania. To osobne przebiegi. Profil
pokrycia nie mierzy czasu GPU warstwy.

## 2. Trzy wzorce, które widać dopiero w geometrii

Źródłem jest istniejące `work/order/tri.bin` i definicja `capture.h`.
130 888 rekordów w 43 klatkach, co 32 prezentacje oraz celowo dodana
ciężka klatka 974. Zestawienie dotyczy zapisanych trójkątów. Nie ma tu
ponownej rasteryzacji. Pole to połowa modułu wyznacznika XY po TNL.
Próba zawiera nadreprezentację największego efektu.

### A. Duże efekty mają niemal stałe Z i są skupione w niewielu wywołaniach

Stan 108 to jedna tekstura, mieszanie, LEQUAL bez zapisu Z. Dla 1229
i 1233 łącznie mamy **1581 trójkątów w 40 wywołaniach**, 31,41 Mpix.
Tylko 479 trójkątów o polu >16 384 px odpowiada za **83,69%** tej
powierzchni. Po wyłączeniu klatki 974 zostaje 78,80%. We wszystkich 1581
rozstęp trzech Z wynosi najwyżej 0,000003815, około ćwierć kroku Z16.
Tylko 284 mają trzy dokładnie równe Z. Bliskość wartości nie upoważnia
do zastąpienia ich jedną wartością ani do założenia stałego 1/w.

W klatce 974 wywołanie 101845 zawiera 142 trójkąty obiektu 1233,
8,313 Mpix, czyli **10,57 ekranu**. Największy trójkąt ma 292,6 tys. px.
W tym samym czasie grupa 106 obejmująca m.in. modele ma 1253 trójkąty.
W klatce 160 miała 2019 przy 32,73 ms. Liczba postaci i koszt ich animacji
w grze pozostają nieznane. Dla ICD znacznie lepszym sygnałem do włączenia
dodatkowej analizy jest pole z mieszaniem.

### B. 7416 trójkątów EQUAL powtarza wcześniejsze pozycje

Dla każdego rekordu stanu 76 (jedna tekstura, mieszanie, EQUAL bez zapisu Z)
szukałem ostatniej wcześniejszej zgodności wszystkich **dziewięciu liczb
XYZ w tej samej kolejności oraz obu słów scissor** w stanach 115 lub 106
od ostatniego Clear. Za każdym razem znalazła się zgodność. Co więcej,
dla każdego wywołania wszystkie ostatnie trafienia pochodzą z jednego
wcześniejszego wywołania.

| Obiekt | Wywołania | Trójkąty | Trafienia w 115 / 106 | Pole przed obcinaniem |
|---|---:|---:|---:|---:|
| 1028 | 330 | 3604 | 3470 / 134 | 15,27 Mpix |
| 1029 | 88 | 3812 | 645 / 3167 | 3,75 Mpix |

To argument za ponownym użyciem pozycji i rozpoznawaniem kolejnych
przebiegów materiału. Ślad nie zawiera indeksów wejściowych, macierzy,
1/w ani granic Lock. Nie znamy odsetka trafień możliwego przed TNL.
Zgodność XYZ też nie gwarantuje zapisu głębokości. Część powierzchni
mogła nie przejść testu Z lub alfa, a `sqclip` może później zmienić
wierzchołki. **Nie usuwać EQUAL na podstawie trafienia.**

### C. Tło dokładnie na Z=1 otwiera 35 z 43 klatek

W stanie 115 wszystkie 1869 trójkątów z trzema jednakowymi Z miały Z=1
i parę tekstur 1092/1093. Wszystkie tworzą początkowy ciąg po pierwszym
Clear, 37 wywołań, 9,724 Mpix, średnio 226 tys. px na klatkę całej próby.
Pozostałe 38 323 trójkąty tego stanu miały maksymalne Z wierzchołka
0,9998852 lub niższe. Grupa 106 ma już 34 trójkąty bliżej górnej granicy
niż cztery kroki Z16. Pomysł powinien wykrywać stan i głębokość przy
każdym wywołaniu. Nie zakładać na stałe podziału sceny na niebo i resztę.

## 3. Duże efekty. Zachować interpolację, zmniejszyć liczbę fragmentów

**Pierwszy kandydat do implementacji po stronie GPU** to wiele rozłącznych
prostokątów scissor dla oryginalnego trójkąta. Wykorzystuje istniejące
rejestry 2C80h i 2C84h z [08](08-rejestry-3d.md). Obecne `alphaclip`
tworzy nowe wierzchołki. Zmienia to punkty, od których układ rozpoczyna
interpolację. Wariant z prostokątami zachowuje wszystkie słowa oryginalnych
wierzchołków. Pozostaje do potwierdzenia, czy sam scissor nie zmienia na
9910 zaokrągleń, LOD ani szybkości przejścia po odciętym polu.

### Etap A. Odciąć wyłącznie pewne zera, bez modelu Z

1. W `hwtex.c` przy konwersji do rzeczywistego formatu utworzyć pomocniczą
   maskę zajętości dla każdego używanego poziomu. Dla 64×64 to 512 B przy
   jednym bicie na teksel, około 683 B dla całego łańcucha przed wyrównaniem.
   Dla wielkich tekstur robić to dopiero przy wykazanej potrzebie. Aktualizacja
   fragmentu, palety, mipmap lub wersji obrazu musi unieważnić zależne maski.
2. W `hw_tri` po odrzuceniu niewidocznej strony, przed `sq_tri`, korzystać
   z już obliczonego pola `abs(cc)/2`. Zacząć od >16 384 px, jednej tekstury,
   warunków `alphazero` z progiem 0 i udowodnionego zerowania alfy przez
   teksturę. Wykluczyć stencil, zapis Z, dithering, offset, efekty uboczne,
   niestandardowe kombinery i niepewne formaty. Dla addytywnego światła
   potrzebny jest odrębny dowód zerowego wkładu RGB jak w `sqclip_ok`.
3. Zacząć od jednego prostokąta ograniczonego przez scissor aplikacji i cel.
   W drugiej kolejności rozważyć 4–8 pasów. Dla każdego szukać pustego lewego
   i prawego końca. Scalić sąsiednie zgodne pasy. Wnętrza z małymi dziurami
   zostawić GPU. Nie rozdrabniać każdego trójkąta na setki poleceń.
4. Do oszacowania zakresu UV użyć płaszczyzn `s/w`, `t/w`, `1/w`.
   Przy dodatnim mianowniku na całym prostokącie skrajne ilorazy osiągane
   są w narożnikach. Nawet prostokąt wychodzący poza trójkąt daje wtedy
   konserwatywne ograniczenie dla części wspólnej. Poszerzyć je o błąd
   interpolacji i wszystkie próbki filtra. Przy zmianie znaku, bardzo małym
   mianowniku albo nieznanym marginesie zachować oryginał. Dla powtórzeń
   uwzględnić obie strony szwu. Dla clamp uwzględnić brzeg i kolor ramki.
5. Odrzucić pas tylko przy zerowym wkładzie **we wszystkich osiągalnych
   poziomach**. Zacząć od powiększenia bez mipmap. Następnie wykorzystywać
   ograniczenie pochodnych dla LOD z uwzględnieniem bias, zakresu i przejść
   filtra. To istotne dla 1229 i 1233. Ich poziomy 2×2 i 1×1 nie mają zerowej
   alfy. Bez ograniczenia zbioru osiągalnych poziomów niczego nie odetniemy.
6. Emitować pasy z przedziałami półotwartymi i przywrócić scissor, stan Z,
   cień rejestrów i ważność poprzednich wierzchołków strip/fan. Przy zmianie
   listy odtworzyć pełny stan. Zakończyć wszystkie pasy jednego trójkąta przed
   następnym. W każdym pikselu pozostaje ta sama kolejność mieszania.

Wariant prostszy do wdrożenia wykorzystuje istniejące osiem półpłaszczyzn
z `gl/alphaclip.h` do obliczenia tylko granic pasów. Pełna maska ma sens,
jeśli rzeczywiście znajduje dość dodatkowego pustego pola. Wcześniejsza
lokalna otoczka 16×16 sama nie przyspieszyła dema.

### Etap B. Wykorzystać to, że ogromne warstwy często są przed światem

To **hipoteza**. Znamy rozrzut Z wewnątrz trójkąta i szacunek odrzuceń
w skali sceny. Nie wiemy, ile dużych prostokątów da się sklasyfikować
bez odczytywania VRAM. Najciekawszy jest dowód, że **wszystkie** próbki
przejdą Z. Jest prostszy od dowodu całkowitego zasłonięcia.

* Dla prywatnego Z16 po pełnym Clear do 1 utrzymywać w RAM dolną granicę
  zapisanej głębokości w każdym obszarze, np. 64×64. To 192 pola na ekran.
  Początkowa granica to wartość Clear. Każdy potencjalny zapis obniża ją
  do minimum z dotychczasowej wartości i bezpiecznie zaokrąglonego w dół
  minimum Z geometrii. Wystarczy nadzbiór dotkniętych pól. Trójkąt może
  przegrać Z, mieć dziury albo przykryć jeden piksel. Nadmiarowe obniżenie
  zmniejsza jedynie liczbę okazji.
* Dla LEQUAL bez zapisu, gdy górna granica Z efektu z marginesem jest
  mniejsza od dolnej granicy bufora, można rozważyć wyłączenie odczytu Z
  na tym obszarze. Samo ustawienie ALWAYS może nadal czytać pamięć.
  Nie mylić tego z istniejącą opcją diagnostyczną `zalways`, która włącza
  ALWAYS przy wyłączonym teście aplikacji. Jeśli układ inaczej interpoluje
  po wyłączeniu Z, pozostawić normalny test.
* Odwrotny kierunek wymaga **górnej** granicy Z całego obszaru. Do jej
  obniżenia potrzeba pewnego pełnego pokrycia np. wnętrzem dużego
  nieprzezroczystego trójkąta z LEQUAL i zapisem Z bez możliwych dziur.
  Jeżeli cały efekt leży dalej, pominąć obszar. Na brzegu zawsze
  pozostawić sprzętowy test. Samo przecięcie prostokątów niczego nie dowodzi.
* Nieznane zapisy, częściowy Clear, offset, zmiana celu lub jego wersji,
  aktualizacja przez CPU, swrast, inny kontekst i utrata powierzchni wymagają
  zachowawczej aktualizacji albo unieważnienia. Przy sortowaniu używać
  rzeczywistej kolejności emisji. Dla wąskich trójkątów błąd równania Z
  może być duży. Margines z `frontsort` nie jest dowodem poprawności.
* Opłacalność poprawia wspólny opis przeszkód dla wielu warstw bez zapisu Z.
  Można zapamiętać prostokąty o podobnej **granicy** Z, porównywać je
  z kolejnymi efektami i scalać tylko sąsiadujące zgodne regiony. Zostawić
  oryginalną kolejność i pełne Z wszędzie, gdzie klasyfikacja jest wątpliwa.

Nie wolno używać do tego siatki próbek z `overdraw.h`. Może pominąć cienką
przeszkodę. [Masked Occlusion Culling Intela](https://github.com/GameTechDev/MaskedOcclusionCulling)
pokazuje, dlaczego informację o pokryciu trzeba oddzielić od głębokości.
Tamta implementacja wymaga co najmniej SSE2 i używa 1/w. Tutaj potrzebne
są granice w przestrzeni okna po DepthRange, także dla projekcji ortogonalnej.

### Kiedy dodatkowe polecenia się zwrócą

Z poprawionego `work/results/g5/diag/fill.txt` odejmuję 3642 µs dla
`pusty` i dzielę przez 8 × 640 × 480. Warunki definiuje `f_fill`
w `tools/tecra/bench/glbench.c`.

| Przypadek | ns/px | Co można z niego wnioskować |
|---|---:|---|
| add / q3add | 9,46 / 12,57 | Różnica ok. 3,11 ns/px przy włączeniu przechodzącego testu Z bez zapisu dla ONE/ONE |
| addat | 6,78 | Odrzucenie przez alfa nadal kosztuje. W tym wariancie jest MODULATE, bez Z |
| addz | 2,42 | Odrzucenie przez Z ma mały koszt względem rysowania |
| lm / q3 | 10,89 / 14,47 | Dwie tekstury bez Z i z przechodzącym Z oraz zapisem |

Przy 3,11 ns/px milion pewnych przejść oznaczałby ok. 3,1 ms różnicy.
To **skala do oceny pomysłu**. ONE/ONE z inną teksturą nie mierzy czasu
SRC_ALPHA / ONE_MINUS_SRC_ALPHA z aktywnym `alphazero`. W szczycie z
profilu perspektywicznego 9,115 Mpix obejmuje już 2,106 Mpix odrzuconych
przez Z i szacunkowe 2,544 Mpix z zerami tekstury po Z. Nie liczyć
oszczędności podwójnie. Dla pozostałych 4,1 Mpix sprawdzonych próbek
nie dowiedziono zerowego wkładu. Samo lepsze obcinanie nie usunie ich kosztu.

Pełny trójkąt z jedną teksturą bez dodatków to 1 + 3 × 7 = 22 słowa.
Dwa osobne zapisy scissor to kolejne 4. Przy 23 ns/słowo z LISTTEST
to ok. 0,60 µs na dodatkowy pas za samo pobranie. Dla 3,11 ns/px
wychodzi ok. 193 px przed kosztem CPU, ustawienia trójkąta, zmian Z,
odtworzenia stanu i utraty strip/fan. Wybrałbym na początek wymóg kilku
tysięcy pomijanych pikseli na dodatkową emisję. Żadnego uruchamiania
osobnej listy na pas. W [05](05-testy-na-tecrze.md) sam start kosztował
ok. 7,1 µs. Przy małym zysku zostaje dotychczasowa ścieżka.

### Dlaczego nie łączyć automatycznie dymu w jedną teksturę

Równanie kolejnych warstw SRC_ALPHA można algebraicznie złożyć przy
nieskończonej precyzji. Tu po każdym kroku wraca zaokrąglony RGB565,
różne warstwy przechodzą Z i wynik zależy od kolejności. Nawet identyczna
tekstura i prawie identyczne Z nie upoważniają do połączenia. Technika
[cząstek w mniejszej rozdzielczości z GPU Gems 3](https://developer.nvidia.com/gpugems/gpugems3/part-iv-image-effects/chapter-23-high-speed-screen-particles)
wymaga również pomniejszonej głębokości i końcowej kompozycji. W ogólnym
ICD przy takim samym stanie mogą przyjść cząstki, napis lub płot. Odrzucam
ten kierunek dla profilu zgodnego, podobnie jak dodatni próg alfa.

## 4. Jak skrócić zwykłą klatkę

### Tło można wykonać na dwa sposoby

**Wariant prosty.** Bezpośrednio po pełnym Clear do maksymalnego Z16
trójkąty z dokładnie stałym Z=1, LEQUAL i zapisem Z pozostawiają głębokość
bez zmian. Przy wyłączonym szablonie, offsecie i innych efektach ubocznych
można spróbować wykonać je bez testu i zapisu Z. Zakończyć przy pierwszym
niepewnym zapisie. Wymaga potwierdzenia wartości Clear i kwantyzacji Z=1.
W szczególności nie wystarczy kontrola `ctx->Depth.Clear` bez sprawdzenia
faktycznej powierzchni. Przy 226 tys. px × 3,59 ns/px z różnicy q3 i lm
skala wynosi ok. 0,81 ms na klatkę tej próby, przed zmianą kolejności.

**Wariant ciekawszy.** Zapamiętać w RAM tylko ten początkowy ciąg tła.
Wysłać natychmiast bliższą geometrię. Dorysować tło z wyłączonym zapisem
Z i testem EQUAL na 1, zachowując wewnętrzną kolejność tła. W tym celu
do chwili dorysowania trzeba utrzymać prostą zależność dla każdego piksela.

* Gdy Z nadal równa się Clear, nic po drodze nie mogło zmienić koloru tego
  piksela ani wykorzystać jego początkowej wartości.
* Gdy Z jest mniejsze, pierwszy skuteczny zapis musiał całkowicie zastąpić
  kolor bez zależności od tła. Następne operacje nie mogą cofnąć Z do 1.

W pierwszej wersji przepuszczać tylko nieprzezroczyste pełne zapisy
koloru i Z ze ścisłym zapasem od 1. Później można przepuścić także EQUAL
bez zapisu Z, jeśli jego zakres na pewno nie dochodzi do 1. Taki przebieg
zadziała wyłącznie tam, gdzie tło już zastąpiono. To pozwala przekroczyć
niektóre granice obecnego `frontsort` bez przestawiania świateł względem
oświetlanej geometrii. Używać geometrii po wszystkich modyfikacjach.
Przy ryzyku remisu, zmianie maski, odczycie celu, zmianie zasobów, Flush,
końcu dostępnej rezerwacji albo innej niepewności dorysować tło **przed**
tą operacją. Wymagane przypięcie tekstur, wersji i miejsca w liście.

Te warianty się wykluczają. `frontsort` już przesuwa część tego samego
tła. Wybierałbym odroczenie tylko przy spodziewanym dużym zasłonięciu
i zajętym GPU. Gdy układ czeka na pierwszą pracę, wcześniejszy start może
być ważniejszy. Pierwszą liczbą do ustalenia w przyszłości jest liczba
zapisów tła pozostająca **po** aktualnym sortowaniu.

### Wspólne pozycje dla materiału, osobne operacje na kolorze

Przebieg 1028 zwykle rzuca światło na część wcześniej rysowanej geometrii.
W publicznym [rendererze id Software](https://github.com/id-Software/Quake-III-Arena/blob/master/code/renderer/tr_shade.c#L547-L570)
`ProjectDlightTexture` używa podzbioru indeksów i EQUAL z ONE/ONE albo
DST_COLOR/ONE. Także mgła może użyć EQUAL. To wskazówka dotycząca wzorca
pracy. Publiczny kod pochodzi z innej wersji niż Demo 1.11.

Wykorzystałbym ciąg tych operacji do przenoszenia informacji o zasłonięciu.
Jeśli dla danej powierzchni mamy bezpieczną górną granicę Z całego obszaru
przed nią i leży ona ściśle bliżej niż wszystkie próbki powierzchni, można
pominąć również odpowiadający jej dalszy przebieg EQUAL. Warunkiem jest
zachowanie tej granicy do drugiego przebiegu, zgodność obszaru po obcinaniu
i brak efektów ubocznych. Gdy powierzchnia tylko przegrała LESS przy
remisie, kolejny EQUAL **może przejść**. Identyczność trójkątów nie wystarcza.
Nie scalać mechanicznie drugiego przebiegu z pierwszym w trzeciej jednostce
tekstur. Oświetlanie używa już skwantowanego koloru celu i może obejmować
tylko część indeksów.

### Dwa inne kierunki dla świata

1. **Biała mapa światła w części tekstury.** Przy wgrywaniu zbudować
   informację o blokach, które w formacie GPU zwracają dokładny element
   neutralny MODULATE. Dla całego wywołania z zakresem UV obejmującym
   wyłącznie takie bloki rozważyć jedną jednostkę. Sprawdzić również alfę,
   skalę, filtr, poziomy LOD, ramkę i zaokrąglenie kombinera. Nie podmieniać
   dowolnego stałego koloru na kolor wierzchołka. Zmienia to kolejność
   mnożeń. Ślad bez UV nie pozwala określić częstości. W GLBENCH różnica
   lm i lin1 bez Z wynosi 4,28 ns/px. Nawet przy tej różnicy potrzeba
   ok. 234 tys. kwalifikujących się pikseli na 1 ms. Niski priorytet,
   dopóki nie znamy pokrycia.
2. **Rozdzielić strumienie pamięci.** W starej próbie pojedyncza tekstura
   w AGP dawała z mipmapami zbliżony czas do VRAM. Otwarta pozostaje
   kombinacja koloru, Z16 i jednej tekstury lokalnie, drugiej w AGP.
   Hipotezą jest odciążenie lokalnej pamięci przy jednoczesnych zapisach.
   AGP konkuruje z listą i CPU. Najpierw rozważyć jedną dużą teksturę
   odczytywaną sekwencyjnie, potem wariant odwrotny. Brak dowodu na
   równoległość tych odczytów. Przy 6580 KiB tekstur i zerze usunięć
   większa sterta nie wyjaśni wyniku tego dema. W innych grach AGP może
   przede wszystkim ograniczyć przenoszenie zasobów.

## 5. Co rzeczywiście robią Mesa, Trident i TNT z tablicami wierzchołków

### Nowe ustalenia z dwóch ICD

Poniżej VA z lokalnych PE i listingów `work/out6077/TRIDICDF.DLL.asm`
i `work/outnv208/NV4OGL.DLL.asm`. Identyfikacja od nazw rozszerzeń
w tabeli pośredników, przez skok w kontekście wątku, do tablic kopiowanych
przy inicjalizacji. Obie tablice mają pozycję Lock pod przesunięciem
560h od początku kopiowanego bloku.

| Punkt | Trident 6077 | NVIDIA 2.08 |
|---|---|---|
| Wpis nazwy glLockArraysEXT | 690D1078 | 695CB080 |
| Pośredniki Lock / Unlock | 6900B9B0 / 6900B9D0 | 6950B0F0 / 6950B110 |
| Przesunięcia w kontekście | 19F0h / 19F4h | 1C20h / 1C24h |
| Kopia tablicy | 69011B13–29, z 690D2770 do +1470h | 6950BF45–67, z 695CEC08 do +16A0h |
| Obsługa Lock / Unlock | 6907BC90 / 6907BD40 | 6951F850 / 6951F910 |
| Flagi i pola zakresu | +DE0h, +DE8h, +DECh | +F18h, +F20h, +F24h |
| Użycie zakresu w ścieżce rysowania | 6907DF4C–7D, funkcja pod +E74h | 69521964–92, funkcja pod +FA8h |

**Pewne z kodu.** Lock sprawdza poprawność, ustawia flagę 4, zapisuje
zakres i oznacza zmianę stanu maską 200h. W obu ICD przy spełnieniu
warunków na bitach 1 i 2 (maski 01h i 02h) wywoływana jest funkcja dla
zakresu, po czym maska 02h jest czyszczona. Dalej następuje obsługa
rysowania. W Tridencie przy 6907B132–154 flaga 4 kieruje zakres do
6907BBC0. Widać obliczenie pojemności dla 160 B na element, powiększenie
obszaru w razie potrzeby i inicjalizację w krokach A0h.

**Prawdopodobne.** To mechanizm oddzielający przygotowanie tablic od
kolejnych użyć. Samo podobieństwo nie określa zawartości 160 B, liczby
unikniętych transformacji ani tego, czy konkretna aplikacja trafiła w tę
gałąź. Nie wynika z niego sprzętowy T&L. Warto przejąć zasadę przygotowania
na żądanie z unieważnianiem. Nie ma powodu powielać rozmiaru rekordu.

### Miejsce, w którym można ominąć powtórną pracę w Mesie

Lokalne źródła pod `work/ext/Mesa-7.8.2/src/mesa/` i nasz `gl/Makefile`.

* `main/varray.c` w `_mesa_LockArraysEXT` zapisuje LockFirst i LockCount
  i oznacza tablice jako zmienione. Unlock zeruje zakres. W ścieżce
  `vbo/` i `tnl/` nie ma wykorzystania tych pól do zachowania pozycji.
* `vbo/vbo_exec_array.c` przekazuje rysowanie do `draw_prims`.
  `tnl/t_context.c` ustawia tę funkcję przez `vbo_set_draw_func`.
  W `tnl/t_draw.c` wejście `_tnl_vbo_draw_prims` w razie potrzeby wyznacza
  granice indeksów. `_tnl_draw_prims` obsługuje m.in. przesunięcie bazy,
  dzielenie, mapowanie i wiązanie wejść aż do najwyższego indeksu po
  uwzględnieniu bazy. Potem wywołuje `Driver.RunPipeline`.
* Nasze `gl/swctx.c` instaluje właśnie `hwtri_run_pipeline`. Jest już za
  późno na uniknięcie całej wcześniejszej pracy. W `tnl/t_vb_render.c`
  budowa wierzchołków dla VB poprzedza wybór obsługi obcinania.
* Mesa już ma generowanie kodu SSE. `tnl/t_vertex.c` wybiera znany wariant,
  generator, gotową funkcję albo emisję ogólną. `tnl/t_vertex_sse.c`
  sprawdza XMM i oddzielnie SSE2. `gl/build/tridgl.map` zawiera
  `_tnl_generate_sse_emit`. To potwierdza obecność funkcji, nie wybór
  konkretnego wariantu w grze. Najpierw ustalić odsetek ścieżki ogólnej.

| Wariant | Korzyść | Koszt i decyzja |
|---|---|---|
| Mesa z obecnym TNL | Sprawdzona obsługa stanu, list, obcinania i swrast | Zachować jako odniesienie i drogę awaryjną |
| Mesa z pamięcią pozycji w TNL | Można zachować ten sam kod transformacji i obcinania | Pierwszy wybór dla powtarzanych przebiegów |
| Mesa z własnym `draw_prims` dla prostych partii | Omija część wiązania, rozpakowywania i przejść przez funkcje na trójkąt | Drugi krok dla partii ograniczanych przez CPU |
| Osobny MiniGL albo własny pełny ICD | Mniej warstw w wąskim podzbiorze API | Trzeba odtworzyć stan, błędy, listy, rozszerzenia, współdzielenie i przejścia między ścieżkami. Brak uzasadnienia dla całego projektu |
| Migracja do innego wydania Mesy lub Gallium | Inna organizacja stanu i zasobów | Nowy port na Win98 i ponowna walidacja. Warto wykorzystać wybrane rozwiązania organizacyjne z [13](13-architektura-i-wydajnosc.md) |

W G0 przy 2000 trójkątów `q3` w trybie null z SSE trwał 550 µs,
`q3pass` 1125 µs, `elts` 1076 µs, `imm` 2829 µs. Drugi przebieg nadal
wymaga nowych atrybutów i emisji. Różnica 575 µs nie jest w całości do
odzyskania. Z kolei stare 58,2 fps w `nokick` przy 1024×768 odpowiada
17,18 ms pracy **gry, Mesy i ICD łącznie**. Usunięcie Mesy nie usunie
17 ms. W G0 zmiana widoczności rozszerzeń dla gry dała 57,8 → 77,7 fps
w trybie null, bo gra przeszła z `glArrayElement` na `glDrawElements`.
Warto utrzymać ten efekt przy każdej zmianie frontendu.

### Jak wdrożyć bez rozwidlenia całego OpenGL

1. **Numer blokady per kontekst.** Uzupełnić udane Lock i Unlock w
   `main/varray.c` o licznik generacji i opis pozycji w chwili Lock.
   Samo porównanie wskaźnika, first i count w chwili Draw nie wystarczy.
   Gra może między dwoma Draw odblokować, zapisać ten sam bufor i ponownie
   zablokować identyczny zakres. Uwzględnić też odtworzenie stanu tablic.
2. **Pamięć tylko pozycji.** Zgodnie z [EXT_compiled_vertex_array](https://raw.githubusercontent.com/KhronosGroup/OpenGL-Registry/main/extensions/EXT/EXT_compiled_vertex_array.txt)
   wykorzystać wyłącznie pozycje włączone przy Lock, z tego samego źródła
   i z jego zakresu. W [przebiegu ogólnym id Software](https://github.com/id-Software/Quake-III-Arena/blob/master/code/renderer/tr_shade.c#L1009-L1053)
   kolor i UV mogą być włączone dopiero po Lock. Odczytać je na nowo
   dla każdego Draw. Indeksy też mogą być zupełnie inne.
3. **Zachować dokładnie obliczone dane.** W `tnl/t_vb_vertex.c`,
   `run_vertex_stage` rozważyć zachowanie wyników TransformRaw z macierzy
   ModelProject, masek obcinania i współrzędnych po dzieleniu. Na początek
   wykluczyć potrzebę EyeCoords, własne płaszczyzny, programy, zmianę
   macierzy, trybu projekcji, formatu, stride, źródła i bazy. Pamięć należy
   do kontekstu, bez wskaźników w tymczasowy VB. Dla podzbiorów przeliczyć
   zbiorcze maski AND/OR. Po rebase lub podziale używać oryginalnego
   indeksu albo zrezygnować. Zmiana viewport lub DepthRange wymaga ponownego
   mapowania na ekran. Nie używać starych wierzchołków powstałych z clippingu.
4. **Przy dużych, rzadkich zakresach** liczyć pozycje tylko dla faktycznie
   użytych indeksów, ze znacznikiem ważności na element. Dla gęstych tablic
   zachować liniową pętlę SSE. Ograniczyć bufor i unikać alokacji podczas
   Draw. Przy pojedynczym przebiegu nie opłaca się kopiować całej tablicy
   na zapas. Najlepiej wykorzystać trwały bufor już przy pierwszym obliczeniu.
5. **Drugie wejście przed importem.** Po `_tnl_CreateContext` można
   zarejestrować w `swctx.c` własne `vbo_set_draw_func` i delegować do
   `_tnl_vbo_draw_prims`. Początkowo tylko jeden indeksowany GL_TRIANGLES,
   tablice klienta o znanym formacie, bez mapowania obiektów, bazy i podziału,
   tryb RENDER, istniejąca obsługa sprzętowa, poprawny zakres i brak potrzeby
   clippingu. Sprawdzić renderowanie warunkowe i wszystkie ograniczenia
   **przed pierwszą emisją**. Wywołania tego samego punktu z list wyświetlania
   i immediate pozostawić Mesie. Gdy nie da się rozróżnić źródła, ograniczyć
   wejście do ścieżki tablic w `vbo_exec_array.c`.

**Co ten drugi wariant faktycznie usuwa.** W `tnl/t_draw.c` funkcja
`_tnl_import_array` rozszerza RGBA z 4 bajtów do 4 floatów. Nasze
`hwtri.c` żąda `EMIT_4UB_4F_BGRA`. Generator w `t_vertex_sse.c` przestawia
składowe, skaluje je przez 255 i na CPU bez SSE2 pakuje przez SSE i MMX.
Gdy nic po drodze nie modyfikuje koloru, można przestawić R i B operacjami
całkowitymi. Dla 1000 wierzchołków odpada 16 kB tymczasowego zapisu
i jego ponowny odczyt. Wykluczyć m.in. oświetlenie, zmianę koloru przez
potok, płaskie cieniowanie i tworzenie nowych wierzchołków. Zachować te same
wyniki zaokrągleń. Podobnie `bind_indices` rozszerza 8/16 bitów do GLuint.
Indeksy 32-bitowe bez bazy **już** wykorzystuje bez tej kopii.

Ręczny asembler rozważałbym dla jednej zwartej pętli obliczenia pozycji
i masek albo emisji gęstych partii, dopiero po usunięciu konwersji.
Na Pentium III zachować wersję C, sprawdzanie XMM przez system i brak
zależności od SSE2. Nie zmieniać kolejności działań i dokładności
odwrotności między przebiegami. Minimalna różnica Z przy EQUAL może kosztować
brak całego światła. Przy MMX potrzebne jest zamknięcie stanu przed x87.

## 6. Podział odpowiedzialności i praca podczas oczekiwania

Wspólna biblioteka C dla formatów, opisów powierzchni i budowy pakietów
może być linkowana osobno do ICD i HAL. Współdzielony dynamicznie pozostaje
mały stan właściciela, generacji i zakończenia pracy. Nie umieszczałbym
stanu GL w HAL ani nie prowadził każdego Draw przez przejście między DLL.
W badanej części dema HAL już nie dostawał wywołań na klatkę.

| Granica | Co powinno przez nią przechodzić |
|---|---|
| Mesa → kod ICD | Zwalidowane dane wejścia, maska zmian stanu i zakres ważności pozycji |
| TNL lub własne wejście → `hwtri.c` | Te same pozycje ekranowe i atrybuty, wspólne reguły cull, scissor, masek i emisji |
| `hwtri.c` → `hw.c` | Gotowe słowa poleceń, rezerwacja, zależności od wersji zasobów. Małe proste partie bez kopiowania przez drugą kolejkę |
| HAL ↔ ICD | Jednoznaczny właściciel, generacja list i powierzchni, zmiana trybu, oddanie po zakończeniu. Zabezpieczyć zapis przed odebraniem AGP zgodnie z [13](13-architektura-i-wydajnosc.md) |

W `drv_update_state` przekazać dalej `new_state`. Nadal powiadamiać moduły
Mesy. Osobno unieważniać opis tablic, materiał, obszar docelowy i stan
rasteryzacji. Zmiana pozycji w CVA nie powinna automatycznie wymuszać
ponownego układania opisu tekstur. Ważność adresów, rezydencji i zawartości
sprawdzać również po zmianach poza maską Mesy. Nowa lista wciąż wymaga
pełnego stanu początkowego.

### Co mówi kolejka w ciężkim trybie

W końcowej sekcji profilu `q35-aclip.tridgl` dla całego procesu było
1377 przekazań listy do wątku, 29 uruchomień przez wątek i 1348 odebrań
przez grę. Średnio na 1378 odstępów przypada 17,800 ms w Clear, 17,794
w Flush, 17,705 w kickwait, 17,632 w xferwait. Są w znacznej mierze
zagnieżdżone. Przerwa po SwapBuffers po odrzuceniu wczytywania wynosiła
5,882 ms. To inny mianownik niż 1345 odstępów czasu dema.

`tgl_list_cut_flip` zamyka dostępną przestrzeń. Po `tgl_list_take`
następne żądanie miejsca może zmusić CPU do uruchomienia poprzedniej
listy. Pomysł dla programów mających faktycznie niezależną pracę to
**jeden zamknięty pakiet w RAM na początek następnej partii**. Można
wtedy wykonać analizę tła i materiału przed wejściem w oczekiwanie.
Poprzednia lista musi mieć zagwarantowany postęp, zasoby muszą pozostać
przypięte, a przy braku miejsca następuje zwykłe opróżnienie. Nie zwiększać
kolejki o całą klatkę. Jeżeli GPU cały czas pracuje i liczba fragmentów
się nie zmieni, przesunięcie oczekiwania nie zwiększy przepustowości.

W trybie zgodnym [glFlush](https://learn.microsoft.com/en-us/windows/win32/opengl/glflush)
musi zagwarantować postęp również wtedy, gdy program już niczego nie wyśle.
Przekazanie do wątku dopiero przy SwapBuffers tego nie gwarantuje.
Finish pozostaje pełną barierą. Tak samo rozstrzygać odczyty, przejście
do swrast, dostęp GDI i zmianę właściciela.

### Nietypowy wariant dla prawidłowego Finish

Jeżeli po prezentacji GPU rzeczywiście stoi, przygotować **drugi prywatny
Z16** z wartością częstego Clear. W 1024×768 to 1,5 MiB. Przy następnym
pełnym Clear dokładnie tej wartości i formatu można podmienić fizyczne
podłoże renderbufferu. Do tego czasu każdy odczyt i zapis używa starego Z.
Jeśli aplikacja nie wykona takiego Clear, wynik spekulacji pozostaje
niewidoczny. Nie wolno przedwcześnie czyścić bieżącego bufora.

Warunki obejmują zakończenie wypełnienia, pełny zakres i maskę, brak
szablonu i aliasów, aktualizację adresu dla swrast oraz układu, zachowanie
kolejności przy ponownym użyciu starej powierzchni i unieważnienie po
zmianie trybu. Dwa kolory i dwa Z po 1,5 MiB oraz 6580 KiB tekstur to
ok. 12,43 MiB przed innymi przydziałami, pitch i fragmentacją. Pamięć
powinna być natychmiast odzyskiwalna przy presji po zakończeniu pracy.
To wariant niższego priorytetu. Gdy obecny `earlyclear` i tak mieści się
w czasie przygotowania geometrii, korzyść wyniesie zero.

## 7. Kolejność decyzji

1. **Zgodność i rozliczenie pracy.** Rozdzielić wyniki dla zwykłego Finish
   i profilu eksperymentalnego. Przed rozbudową buforowania zapewnić
   własność list z [13](13-architektura-i-wydajnosc.md). W przyszłych
   pomiarach potrzebne są liczniki po obcięciu i emisji, osobno dla obu
   grup mieszania, oraz liczba dodatkowych słów i zmian stanu.
2. **Płynność.** Najpierw jeden scissor i pasy bez zmiany wierzchołków.
   Dopiero potem granice Z. Porównywać cały obraz i czasy tych samych
   scen, w tym 151 dużych efektów i grupę 68 wybraną raz z odniesienia.
   Jeżeli scissor nie zmniejsza pracy rasteryzatora, zostają pominięcia
   całych trójkątów i wywołań.
3. **Średnia.** Zmierzyć pozostałe pole tła po frontsort, wybrać jeden
   z dwóch wariantów. Dla EQUAL policzyć trafienia jeszcze przed obcinaniem
   i pozostałe pole po `sqclip`. Nie dodawać szacunków dla tego samego piksela.
4. **CPU i inne programy.** Najpierw generacja CVA i unieważnianie stanu,
   potem prosty wariant wejścia bez konwersji. Zachować pełny TNL i swrast.
   Dla immediate, list wyświetlania, 2D i pbufferów osobno oceniać koszt
   transferów i synchronizacji. W [Tibii](11-tibia.md) to inny rodzaj pracy.
5. **Warunki przyjęcia.** Wymagać powtarzalnego zysku także poza jednym
   demem oraz braku regresji obrazu i czasu w scenach bez dużych warstw.
   Uwzględnić powtórne Lock pod tym samym adresem, zmianę UV i indeksów,
   remisy Z, krawędzie scissor, zmianę DepthRange, stencil, aktualizacje
   mipmap, odczyt zwrotny, zmianę trybu i utratę powierzchni. Zachować
   również porównanie z oknem, DirectDraw i oryginalnym D3D.

Nie ma obecnie podstaw do prognozy 35 fps przy pełnej jakości i poprawnym
Finish. Najwięcej danych przemawia za zmniejszeniem powierzchni dużych
efektów oraz osobnym potraktowaniem tła. Decyzję o wymianie całej Mesy
warto otworzyć dopiero wtedy, gdy w kilku aplikacjach krytyczny okaże się
koszt pozostający w jej rdzeniu po ominięciu powtarzanych przekształceń.
