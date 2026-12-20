# 9910 pamięta komendę trójkąta. Jak rozpoznać odrzucenie geometrii

19.12.2026 · Tecra 8200 · 1023:9910 rev. 63h · Win98 SE · HAL 6046 new

**Karta wykonuje kolejne rekordy wierzchołków według poprzedniej komendy.**
Po wymianie 4600h potrafi użyć punktu z poprzedniej listy. Wyjaśnia to,
jak słowa opisu mogą spowodować rysowanie bez nowej komendy trójkąta.
Rozpoznaliśmy też sygnał wczesnego odrzucenia oraz przyrosty Z i RHW.
Dotyczą przygotowania trójkąta w przestrzeni ekranu. Nie potwierdziliśmy
przekształcenia macierzowego ani obliczeń oświetlenia.

## 1. Ta sama lista daje trzy obrazy

[Dokument 26](26-tnl-wybor-wierzcholka.md) pozostawił dwie możliwości.
15 słów może dać jeden trójkąt albo trzy wymiany po jednym punkcie.
W KS przygotowaliśmy trzy stany. Za każdym razem sonda kończy listę,
czeka na bezczynność, wysyła osobną listę 32 słów formatu F5, czyści
obraz przez CPU i sprawdza tło. Następna lista zawiera 24 słowa stanu
celu, format i **15 słów danych bez komendy trójkąta**. Wszystkie
40 DWORD jest identyczne we wszystkich sześciu próbach U.

Punkty przygotowania to A=(8,8), B=(24,8), C=(8,24), D=(24,24).
Nowe punkty to P=(40,36), Q=(56,36), R=(40,52). Wszystkie mają
Z=¼, RHW=1 i kolor zielony. Indeks S2 oznacza gniazdo w
[modelu wymiany punktów](08-rejestry-3d.md).

| Przygotowanie | 281Ch przed U | Oczekiwane trójkąty z U | XY po U | Piksele |
| --- | --- | --- | --- | ---: |
| P3, pełne ABC | 00088081 | PQR | (40,36) | 136 |
| PL, ABC i wymiana D | 00084681 | DPC, PQC, QRC | (8,24) | 526 |
| PR, ACB i wymiana D | 00084681 | DPB, PQB, QRB | (24,8) | 544 |

PL i PR przed czyszczeniem dają ten sam kwadrat, ten sam widoczny
punkt (24,8) i tę samą komendę. Różnią się kolejnością B i C.
Po wspólnej liście UL i UR mają **610 różnych pikseli**. Każda próba U
zgadza się we wszystkich 4096 pikselach zarówno z oddzielną próbą R
z jawnymi komendami, jak i z obliczeniami CPU. Powtórzenie w odwrotnej
kolejności dało te same wyniki. W KQ kontynuacja działała również
dla trzech rekordów F8 bez formatu w badanej liście, po synchronizacji F8.

**Wniosek dla H i J z [pomiaru 6046](25-tnl-vertexbufenable-6046.md).**
Przy odziedziczonym 00084681h i F5 model bezpośredni daje 12 wymian
dla 60 słów czterech opisów. Po pierwszej wymianie nadal liczy się
stare S2. KS potwierdza mechanizm dla zwykłych współrzędnych między
listami. Nie dowodzi zachowania S2 przez zniszczenie urządzenia D3D,
dekodowania każdego słowa 7FDx ani liczby uruchomionych trójkątów w J.
Nie wysyłaliśmy ponownie uszkodzonej klatki.

**Aktualizacja.** [Dokument 31](31-kontynuacja-komend.md) opisuje wdrożoną
opcję `cmdreuse`, pomiary w ICD oraz analizę `vbtrace.py --setup`.

**Możliwość dla ICD.** W długim ciągu z niezmienną komendą F5 można
zbadać pomijanie kolejnych identycznych nagłówków. Dla pełnych trójkątów
to 16 → 15 DWORD, dla kolejnych wymian 4600h 6 → 5 DWORD na trójkąt
przed wyrównaniem. Są to oszczędności strumienia. Nie mierzyliśmy FPS.
Przed użyciem potrzebne są kontrole dla tekstur, zmiany formatu, granic
list i przełączania kontekstów. Pierwszą komendę po zmianie właściciela
należy wysłać jawnie. Nie zmienialiśmy ICD.

## 2. Co układ liczy z pozycji i RHW

W KQ każdy punkt F8 ma osobne Z, RHW, alfa diffuse, specular i UV.
Wybrany punkt leży w środku strumienia. Zmienialiśmy tylko jego RHW
w kolejności 1 → ½ → 2 → 1. Dla widocznych trójkątów obie kopie
pokazują wszystkie osiem pól wybranego rekordu bit po bicie. Zielona
maska pozostaje identyczna, 820 pikseli. Zmieniają się jednak także
słowa poza kopiami wierzchołka.

KG sprawdza wzory wyprowadzone z KQ. Dla trójkątów z górnym lewym
punktem A i jedynym dolnym C obserwujemy przyrosty wzdłuż krawędzi AC.
W tym teście nie są włączone tekstury, test Z ani zapis Z.

| Pole | Model w badanej geometrii |
| --- | --- |
| 2A90h i 2A98h | float32 bliski (RHW_C − RHW_A) / (Y_C − Y_A) |
| 2A94h | int32 ze znakiem bliski 2³⁰ × (Z_C − Z_A) / (Y_C − Y_A) |

Punkt wyjściowy G0 to A=(8,8), B=(40,8), C=(8,40).
RHW wynosi kolejno ½, ¾, 1, a Z wynosi ½, ⅜, ¾.

| Zmiana względem G0 | 2A90h i 2A98h jako float | 2A94h w hex |
| --- | ---: | --- |
| G0 | 1/64 | 00800000 |
| GC, RHW_C=¼ | −1/128 | 00800000 |
| GB, RHW_B=1½ | 1/64 | 00800000 |
| ZC, Z_C=¼ | 1/64 | FF800000 |
| ZB, Z_B=⅛ | 1/64 | 00800000 |
| GY, wysokość 16 | 1/32 | 01000000 |
| GX, szerokość 16 | 1/64 | 00800000 |
| GS, X_C=24 | 1/64 | 00800000 |

W GS pochodna RHW po Y przy stałym X wyniosłaby 3/256.
Odczyt 1/64 zgadza się z przyrostem po krawędzi. W TB przy trzech
różnych Y otrzymaliśmy −1/64 i FF800000h. Znaczenie dwóch osobnych
pól z tym samym wynikiem pozostaje otwarte. Weryfikator dla całej
serii dopuszcza błąd względny 2×10⁻⁷ dla RHW i jedną jednostkę
zakodowanej wartości dla Z.

## 3. Pusta klatka może powstać na różnych etapach

W KT i KN porównujemy dokładnie te same 24 DWORD trzech punktów F8.
Punkt górny lewy ma X=24,25 px, Y=20,5 px, Z=⅛, RHW=2, kolor
4300FF00h. Pozostałe punkty są odsunięte o 32 piksele w X lub Y.
W TX zmienia się wyłącznie prawa granica nożyczek na 16, w TY dolna
na 16. NM zeruje maskę koloru. NF włącza test alfa z funkcją NEVER.

| Próba | Zielone piksele | 2A28h i 2A68h po masce 21h | 2A20h i 2A60h |
| --- | ---: | --- | --- |
| TV, pełny cel | 496 | 00 | 4300FF00 |
| NM, maska koloru 0 | 0 | 00 | 4300FF00 |
| NF, alfa NEVER | 0 | 00 | 4300FF00 |
| TX, obcięcie w X | 0 | 21 | 00CA0000 |
| TY, obcięcie w Y | 0 | 01 | 00AC0000 |

**Bit 0 jest kandydatem na sygnał wczesnego odrzucenia.** Bit 5
rozróżnia w tych próbach obcięcie X od Y. Także spłaszczony trójkąt
w KQ daje 01h. Pozostałe bity zmieniają się nawet między powtórzeniami.
Nie ma podstaw do traktowania całego rejestru jako kodu wyniku ani
do przypisania bitom uniwersalnej semantyki dla innych stanów GPU.

Po obcięciu wynik 2A20h pasuje do wzoru
`(ceil(t) << 19) + frac(t) × 2¹⁹` dla testowanych dodatnich t.
W TX jest to X=24,25, w TY Y=20,5. KG dało zgodne wyniki także
dla 72, 72¼ i 72¾. Nie ekstrapolujemy wzoru na NaN ani wartości ujemne.

**KT rozdziela świeże i stare pola.** Po TA → TX → TB → TX → TA → TX
każdy TX pokazuje nowe XYZ i UV. W 2A1Ch pozostaje kolejno ½, ¾, ½
zamiast 2, w 2A24h zostaje poprzedni specular. Tak samo przyrosty
RHW i Z zmieniają znak zgodnie z poprzednim widocznym trójkątem.
Po TV → TY pozostaje już RHW=2. W KG po OX zmieniły się także
2AA0h i 2AA4h, dlatego nie obejmujemy ich regułą dla 2A88h–2A9Ch.

## 4. Powrót do 7FDx

W 21 wcześniejszych [próbach D1–G](24-tnl-pomiary-9910.md) stan
2A88h–2A9Ch i 2A1Ch pozostał bez zmian względem pomiaru przed próbą.
W 2A20h zawsze było 0007FFFFh. We wszystkich odczytach bit 0 był
ustawiony. D1 dało cztery razy 21h, D7/D8/E8/G razem 17 razy 01h.
Wynik pasuje do ścieżki wczesnego odrzucenia. Puste obrazy mają
więc dodatkowe wyjaśnienie poza hipotezą braku pobrania. Po odrzuceniu
nie wolno wnioskować o RHW dostarczonym przez listę na podstawie 2A1Ch.
D3DBENCH w H i J nie odczytywał 2A28h, więc nie przypisujemy im
tych samych flag.

Łącznie w 251 migawkach VBTRACE v2 z podanych niżej plików było
209 widocznych obrazów z maską 00h, cztery puste z 00h (NM i NF)
oraz 38 pustych z bitem 0. To zbiór powtórzeń i kontroli na jednym
egzemplarzu karty.

**Następny test dla nowego wejścia T&L.** Ustawić na przemian dwa
różne stany początkowe jak TA i TB. Porównywać XYZ, oba pola po masce
21h, przyrosty oraz piksele. Wariant z przesunięciem punktu C
w pionie powinien zmienić przyrosty w znanej proporcji przy stałych
Z i RHW. Dla hipotezy o macierzy potrzebny jest jeszcze efekt mieszania
osi przy stałych danych wejściowych i wykluczenie obliczeń CPU.
Sam przyrost jest wynikiem przygotowania do rasteryzacji. Brak wejścia
macierzy i normalnych pozostaje głównym ograniczeniem.

## Odtworzenie

[VBTRACE](../tools/tecra/bench/vbtrace.c) i [analizator](../tools/tecra/vbtrace.py).
Nowe logi KS, KQ, KG, KT, KN zawierają 85 próbek wraz z kontrolami.
Każdy z pięciu przebiegów zakończył się K0 z 820 pikselami i kodem 0
na starcie agenta fa799763. Sonda pracowała poza ekranem na celu
64×64 RGB565. Nie zmieniano rejestru Windows, zegarów ani sterownika.
Po serii agent nadal odpowiadał, z tym samym identyfikatorem startu,
`crashed=0` i `lost_total=0`. Zgłaszał bardzo mało wolnej pamięci
fizycznej (8 i 4 KiB przed próbami, 0 KiB w ostatniej migawce).
Nie używamy czasów z tej sesji do oceny wydajności.

```sh
python3 -I tools/tecra/vbtrace.py work/results/tnl/1219/{KS19A,KQ19A,KG19A,KT19A,KN19A,KY19,KM19}.TXT
python3 -I tools/tecra/vbtrace.py work/results/tnl/1218/{K02,K03,K8A,D1A,D1B,D7A,D7B,D7Z,D8A,D8B,E8A,E8B,GA,GB}.txt
```

Skrypt odtwarza pokrycie na CPU dla nowych kontroli. Opcja `--export`
zapisuje obrazy, stany oraz listy obok logów. Prefiksy SHA-256 kolejnych
wersji EXE w kolejności prób to `52869965bcbbc6cb`, `7bf411f6bd35073a`,
`1f0a2ae3077e0f56`, `7731312d96cbcee6`, `4feb7e16a60b9ee1`.
