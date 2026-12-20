# CyberBlade XP 9910 — wspólna lista priorytetów

16.12.2026 · Synteza [13 — architektura i wydajność](13-architektura-i-wydajnosc.md)
i [14 — OpenGL, Mesa i koszt klatki](14-opengl-mesa-i-koszt-klatki.md).
Ostatnia kolumna wskazuje dokument i sekcję. Bez nowych testów.

**Aktualizacja 19.12.2026.** Weryfikacja na kodzie, korekty i plan wykonawczy
w [27 — plan prac wydajnościowych](27-plan-wydajnosci.md). Najważniejsze korekty:
w P0 chodzi o stałą koloru tekstury, nie o ramkę. Zadanie 23 jest zamknięte przez
dokumenty 24–26.

**Priorytet oznacza szansę na skrócenie klatki w podanym zastosowaniu
przy zachowaniu obrazu i zgodności.** P1 wysoka, P2 umiarkowana, P3 niska
lub słabo udokumentowana. Oceny są jakościowe. Potencjał określa skalę
zysku, gdy pomysł zadziała. W obrębie grupy wyżej są mocniejsze przesłanki.

| Cel | Kolejność prac po zabezpieczeniu P0 |
|---|---|
| OpenGL 1024×768, wybuchy i nakładające się efekty | 06 → 09 → 10 |
| OpenGL 1024×768, średnia całej gry | 07 → 08 → 10 → 16 |
| Wiele modeli, małe partie i ograniczenie CPU | 05 → 11 → 26 → 12 → 13 |
| Tekstury dynamiczne, GUI, pbuffer | 01 → 04 → 14 → 15 |
| DirectDraw i D3D | 02 → 03 → 13 |

## P0. Warunki bezpiecznego przyspieszania

Wprowadzać przed zależną zmianą. Same mogą nie zwiększyć FPS.

- **Podział HAL i ICD.** Zachować sterownik ekranu, mini-VDD, GDI, DOS,
  wideo, N1, oryginalny D3D i Mesę. Wspólny kod C formatów, powierzchni
  i pakietów linkować po obu stronach. Polecenia składać u wywołującego.
  Współdzielić kontrolę silnika, pamięci i zmian trybu. [13 §1–2, 14 §6]
- **Własność.** Jeden autor list na urządzenie. Chronić zakres przed
  odebraniem już podczas zapisu. Oddzielić koniec pobierania listy,
  użycia zasobów i przełączenia ekranu. Sprawdzać generacje po zmianie
  trybu i Restore. Zapis WC sekwencyjny z barierą, przy braku wyłączności
  przygotowanie w RAM i chroniona kopia. Po cudzej pracy pełny stan.
  Rozróżnić DONOTWAIT, oczekiwanie i timeout. [13 §2, §6]
- **Prezentacja.** Sprawdzić cały region okna przed wysłaniem. Flip tylko
  przy poprawnym przejęciu i powrocie do GDI. Zapewnić postęp asynchronicznego
  Flush bez kolejnego SwapBuffers, pełny Finish oraz synchronizację odczytów,
  swrast i zmiany właściciela. Wyniki lazyfinish prowadzić oddzielnie. [13 §6, 14 §6]
- **Poprawność formatów.** Rozdzielić białą ramkę od braku ramki, sprawdzić
  alfę RGB, osiągalność mipmap powyżej dziesięciu gniazd, pitch, maski
  i współczynniki mieszania dla celów z alfą i bez niej. [13 §4]

## P1. Wysoka szansa w odpowiednim obciążeniu

| ID | Zmiana | Potencjał i przesłanka | Źródło |
|---|---|---|---|
| 01 | Aktualizować tylko zmienione prostokąty tekstur. Scalać wycinki, wersjonować zajęte obrazy, zachować resztę poziomu i unieważniać metadane | Duży przy częstych aktualizacjach. Przykład 4 KiB zamiast 2 MiB i możliwość uniknięcia oczekiwania | 13 §3 |
| 02 | Rozszerzyć kolejkę N1 i MMIO na kopie 1:1 i wypełnienia 8/32 bpp, dalej klucze, nakładanie i ROP. Uwzględnić palety i maski | Duży w 2D. Dotychczasowy N1 skrócił DDTEST z 3327 do 1663 µs. Nowe formaty pozostają niezmierzone | 13 §6–7 |
| 03 | Usunąć zbędne bariery D3D w oknie. Rozdzielić synchronizację i odtwarzanie stanu z próby E1 | Duży w oknie. E1 skróciło vb z 9,7 do 6,7 ms. Sprawdzić GDI i wiele kontekstów przed uogólnieniem | 13 §6 |
| 04 | Ograniczyć swrast i odczyty VRAM. Najpierw XRGB8888 i 555, następnie cele ARGB8888, 1555 i 4444. Obsłużyć sprzętowo możliwe operacje logiczne i polygon stipple | Duży tam, gdzie jeden nieobsługiwany stan wymusza przejście na CPU | 13 §4 |
| 05 | Zachowywać pozycje, maski i wyniki dzielenia w TNL w ramach jednej generacji LockArraysEXT. Dla rzadkich zakresów liczyć tylko używane indeksy | Średni przy wielu przebiegach CPU. 7416 powtórzeń XYZ po TNL. Trafienia przed TNL pozostają nieznane. Ponownie czytać indeksy, kolor i UV | 14 §2, §5 |

## P2. Umiarkowana szansa, w tym największe możliwości dla 1024×768

| ID | Zmiana | Potencjał i ograniczenie | Źródło |
|---|---|---|---|
| 06 | Pomijać zerowy wkład alfa lub RGB. Najpierw jeden scissor z istniejącej otoczki, potem rozłączne pasy i maski per mip. Zachować wierzchołki, filtr, LOD i kolejność | Duży w najgorszych scenach. 479 dużych trójkątów odpowiadało za 83,69% pola dwóch tekstur w śladzie. Nieznany koszt scissor | 14 §2–3 |
| 07 | Tło Z=1 po pełnym Clear rysować bez Z albo odroczyć do EQUAL bez zapisu. Dopuszczać po drodze tylko dowiedzione pełne zastąpienia i bezpieczne EQUAL | Średni. 35 z 43 klatek. Warianty alternatywne, część pracy usuwa już frontsort | 14 §4 |
| 08 | Zachowawczo sortować grupy nieprzezroczyste od bliższych. Pilnować remisów Z16 i zależności między przebiegami | Mały do średniego. W eksperymencie 36,70 → 35,86 ms. Zgodność całego obrazu pozostaje otwarta | 14 §1, §4 |
| 09 | Utrzymywać w RAM dolne granice Z regionów. Dla pewnego przejścia LEQUAL bez zapisu spróbować wyłączyć test Z | Duży przy bliskich efektach. Nieznane pokrycie i koszt odczytu Z w tym stanie | 14 §3 |
| 10 | Górne granice Z przy pewnym pełnym pokryciu. Pomijać zasłonięte grupy, pasy i odpowiadające im późniejsze EQUAL | Duży przy nakładaniu. Wymaga ścisłej przewagi Z i taniej klasyfikacji. Sama zgodność XYZ nie wystarcza | 13 §6, 14 §3–4 |
| 11 | Przekazywać new_state, osobno walidować tablice, materiał, cel i rasteryzację. Buforować bloki stanu i powtarzalne partie w RAM | Mały do średniego przy wielu Draw. Ponownie rozwiązywać adresy i generacje zasobów | 13 §5, 14 §6 |
| 26 | Własna pętla dla ciągłych odcinków indeksowanych GL_TRIANGLES po TNL przez PrimTabElts. Wybór wariantu C raz na VB | Mały do średniego przy ograniczeniu CPU. Mesa zachowuje obcinanie. Mniejszy zakres zmian niż 12 | [16 §1–3](16-tnt-emisja-geometrii.md) |
| 12 | Własne draw_prims przed importem Mesy dla prostych partii. Pominąć konwersję RGBA → float → BGRA i rozszerzanie indeksów. Wspólna emisja z TNL | Średni przy ograniczeniu CPU. Rozstrzygnąć powrót do Mesy przed emisją pierwszego polecenia | 14 §5 |
| 13 | Dobierać format wierzchołka i funkcję raz na partię. Łączyć pobranie, pakowanie i zapis. Dla prostego 2D rozważyć XY i stały kolor | Średni przy dużej objętości list. Pominięcie RHW wymaga zgodności interpolacji i LOD | 13 §5 |
| 14 | Sprzętowy pbuffer ARGB w VRAM także przy pulpicie 16 bpp. Kopie w GPU, współdzielenie zgodnego obrazu do pierwszego zapisu | Duży przy renderowaniu do tekstury. Zapewnić aktualny obraz przy częściowych kopiach, odczytach i swrast | 13 §3 |
| 15 | Osobna pula tekstur AGP dla dużych, rzadkich i dynamicznych zasobów. Gorące tekstury, cele i Z lokalnie | Duży pod presją 16 MiB. W badanym demo brak wyrzuceń tekstur | 13 §3 |
| 16 | Dobierać zamknięte partie do pola i kosztu pracy. Wysyłać wcześnie przy wolnym GPU, scalać przy zajętym. Przygotować najwyżej jeden kolejny pakiet w RAM | Średni przy przerwach GPU. Przesunięcie oczekiwania przy stale zajętym GPU nie wystarczy | 13 §5, 14 §6 |
| 17 | Obsłużyć natywne P8 i animację palet w dwóch bankach. Później wykrywać tekstury z maksymalnie 256 kolorami we wszystkich poziomach łącznie | Średni przy wspólnych paletach. Wymaga identycznego filtrowania, alfy i ekspansji bitów | 13 §3 |

## P3. Po potwierdzeniu konkretnego ograniczenia

| ID | Zmiana | Kiedy wrócić | Źródło |
|---|---|---|---|
| 18 | Pomijać neutralną drugą jednostkę MODULATE w białych obszarach map światła | Duże pokrycie, identyczny wynik wszystkich próbek i zaokrągleń | 14 §4 |
| 19 | Jedna tekstura w AGP, druga w VRAM przy lokalnym kolorze i Z | Gdy możliwe równoległe odczyty przeważą nad konkurencją z listami | 14 §4 |
| 20 | Usuwać całkowicie zastąpione Clear i prywatne kopie 2D | Częste pełne nadpisania bez odczytów i skutków ubocznych. Rzadkie w demo001 | 13 §6 |
| 21 | Spekulacyjnie przygotować drugi prywatny Z16 i podmienić dopiero przy pasującym pełnym Clear | GPU stoi po prawidłowym Finish, earlyclear nie ukrywa kosztu i dostępne jest 1,5 MiB | 14 §6 |
| 22 | Selektywny SSE dla transformacji, masek i dużych kopii, MMX dla pakowania, zamiany R/B i alfa | Po usunięciu konwersji i sprawdzeniu generatora Mesy. Zachować C, dokładność Z, obsługę XMM i EMMS | 13 §5, 14 §5 |
| 23 | Indeksowane pobieranie geometrii przez GPU | Dopiero po potwierdzeniu obsługi 9910. Brak dowodu sprzętowego T&L | 13 §5 |
| 24 | ICD z fabrycznym HAL przez ExtEscape 1100h | Głównie dla prostszej instalacji. Wymagane bezpieczne przydziały i synchronizacja | 13 §1–2 |
| 25 | Własny parser D3D DP2 dla zamkniętych partii | Dopiero przy znacznym koszcie krytycznym. Konieczna pełna obsługa stanu, błędów i wznowienia | 13 §6 |

## Kryterium wyboru

Porównywać średnią, p95, p99, te same ciężkie sceny i pełne obrazy.
Oddzielać CPU od oczekiwania na GPU. Dla 06–10 liczyć pole po wszystkich
optymalizacjach i dodatkowe słowa listy. Dla 05 i 12 liczyć trafienia przed
TNL. Sprawdzić też okno, pełny ekran, inne gry, zmianę trybu i utratę powierzchni.
Nie sumować zysków dotyczących tych samych pikseli lub czasu oczekiwania.

**Poza planem zgodnego sterownika** pozostają wymiana całej Mesy na MiniGL
lub Gallium, pełny prepass Z, powtarzanie sceny dla każdego kafla,
zmniejszanie rozdzielczości efektów, łączenie warstw RGB565, dodatni próg
alfa i osłabienie Finish. W 1024×768 do 35 fps przy zwykłym Finish i Flip
brakowało ok. 13,45 ms. Eksperymentalne 6,91 ms dotyczy innej konfiguracji.
