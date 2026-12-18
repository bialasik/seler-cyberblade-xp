# TNT 2.08 — jak przyspieszyć emisję geometrii w naszym ICD

16.12.2026 · Analiza statyczna. VA dotyczą lokalnego
`work/outnv208/NV4OGL.DLL.asm`, poza ostatnim punktem o DirectDraw.
Uzupełnia [14 §5](14-opengl-mesa-i-koszt-klatki.md). Bez nowych pomiarów.

**Pierwszy wybór dla CPU to podmiana jednej pozycji w tablicy funkcji
Mesy po TNL.** Zachowujemy jej przekształcenia, obcinanie i pakowanie SSE,
a redukujemy koszt obsługi każdego trójkąta. Pozwala to odłożyć bardziej
ryzykowną zmianę na wejściu `draw_prims` i osobno ocenić jej wartość.

## 1. TNT zapamiętuje funkcję wykonującą partię

Widać dwa poziomy wyboru. Po zmianie stanu sterownik może zainstalować
funkcję wybierającą wariant. Pierwsze użycie zastępuje ją docelowym
adresem. Przy powrocie do wcześniejszego stanu można znaleźć gotowy
wariant w małej pamięci podręcznej.

| VA | Ustalenie z listingu |
|---|---|
| 69521421–3B, 695214F3–506 | Odczyt `__GL_DISABLE_OG_DRAWVERTEXES`. Wybór między 6951EAF0 i 6951FC90 w polu +F6Ch |
| 6952199B, 69521749 | Wywołanie według rodzaju prymitywu przez tablicę od +F58h. +F6Ch to slot 5, GL_TRIANGLE_STRIP. Slot 4, GL_TRIANGLES, wskazuje przy inicjalizacji na 69520AB0 |
| 6951EAF0–EB26 | Po wywołaniu 6957A6D0 zapis zwróconego adresu do +F6Ch i natychmiastowe wywołanie tej funkcji |
| 6957A6D0–A7B6, 6957A85E, 6957CDE0–CDF7 | Klucz z flag i pola +F38h. Trafienie omija budowę kodu. Przy braku trafienia powstaje procedura z odwołaniem do obsługi obcinania 6951FB40. Zwracany jest początek bufora |
| 6950C93C–946, 695A0200, 695A0240–02FF | Widziana konfiguracja to 10 pozycji, po 1024 B na kod oraz FBC h (4028 B) osobnego rekordu na pozycję |
| 695A0360–043E | Dwa porównywane słowa, pusty wpis oznaczony −1, przesuwanie trafienia na początek i zastępowanie ostatniego. Osobny przełącznik `__GL_DISABLE_OG_CACHE` |

Istotne ograniczenie wniosku. Zidentyfikowany generator dotyczy paska
trójkątów. Sam fakt jego obecności nie dowodzi użycia przy GL_TRIANGLES
ani tego, że w badanej grze zadziałałby na większości geometrii.

**Co przenieść.** Kilka funkcji C skompilowanych z góry. Wybrać raz
na partię według faktycznego układu wierzchołka, cull, trybu wielokąta
i aktywnych optymalizacji. Wskaźnik trzymać w kontekście. Oddzielić
ważność funkcji od ważności adresów tekstur, VB i listy. Zmiana tekstury
o tym samym układzie może zachować funkcję, ale nadal wymaga walidacji stanu.
Na początek wystarczy tablica wyboru bez JIT i bez listy LRU.

## 2. Najmniejsza zmiana w naszej Mesie

Ścieżki poniżej dotyczą `work/ext/Mesa-7.8.2/src/mesa/tnl/`.

1. W `gl/hwtri.c:install` obecny ICD przypisuje `_tnl_render_tab_elts`.
   Utworzyć **prywatną kopię** tablicy na kontekst, zachować wszystkie
   pozycje i zmienić tylko `PrimTabElts[GL_TRIANGLES]`. Po powrocie
   ze swrast zainstalować ją ponownie. Nie edytować globalnej tablicy Mesy.
2. W `hw_start` po `hw_install_attrs` i ustaleniu frontsort wybrać wariant
   dla bieżącego VB. Zacząć od pełnych trójkątów z dwiema teksturami,
   9 słów na wierzchołek, bez dodatkowych atrybutów, sortowania, offsetu,
   niestandardowej kolejności wierzchołków i profilera pokrycia.
   Potem rozważyć jedną teksturę, 7 słów, bez sqclip i alphaclip.
3. `t_vb_render.c:275–325` wykonuje Start i BuildVertices przed wyborem
   tablicy. Procedura dostaje **start i koniec wyłączny**. Parametr nazwany
   `count` jest tu równy `start + length`. Trzeba respektować niezerowy
   początek i pomijać niepełną końcówkę zgodnie z `t_vb_rendertmp.h`.
4. W pętli pobrać raz kontekst sprzętowy, bazę i krok VB, indeksy i stały
   stan. Wywoływać bezpośrednio wspólny kod emisji z ustaloną długością
   wierzchołka. Zachować odrzucanie tylnych ścian, powiadomienia, przejście
   z programu do GPU, strip/fan i kontrolę miejsca. Ponownie pobrać wskaźnik
   listy po zmianie odcinka. Nie przenosić zapamiętanych indeksów między VB.
5. Jeśli wariant odpada, użyć **oryginalnej** funkcji Mesy dla danego zakresu
   przed wysłaniem jego pierwszego trójkąta. Po rozpoczęciu emisji nie wolno
   powtarzać części już narysowanej, szczególnie przy mieszaniu.

**Najciekawszy szczegół.** Przy niezerowym `VB->ClipOrMask` Mesa w
`clip_elt_triangles` (wiersze 148–183) nadal przekazuje całe odcinki
wewnątrz widoku do tego samego slotu, z flagami równymi zero.
Trójkąty graniczne obsługuje osobno. Nie trzeba wyłączać szybkiej funkcji
dla całego VB tylko z powodu jednego przecięcia z krawędzią ekranu.
Nie wolno również utożsamiać początku odcinka z początkiem nowego Draw.

Ograniczenie tej zmiany jest precyzyjne. `t_vertex.c:_tnl_build_vertices`
nadal buduje dane dla całego zakresu. Zysk może wynikać z mniejszej liczby
wywołań pośrednich i rozgałęzień w `hw_tri`. Konwersja kolorów i indeksów
pozostaje osobnym zadaniem 12. Wcześniejszy wynik z [14](14-opengl-mesa-i-koszt-klatki.md)
pokazuje, że w 1024×768 nadal ważniejsze są koszty fragmentów.

## 3. Jak TNT obsługuje wyjątki i zakresy indeksów

- **Trzy drogi.** W zwykłej ścieżce GL_TRIANGLES przy 69520C01–2F
  i paskach przy 6951FE9A–CB występuje maska 1FFF0000h. Brak bitów
  w sumie logicznej prowadzi do rysowania przez +2588h. Wspólny bit
  trzech wierzchołków pozwala odrzucić trójkąt. Pozostałe trafiają do
  6951FB40. Mesa już wykonuje analogiczny podział. Powtarzanie go w ICD
  dla zwróconych odcinków byłoby zbędne.
- **Uzupełnianie na żądanie.** 6951FB48–FC1E sprawdza flagę 20h osobno
  dla każdego wierzchołka. Gdy jej brakuje, może przeliczyć indeks przez
  6951FC30 i wywołuje +FB4h. Pod 6951F3C7 przypisano tam 6951F690,
  które zleca pracę dla jednego elementu. To przesłanka za odrębnymi
  znacznikami ważności pozycji i pozostałych danych. Nie ustalono pełnego
  znaczenia flagi. Dla naszego CVA zachować wynik pozycji, ale przed
  interpolacją przy obcinaniu zapewnić aktualne kolory i UV obu końców.
- **Dwa sposoby pobierania.** 6951F620–677 dla ciągłego zakresu wywołuje
  +FA8h raz, a przy tablicy indeksów wywołuje tę funkcję po jednym
  elemencie. Dodatkowo 695218D4–195C rozwija indeksy 8/16-bitowe do
  tymczasowych 32-bitowych, a 32-bitowe przekazuje bez kopii. Własne
  wejście przed TNL może ominąć tę pracę w przypadku krótkich indeksów.
  Przy rzadkim podzbiorze warto zachować wynik dla powtarzanych indeksów.
- **Drugi klucz pamięci kodu.** 6951F790–836 ustala +F38h na podstawie
  bazy bufora i pierwszego indeksu, z krokiem 160 B. Połączenie tego
  z 6957A6DF wyjaśnia, dlaczego same flagi nie wystarczają do trafienia.
  W naszym kodzie przekazywać bieżącą bazę jako argument. Wersję danych
  po Unlock unieważniać nawet przy identycznym adresie.

## 4. Kopie i tekstury

W `NV4DD32.DLL.asm` B00E25BF–25DC długości poniżej 32 B omijają rozwiniętą
ścieżkę, a poniżej 128 B występuje dodatkowy warunek. B00E2681–2818
rozdziela bloki 64 B, testuje wyrównanie obu adresów niezależnie i wybiera
wariant SSE, MMX z EMMS lub zwykły. Progi dotyczą tamtej implementacji.
W zadaniu 01 najpierw łączyć wiersze prostokąta w jeden transfer, gdy
oba kroki są równe liczbie kopiowanych bajtów i format jest identyczny.
Przy różnych krokach dobierać procedurę do długości **wiersza** i zmian
wyrównania. Zachować odrębne zasady dla RAM i zapisów WC.

W ICD przy 6958F437, 6958F482, 6958F4CD i 6958F529 widać odczyt ustawień
TexStagingBufferSize, TexStagingBufferMultSize, TexMemorySpaceEnables
i TexturePrecache. Sam odczyt opcji nie dowodzi użycia dodatkowego bufora
ani równoległego transferu. Nie podnoszę na tej podstawie priorytetu AGP.
